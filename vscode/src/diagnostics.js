'use strict';

const fs = require('node:fs/promises');
const os = require('node:os');
const path = require('node:path');
const { fileURLToPath } = require('node:url');
const { execFile } = require('node:child_process');

const key = filename => process.platform === 'win32' ? path.resolve(filename).toLowerCase() : path.resolve(filename);

/** Compiler columns count UTF-8 bytes; VS Code columns count UTF-16 units. */
function utf16Column(text, bytes) {
    let column = 0, consumed = 0;
    for (const character of text) {
        const size = Buffer.byteLength(character);
        if (consumed + size > bytes) break;
        consumed += size; column += character.length;
    }
    return column;
}

function parseDiagnostics(stderr, files) {
    const result = [];
    let primary;
    for (const line of stderr.split(/\r?\n/)) {
        const match = /^(.+):(\d+):(\d+): (エラー|警告|補足|error|warning|note): (.*)$/.exec(line);
        if (!match) continue;
        const isNote = /^(補足|note)$/.test(match[4]);
        if (!isNote) primary = undefined;
        const source = files.get(key(match[1]));
        if (!source) continue;
        const lines = source.text.split(/\r?\n/);
        const row = Math.min(lines.length - 1, Math.max(0, Number(match[2]) - 1));
        const bom = row === 0 && lines[0].startsWith('\uFEFF') ? 1 : 0;
        const start = bom + utf16Column(lines[row].slice(bom), Math.max(0, Number(match[3]) - 1));
        const word = /^:[^{}\r\n]*|^[A-Za-z_][A-Za-z0-9_]*|^(?:==|!=|<=|>=|<<|>>|\+\+|--)|^./u.exec(lines[row].slice(start));
        const item = { uri: source.uri, line: row, start, end: start + (word?.[0].length || 0), message: match[5] };
        if (isNote) {
            if (primary) (primary.related ??= []).push(item);
        } else {
            primary = { ...item, severity: /^(警告|warning)$/.test(match[4]) ? 'warning' : 'error' };
            result.push(primary);
        }
    }
    return result;
}

const compilers = new Map();

async function supportsJSON(command) {
    const exts = process.platform === 'win32' && !path.extname(command) ? ['.exe', ''] : [''];
    const folders = path.isAbsolute(command) ? [''] : (process.env.PATH || '').split(path.delimiter);
    for (const folder of folders) for (const ext of exts) {
        if (!folder && !path.isAbsolute(command)) continue;
        const file = path.resolve(folder, command + ext);
        const stat = await fs.stat(file).catch(() => null);
        if (!stat?.isFile() || (process.platform !== 'win32' && !(stat.mode & 0o111))) continue;
        const id = [stat.ino, stat.mtimeMs, stat.size].join('/');
        if (compilers.get(file)?.id === id) return compilers.get(file).json;
        const version = await new Promise(resolve => execFile(file, ['--version'],
            {windowsHide:true, timeout:3000, env:{...process.env,QYNO_NO_UPDATE_CHECK:'1'}},
            (err, out) => resolve(err ? null : /(\d+)\.(\d+)\.(\d+)/.exec(out))));
        if (!version) throw new Error('qyc のバージョンを確認できません');
        const json = +version[1] > 0 || +version[2] > 37 || (+version[2] === 37 && +version[3] >= 14);
        compilers.set(file, {id, json});
        return json;
    }
    return false;
}

function bytePosition(source, offset) {
    if (!source.bytes) {
        source.bytes = Buffer.from(source.text);
        source.starts = [0];
        for (let i=0; i<source.bytes.length; i++) if (source.bytes[i] === 10) source.starts.push(i+1);
    }
    const {bytes, starts} = source;
    if (!Number.isSafeInteger(offset) || offset < 0 || offset > bytes.length ||
        (bytes[offset] & 192) === 128) throw new Error('Invalid UTF-8 byte offset');
    let lo = 0, hi = starts.length;
    while (lo+1 < hi) {
        const mid = (lo+hi)>>>1;
        if (starts[mid] <= offset) lo = mid; else hi = mid;
    }
    return {line:lo, column:bytes.toString('utf8',starts[lo],offset).length};
}

