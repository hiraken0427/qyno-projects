'use strict';

const { lexLine, indentationColumns, blockPrefix, bracketDepth } = require('./analysis');

function usesSpaceIndentation(lines) {
    let depth = 0;
    for (const line of lines) {
        const tokens = lexLine(line);
        const prefix = blockPrefix(line);
        if (!depth && prefix && tokens.length && tokens[0].kind !== 'comment') return prefix === '    ';
        depth = bracketDepth(tokens, depth);
    }
    return false;
}

function indentationEdits(lines, tabSize) {
    const edits = [], uneven = [];
    const open = new Set(['(', '[', '{']), close = new Set([')', ']', '}']);
    let depth = 0;
    for (let line = 0; line < lines.length; line++) {
        const text = lines[line];
        const start = line === 0 && text.startsWith('\uFEFF') ? 1 : 0;
        const prefix = /^[ \t]*/.exec(text.slice(start))[0];
        const end = start + prefix.length;
        const tokens = lexLine(text);
        if (!depth && prefix.includes(' ') && tokens.length && tokens[0].kind !== 'comment') {
            const columns = indentationColumns(prefix, tabSize);
            if (columns % tabSize) uneven.push({line, start, end});
            else edits.push({line, start, end, text: '\t'.repeat(columns / tabSize)});
        }
        for (const token of tokens) {
            if (open.has(token.value)) depth++;
            if (close.has(token.value) && depth) depth--;
        }
    }
    return {edits, uneven};
}

function editorTabSize(vscode, uri) {
    const matches = editor => editor?.document.uri.toString() === uri.toString();
    const active = vscode.window.activeTextEditor;
    const editor = matches(active) ? active : vscode.window.visibleTextEditors.find(matches);
    const value = editor?.options.tabSize ?? vscode.workspace.getConfiguration('editor', {uri, languageId:'qyno'}).get('tabSize', 4);
    return Number.isInteger(value) && value > 0 ? value : 4;
}

function registerIndentation(vscode, context) {
    const setting = 'qyno.indentation.enforceTabs';
    const warnings = vscode.languages.createDiagnosticCollection('qyno-indentation');
    const previous = new WeakMap();
    const enabled = document => document.languageId === 'qyno' &&
        vscode.workspace.getConfiguration('qyno', document.uri).get('indentation.enforceTabs', false);
    const applyOptions = editor => {
        const {document, options} = editor;
        if (document.languageId !== 'qyno') return;
        const spaces = usesSpaceIndentation(document.getText().split(/\r?\n/));
        const forceTabs = enabled(document);
        if (forceTabs || spaces) {
            if (!previous.has(editor)) previous.set(editor, {insertSpaces:options.insertSpaces, tabSize:options.tabSize});
            const insertSpaces = !forceTabs;
            const tabSize = spaces ? 4 : previous.get(editor).tabSize;
            if (options.insertSpaces !== insertSpaces || options.tabSize !== tabSize)
                editor.options = {insertSpaces, tabSize};
        } else if (previous.has(editor)) {
            const settings = previous.get(editor);
            previous.delete(editor);
            editor.options = settings;
        }
    };
    const refreshOptions = () => vscode.window.visibleTextEditors.forEach(applyOptions);
    const range = ({line,start,end}) => new vscode.Range(line,start,line,end);
    const conversion = document => {
        const lines = document.getText().split(/\r?\n/);
        const tabSize = usesSpaceIndentation(lines) ? 4 : editorTabSize(vscode, document.uri);
        const result = indentationEdits(lines, tabSize);
        warnings.set(document.uri, result.uneven.map(prefix => new vscode.Diagnostic(range(prefix),
            `インデントの幅が ${tabSize} の倍数になっていません。`, vscode.DiagnosticSeverity.Warning)));
        return result.edits;
    };
    context.subscriptions.push(warnings,
        vscode.window.onDidChangeVisibleTextEditors(refreshOptions),
        vscode.window.onDidChangeTextEditorOptions(({textEditor}) => applyOptions(textEditor)),
        vscode.workspace.onDidOpenTextDocument(refreshOptions),
        vscode.workspace.onDidChangeConfiguration(event => {
            if (event.affectsConfiguration(setting)) {
                warnings.clear();
                refreshOptions();
            }
        }),
        vscode.workspace.onWillSaveTextDocument(event => {
            if (enabled(event.document)) event.waitUntil(Promise.resolve(conversion(event.document)
                .map(edit => vscode.TextEdit.replace(range(edit),edit.text))));
        }),
        vscode.workspace.onDidChangeTextDocument(event => {
            if (event.document.languageId !== 'qyno' || !event.contentChanges.length) return;
            warnings.delete(event.document.uri);
            for (const editor of vscode.window.visibleTextEditors)
                if (editor.document === event.document) applyOptions(editor);
        }),
        vscode.workspace.onDidSaveTextDocument(document => {
            if (enabled(document)) conversion(document);
        }),
        vscode.workspace.onDidCloseTextDocument(document => warnings.delete(document.uri)),
        vscode.commands.registerCommand('qyno.convertIndentationToTabs', async () => {
            const editor = vscode.window.activeTextEditor;
            if (editor?.document.languageId !== 'qyno') return;
            const edits = conversion(editor.document);
            if (edits.length) {
                await editor.edit(builder => {
                    for (const edit of edits) builder.replace(range(edit),edit.text);
                });
                conversion(editor.document);
            }
        }));
    refreshOptions();
}

module.exports = { indentationEdits, usesSpaceIndentation, registerIndentation };
