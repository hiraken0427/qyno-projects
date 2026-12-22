'use strict';
const vscode = require('vscode');
const path = require('node:path');
const os = require('node:os');
const { analyze, typeLabel, functionLabel } = require('./analysis');
const language = require('./language');
const { registerDiagnostics } = require('./diagnostics');
const { registerIndentation } = require('./indentation');

class Index {
    constructor() { this.cache = new Map(); }
    directory(document) {
        return document.uri.scheme === 'file' ? document.uri.with({ path: document.uri.path.slice(0, document.uri.path.lastIndexOf('/')) })
            : vscode.workspace.workspaceFolders?.[0]?.uri || vscode.Uri.file(os.tmpdir());
    }
    base(document) { return vscode.workspace.getWorkspaceFolder(document.uri)?.uri || this.directory(document); }
    async model(uri) {
        const key = uri.toString();
        const open = vscode.workspace.textDocuments.find(d => d.uri.toString() === key);
        if (open) return analyze(open.getText(), key);
        const cached = this.cache.get(key);
        if (cached) return cached.model;
        const model = analyze(new TextDecoder().decode(await vscode.workspace.fs.readFile(uri)), key);
        this.cache.set(key, {model});
        return model;
    }
    roots(document) {
        const config = vscode.workspace.getConfiguration('qyno', document.uri);
        const directory = uri => uri.with({ path: uri.path.slice(0, uri.path.lastIndexOf('/')) });
        const relative = value => path.isAbsolute(value) ? vscode.Uri.file(value) : vscode.Uri.joinPath(this.base(document), value);
        const entry = config.get('entryFile', '');
        const roots = [entry ? directory(relative(entry)) : this.directory(document), ...config.get('moduleRoots', []).map(relative)];
        if (!entry) roots.push(this.base(document));
        return roots.filter((root, i) => roots.findIndex(other => other.toString() === root.toString()) === i);
    }
    async project(document, discover, token) {
        const model = analyze(document.getText(), document.uri.toString());
        const roots = this.roots(document), modules = new Map(), moduleNames = [];
        const visited = new Set();
        const loadImports = async source => {
            for (const item of source.imports) {
                if (token?.isCancellationRequested || visited.size >= 2000) return;
                if (item.dll || visited.has(item.path)) continue;
                visited.add(item.path);
                for (const root of roots) {
                    try {
                        const imported = await this.model(vscode.Uri.joinPath(root, ...item.path.split('.').slice(0, -1), item.path.split('.').at(-1) + '.qy'));
                        modules.set(item.path, imported);
                        await loadImports(imported); break;
                    } catch { /* Unfinished or missing modules are normal while editing. */ }
                }
            }
        };
        await loadImports(model);
        if (discover) {
            const limit = vscode.workspace.getConfiguration('qyno', document.uri).get('maxIndexedFiles', 2000);
            let visited = 0, scanned = 0;
            const walk = async (uri, prefix = []) => {
                if (visited >= limit || scanned >= limit * 10 || token?.isCancellationRequested) return;
                let entries; try { entries = await vscode.workspace.fs.readDirectory(uri); } catch { return; }
                for (const [name, type] of entries.sort(([a], [b]) => a.localeCompare(b))) {
                    if (visited >= limit || scanned++ >= limit * 10 || token?.isCancellationRequested) break;
                    if (type & vscode.FileType.SymbolicLink) continue;
                    if (vscode.Uri.joinPath(uri, name).toString() === document.uri.toString()) continue;
                    if (type === vscode.FileType.Directory && /^[A-Za-z_]\w*$/.test(name) && !['node_modules', '__pycache__'].includes(name)) await walk(vscode.Uri.joinPath(uri, name), [...prefix, name]);
                    if (type === vscode.FileType.File && /^[A-Za-z_]\w*\.qy$/.test(name)) { visited++; moduleNames.push([...prefix, name.slice(0, -3)].join('.')); }
                }
            };
            for (const root of roots) await walk(root);
        }
        return { model, modules, moduleNames, roots: roots.map(root => root.fsPath) };
    }
}
const kinds = { snippet: vscode.CompletionItemKind.Snippet, enum: vscode.CompletionItemKind.Enum, enumMember: vscode.CompletionItemKind.EnumMember, interface: vscode.CompletionItemKind.Interface, model: vscode.CompletionItemKind.Class, field: vscode.CompletionItemKind.Field, function: vscode.CompletionItemKind.Function, variable: vscode.CompletionItemKind.Variable, parameter: vscode.CompletionItemKind.Variable, constant: vscode.CompletionItemKind.Constant, namespace: vscode.CompletionItemKind.Module, property: vscode.CompletionItemKind.Property, type: vscode.CompletionItemKind.TypeParameter, keyword: vscode.CompletionItemKind.Keyword };
function markdown(symbol) {
    const result = new vscode.MarkdownString();
    result.appendCodeblock(['model', 'interface', 'enum'].includes(symbol.kind) ? `${symbol.moduleVisibility?symbol.moduleVisibility+' ':''}${symbol.kind} ${symbol.name}` : symbol.kind === 'function' ? functionLabel(symbol, symbol.path || symbol.name) : symbol.type ? typeLabel(symbol) : symbol.path || symbol.name, 'qyno');
    const type = symbol.type?.replace(/^async /,'');
    const part = ({complex:'double',complex_32:'half',complex_64:'float',complex_128:'double',complex_256:'quadruple'})[type];
    if (typeof part === 'string') result.appendText('\n実部と虚部の型は '+part+'。');
    if (symbol.type?.startsWith('async ')) {
        const shape = symbol.taskArray ? symbol.counts?.map(n=>'['+n+']').join('') || '[]'.repeat(symbol.taskArray) : '1';
        const rank = symbol.resultRank ?? (symbol.taskArray ? 0 : symbol.rank || 0);
        result.appendText('\nタスク '+shape+'　完了型 '+type+'[]'.repeat(rank));
    }
    if (symbol.alias?.name) result.appendText('\n展開型 '+symbol.alias.name+'[]'.repeat(symbol.alias.rank || 0));
    if (symbol.documentation) result.appendText('\n' + symbol.documentation);
    return result;
}
function activate(context) {
    const index = new Index(), selector = { language: 'qyno' };
    registerIndentation(vscode, context);
    const watch = vscode.workspace.createFileSystemWatcher('**/*.qy');
    context.subscriptions.push(watch, watch.onDidChange(uri => index.cache.delete(uri.toString())), watch.onDidDelete(uri => index.cache.delete(uri.toString())));
    const diagnostics = registerDiagnostics(vscode, context, index);
    context.subscriptions.push(watch.onDidChange(() => diagnostics.schedule(vscode.window.activeTextEditor?.document)),
        watch.onDidCreate(() => { index.cache.clear(); diagnostics.schedule(vscode.window.activeTextEditor?.document); }),
        watch.onDidDelete(() => diagnostics.schedule(vscode.window.activeTextEditor?.document)));
    context.subscriptions.push(vscode.commands.registerCommand('qyno.insertTemplate', async () => {
        const editor = vscode.window.activeTextEditor;
        if (!editor || editor.document.languageId !== 'qyno' || !editor.selection.isEmpty) return;
        const {document} = editor, version = document.version, position = editor.selection.active;
        const project = await index.project(document, false);
        const choices = language.templateItems(project, position.line, position.character);
        if (!choices.length) return vscode.window.showInformationMessage('この位置で使用できるひな形はありません。');
        const item = await vscode.window.showQuickPick(choices, {placeHolder:'QYNOのひな形を選択'});
        if (item && editor === vscode.window.activeTextEditor && version === document.version &&
            position.isEqual(editor.selection.active)) {
            const range = new vscode.Range(position.line,item.range.start,position.line,item.range.end);
            await editor.insertSnippet(new vscode.SnippetString(item.insertText),range);
        }
    }));
    context.subscriptions.push(vscode.languages.registerCompletionItemProvider(selector, {
        async provideCompletionItems(document, position, token) {
            const version = document.version;
            const discover = /^\s*import\s/.test(document.lineAt(position.line).text);
            const project = await index.project(document, discover, token);
            if (token.isCancellationRequested || version !== document.version) return;
            const items = language.complete(project, position.line, position.character).map(item => {
                const result = new vscode.CompletionItem(item.label, kinds[item.kind]);
                if (item.addImport) {
                    const newline = document.eol === vscode.EndOfLine.CRLF ? '\r\n' : '\n';
                    result.additionalTextEdits = [vscode.TextEdit.insert(new vscode.Position(0,0),
                        'import ' + item.addImport + newline)];
                }
                result.detail = item.detail; result.documentation = item.documentation;
                result.sortText = item.sortText; result.preselect = item.preselect; result.filterText = item.filterText;
                result.insertText = item.snippet ? new vscode.SnippetString(item.insertText) : item.insertText;
                result.range = new vscode.Range(position.line, item.range.start, position.line, item.range.end);
                return result;
            });
            return new vscode.CompletionList(items, !discover);
        }
    }, '.', ':'));
    context.subscriptions.push(vscode.languages.registerHoverProvider(selector, {
        async provideHover(document, position, token) {
            const project = await index.project(document, false, token);
            const symbol = language.symbolAt(project, position.line, position.character);
            return symbol ? new vscode.Hover(markdown(symbol)) : undefined;
        }
    }));
    context.subscriptions.push(vscode.languages.registerDefinitionProvider(selector, {
        async provideDefinition(document, position, token) {
            const project = await index.project(document, false, token);
            const symbol = language.symbolAt(project, position.line, position.character);
            if (symbol?.uri) return new vscode.Location(vscode.Uri.parse(symbol.uri), new vscode.Range(symbol.line, symbol.start, symbol.line, symbol.end));
            const clause = project.model.imports.find(i => i.line === position.line && position.character >= i.start && position.character <= i.end);
            const target = clause && project.modules.get(clause.path);
            if (target) return new vscode.Location(vscode.Uri.parse(target.uri), new vscode.Position(0, 0));
        }
    }));
    context.subscriptions.push(vscode.languages.registerSignatureHelpProvider(selector, {
        async provideSignatureHelp(document, position, token) {
            const project = await index.project(document, false, token);
            const found = language.signature(project, position.line, position.character);
            if (!found) return undefined;
            const help = new vscode.SignatureHelp();
            help.signatures = (found.signatures || [found]).map(entry => {
                const signature = new vscode.SignatureInformation(entry.label, entry.symbol.documentation);
                signature.parameters = entry.symbol.params.map(p => new vscode.ParameterInformation(p.label || typeLabel(p)));
                return signature;
            });
            help.activeSignature = found.activeSignature ?? 0;
            help.activeParameter = found.activeParameter;
            return help;
        }
    }, '(', ',', '='));
    context.subscriptions.push(vscode.languages.registerDocumentSymbolProvider(selector, {
        provideDocumentSymbols(document) {
            const model = analyze(document.getText(), document.uri.toString());
            const outline = s => {
                const selection = new vscode.Range(s.line, s.start, s.line, s.end);
                const end = s.bodyScopeId ? model.scopes[s.bodyScopeId].endLine : s.line;
                const range = new vscode.Range(s.line, 0, end, model.lines[end].length);
                const symbol = new vscode.DocumentSymbol(s.name, s.kind === 'function' ? functionLabel(s) : typeLabel(s), s.kind==='enum'?vscode.SymbolKind.Enum:s.kind==='enumMember'?vscode.SymbolKind.EnumMember:s.kind === 'interface' ? vscode.SymbolKind.Interface : s.kind === 'model' ? vscode.SymbolKind.Struct : s.initializer ? vscode.SymbolKind.Constructor : s.kind === 'function' ? vscode.SymbolKind.Function : s.kind === 'constant' ? vscode.SymbolKind.Constant : vscode.SymbolKind.Variable, range, selection);
                if (['model', 'interface', 'enum'].includes(s.kind)) symbol.children = s.members.map(outline);
                return symbol;
            };
            return model.symbols.filter(s => s.scopeId === 0).map(outline);
        }
    }));
}
module.exports = { activate, Index };