function parseJSONDiagnostics(stderr, files) {
    function location(file, range) {
        const source = typeof file === 'string' && path.isAbsolute(file) && files.get(key(file));
        if (!source || !range || range.end < range.start) throw new Error('Invalid diagnostic location');
        const a = bytePosition(source, range.start), b = bytePosition(source, range.end);
        return {uri:source.uri, line:a.line, start:a.column, endLine:b.line, end:b.column};
    }
    const result = [];
    for (const line of stderr.split(/\r?\n/)) {
        if (!line.trim()) continue;
        const d = JSON.parse(line);
        if (d.schema !== 1 || typeof d.code !== 'string' || typeof d.message !== 'string' ||
            !['error','warning'].includes(d.severity) || !Array.isArray(d.related) ||
            !Array.isArray(d.fixes)) throw new Error('Invalid qyc diagnostic schema');
        if (d.path === null && d.range === null) throw new Error(d.message);
        const item = {...location(d.path, d.range), code:d.code, message:d.message, severity:d.severity};
        const source = files.get(key(d.path));
        item.related = d.related.map(note => ({...location(note.path,note.range),message:note.message}));
        item.fixes = d.fixes.map(fix => {
            if (!Array.isArray(fix.edits) || !fix.edits.length || typeof fix.title !== 'string')
                throw new Error('Invalid fix');
            let end = -1;
            const edits = fix.edits.map(edit => {
                const pos = location(d.path, edit);
                const old = source.bytes.toString('utf8',edit.start,edit.end);
                const safe = (d.code === 'D37-VOID' && old === 'Void' && edit.text === 'void') ||
                    (d.code === 'D37-BASE' && /^:0[bodx]$/.test(old) && edit.text === ':#'+old[2]);
                if (!safe || edit.start < end || edit.start < d.range.start || edit.end > d.range.end)
                    throw new Error('Unsafe diagnostic edit');
                end = edit.end;
                return {...pos,old,text:edit.text};
            });
            return {title:fix.title,edits,source:source.text};
        });
        result.push(item);
    }
    return result;
}

/** Snapshot only the import graph, never rewrite source files or create project outputs. */
async function checkProject(command, project, signal) {
    const directory = await fs.mkdtemp(path.join(os.tmpdir(), 'qyno-check-'));
    const files = new Map();
    try {
        // Retain source directory relationships and import-root precedence. An import
        // back to the entry therefore keeps its identity (and remains a cycle).
        const snapshotPath = filename => {
            const absolute = path.resolve(filename), root = path.parse(absolute).root;
            return path.join(directory, 'sources', Buffer.from(root).toString('hex'), absolute.slice(root.length));
        };
        const isFile = project.model.uri.startsWith('file:');
        const entry = isFile ? snapshotPath(fileURLToPath(project.model.uri)) : path.join(directory, 'untitled', 'main.qy');
        const write = async (filename, model) => {
            const source = { uri: model.uri, text: model.lines.join('\n') };
            await fs.mkdir(path.dirname(filename), { recursive: true });
            await fs.writeFile(filename, source.text, 'utf8');
            files.set(key(filename), source);
        };
        await write(entry, project.model);
        for (const [name, model] of project.modules) {
            if (!/^[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*$/.test(name)) continue;
            await write(snapshotPath(fileURLToPath(model.uri)), model);
        }
        if (signal?.aborted) return { cancelled: true };
        const roots = project.roots || (isFile ? [path.dirname(fileURLToPath(project.model.uri))] : []);
        for (const root of roots) await fs.mkdir(snapshotPath(root), { recursive: true });
        const rootArgs = roots.flatMap(root => ['-I', snapshotPath(root)]);
        // Check Windows-only bindings even when the editor runs on Linux.
        const windows = [project.model, ...project.modules.values()].some(source =>
            /\b(?:gui|io\.clipboard)\s*\./.test(source.text || "") || source.imports?.some(item => item.dll) || source.scopes?.some(s => s.kind === 'window') ||
            source.usings?.some(u => u.path === 'gui' || u.path.startsWith('gui.') || u.path === 'gui.clipboard' || u.path.startsWith('gui.clipboard.')));
        const json = await supportsJSON(command);
        if (signal?.aborted) return {cancelled:true};
        const execution = await new Promise(resolve => {
            execFile(command, [entry, '--check', ...(json ? ['--diagnostics=json','--quiet'] : []), ...(windows ? ['--target', 'windows'] : []), ...rootArgs],
                { env: { ...process.env, QYNO_NO_UPDATE_CHECK:'1', QYNO_DIAGNOSTICS: json ? 'json' : 'plain', QYNO_QUIET: '1', NO_COLOR: '1' }, cwd: directory, encoding: 'utf8', windowsHide: true, timeout: 10000, maxBuffer: 1024 * 1024, signal },
                (error, stdout, stderr) => resolve({ error, stderr }));
        });
        if (signal?.aborted) return { cancelled: true };
        const diagnostics = (json ? parseJSONDiagnostics : parseDiagnostics)(execution.stderr, files);
        let issue;
        if (execution.error && !diagnostics.some(d => d.severity === 'error')) {
            issue = execution.error.code === 'ENOENT'
                ? 'qyc が見つかりません。QYNO 0.39.9 のコンパイラをインストールし、qyno.compilerPath に実行ファイルを指定してください。'
                : `qyc の検査を完了できません: ${execution.stderr.trim() || execution.error.message}`;
        }
        return { diagnostics, issue };
    } finally {
        await fs.rm(directory, { recursive: true, force: true });
    }
}

function registerDiagnostics(vscode, context, index) {
    const collection = vscode.languages.createDiagnosticCollection('qyno');
    let timer, controller, revision = 0, disposed = false;
    const eligible = document => document?.languageId === 'qyno' && ['file', 'untitled'].includes(document.uri.scheme);
    const output = vscode.window.createOutputChannel('QYNO');
    const fixes = new WeakMap(), pending = new Map();
    let sequence = 0;
    const cancel = () => { pending.clear(); clearTimeout(timer); controller?.abort(); revision++; };
    const validate = async document => {
        cancel();
        const generation = revision;
        collection.clear();
        if (disposed || !eligible(document) || !vscode.workspace.isTrusted) return;
        const config = vscode.workspace.getConfiguration('qyno', document.uri);
        if (!config.get('diagnostics.enabled', true)) return;
        controller = new AbortController();
        const signal = controller.signal;
        const publishIssue = message => {
            const diagnostic = new vscode.Diagnostic(new vscode.Range(0, 0, 0, 0), message, vscode.DiagnosticSeverity.Warning);
            diagnostic.source = 'QYNO'; collection.set(document.uri, [diagnostic]);
        };
        try {
            const folder = index.base(document).fsPath;
            const entrySetting = config.get('entryFile', '');
            const entry = entrySetting ? vscode.Uri.file(path.resolve(folder, entrySetting)) : document.uri;
            const entryModel = await index.model(entry);
            const project = await index.project({ uri: entry, getText: () => entryModel.lines.join('\n') }, false);
            project.model.uri = entry.toString();
            let command = config.get('compilerPath', 'qyc').trim() || 'qyc';
            if (!path.isAbsolute(command) && /[\\/]/.test(command)) command = path.resolve(folder, command);
            const result = await checkProject(command, project, signal);
            if (disposed || revision !== generation || result.cancelled) return;
            const grouped = new Map();
            for (const item of result.diagnostics) {
                const diagnostic = new vscode.Diagnostic(new vscode.Range(item.line, item.start, item.endLine ?? item.line, item.end), item.message,
                    item.severity === 'error' ? vscode.DiagnosticSeverity.Error : vscode.DiagnosticSeverity.Warning);
                diagnostic.source = 'QYNO';
                if (item.code) diagnostic.code = item.code;
                if (item.fixes?.length) fixes.set(diagnostic, {generation, items:item.fixes});
                if (item.related) diagnostic.relatedInformation = item.related.map(note =>
                    new vscode.DiagnosticRelatedInformation(new vscode.Location(vscode.Uri.parse(note.uri),
                        new vscode.Range(note.line, note.start, note.endLine ?? note.line, note.end)), note.message));
                if (!grouped.has(item.uri)) grouped.set(item.uri, []);
                grouped.get(item.uri).push(diagnostic);
            }
            for (const [uri, diagnostics] of grouped) collection.set(vscode.Uri.parse(uri), diagnostics);
            if (result.issue) publishIssue(result.issue);
        } catch (error) {
            if (!signal.aborted) output.appendLine(String(error.message));
            if (!disposed && revision === generation && !signal.aborted) publishIssue(`QYNO の検査を開始できません: ${error.message}`);
        }
    };
    const schedule = document => {
        cancel(); collection.clear();
        if (!eligible(document)) return;
        const delay = vscode.workspace.getConfiguration('qyno', document.uri).get('diagnostics.delay', 500);
        timer = setTimeout(() => validate(document), delay);
    };
    const rangeOf = e => new vscode.Range(e.line,e.start,e.endLine,e.end);
    context.subscriptions.push(collection, output,
        vscode.languages.registerCodeActionsProvider({language:'qyno'}, {
            provideCodeActions(document, range) {
                const result = [];
                for (const diagnostic of collection.get(document.uri) || []) {
                    const entry = fixes.get(diagnostic);
                    if (entry?.generation !== revision || !diagnostic.range.intersection(range)) continue;
                    for (const fix of entry.items) {
                        if (fix.source !== document.getText().replace(/\r\n/g,'\n')) continue;
                        const action = new vscode.CodeAction(fix.title, vscode.CodeActionKind.QuickFix);
                        action.diagnostics = [diagnostic];
                        const id = ++sequence;
                        pending.set(id,{document,version:document.version,fix});
                        action.command = {title:fix.title,command:'qyno.applyDiagnosticFix',arguments:[id]};
                        result.push(action);
                    }
                }
                return result;
            }
        }),
        vscode.commands.registerCommand('qyno.applyDiagnosticFix', async id => {
            const entry = pending.get(id);
            if (!entry || !vscode.workspace.isTrusted) return;
            const {document,version,fix} = entry;
            if (document.isClosed || document.version !== version ||
                fix.edits.some(e=>document.getText(rangeOf(e)) !== e.old)) return;
            const change = new vscode.WorkspaceEdit();
            for (const edit of fix.edits) change.replace(document.uri,rangeOf(edit),edit.text);
            if (await vscode.workspace.applyEdit(change)) schedule(document);
        }),
        { dispose() { disposed = true; cancel(); } },
        vscode.workspace.onDidOpenTextDocument(document => { if (eligible(document)) schedule(document); }),
        vscode.workspace.onDidChangeTextDocument(event => { if (eligible(event.document)) schedule(event.document); }),
        vscode.workspace.onDidSaveTextDocument(document => { if (eligible(document)) schedule(document); }),
        vscode.window.onDidChangeActiveTextEditor(editor => schedule(editor?.document)),
        vscode.workspace.onDidCloseTextDocument(document => {
            collection.delete(document.uri);
            if (eligible(document)) { cancel(); collection.clear(); schedule(vscode.window.activeTextEditor?.document); }
        }),
        vscode.workspace.onDidChangeConfiguration(event => { if (event.affectsConfiguration('qyno')) schedule(vscode.window.activeTextEditor?.document); }),
        vscode.workspace.onDidGrantWorkspaceTrust(() => schedule(vscode.window.activeTextEditor?.document)),
        vscode.commands.registerCommand('qyno.checkDocument', () => validate(vscode.window.activeTextEditor?.document)));
    schedule(vscode.window.activeTextEditor?.document);
    return { schedule };
}

module.exports = { parseJSONDiagnostics, bytePosition, utf16Column, parseDiagnostics, checkProject, registerDiagnostics };
