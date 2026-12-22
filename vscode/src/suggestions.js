'use strict';
const {TYPES, codeContext, scopeContains, readCallableType, lexLine, split, closing} = require('./analysis');
const templates = Object.values(require('../snippets/qyno.json'));

function scopesAt(model, line, character) {
    return model.scopes.filter(s => s.headerLine !== line && scopeContains(model,s.id,line,character));
}

function mainAvailable(model, scopes) {
    return ['module','model'].includes(scopes.at(-1)?.kind) &&
        !model.symbols.some(s => s.kind === 'function' && s.name === 'main' &&
            model.scopes[s.scopeId]?.kind !== 'interface');
}

// Return null outside a name slot. An empty list deliberately stops fallback
// to expression completions while a user is defining a new identifier.
function declaredName(model, env, line, character, before, word, range) {
    if (/\bas\s+$/.test(before) || /^\s*(?:(?:public|private)\s+)?(?:model|enum|interface)\s+$/.test(before)) return [];
    if (!/\s$|[,(]$/.test(before)) return null;
    let tokens = lexLine(before);
    let header = model.scopes.find(s => s.kind === 'function' && s.headerLine === line);
    if (model.lineDepths[line] === null) {
        let row = line;
        while (row > 0 && model.lineDepths[row] === null) row--;
        header = model.scopes.find(s => s.kind === 'function' && s.headerLine === row);
        if (!header) return null;
        tokens = model.tokens.slice(row,line).flat().filter(t=>t.kind!=='comment').concat(tokens);
    }
    const open = tokens.findIndex(t => t.value === '(');
    const parameter = header && open >= 0;
    if (parameter) tokens = split(tokens.slice(open+1)).at(-1);
    let start = 0;
    while (['public','private','const','ref','view','async','extern','try'].includes(tokens[start]?.value)) start++;
    const type = readCallableType(tokens, start);
    if (!type || (!TYPES.has(type.name) && !type.callable && !type.collection && !type.tagged &&
        !['model','interface','enum','type'].includes(env.resolve(type.name)?.kind))) return null;
    if (type.end !== tokens.length) {
        const rest = tokens.slice(type.end);
        return !parameter && rest[0]?.kind === 'id' && !split(rest).at(-1).length ? [] : null;
    }
    if (!parameter && /^(?:int|int_32)$/.test(type.name) && !type.typeRank &&
        /^\s*(?:public\s+)?(?:async\s+)?(?:int|int_32)\s+$/.test(before) &&
        word.length >= 2 && 'main'.startsWith(word) && mainAvailable(model,scopesAt(model,line,character)))
        return [{label:'main',kind:'function',insertText:'main',detail:'エントリ関数名',range}];
    return [];
}

function followsIf(model,line) {
    for (let i=line-1;i>=0;i--) {
        const depth=model.lineDepths[i], first=model.tokens[i][0];
        if (depth===null || depth>model.lineDepths[line] || !first || first.kind==='comment') continue;
        return depth===model.lineDepths[line] && ['if','elif'].includes(first.value);
    }
    return false;
}

function statementKeyword(model,line,character) {
    const scopes = scopesAt(model,line,character);
    const current = scopes.at(-1)?.kind;
    const inFunction = scopes.some(s => s.kind === 'function' || s.kind === 'lambda');
    return keyword => {
        switch (keyword) {
            case 'model': case 'interface': case 'enum': case 'import': case 'extern':
                return current === 'module';
            case 'public': case 'private':
                return current === 'module' || current === 'model';
            case 'elif': return followsIf(model,line);
            case 'break': case 'continue':
                return scopes.some(s => s.kind === 'for' || s.kind === 'while');
            case 'if': case 'for': case 'while': case 'return': case 'match':
            case 'with': case 'throw': case 'try': case 'finally': case 'case': case 'else':
                return inFunction;
            default: return true;
        }
    };
}

// This single-line template belongs in a parameter list, not at a statement head.
function viewParameter(model,line,character,text,manual) {
    const word = /\w*$/.exec(text)[0];
    if ((!word && !manual) || !'view'.startsWith(word)) return;
    let row = line;
    while (row && model.lineDepths[row] === null) row--;
    if (!model.scopes.some(s => s.kind === 'function' && s.headerLine === row)) return;
    const tokens = model.tokens.slice(row,line).flat().filter(t=>t.kind!=='comment')
        .concat(lexLine(text.slice(0,character-word.length)));
    const open = tokens.findIndex(t => t.value === '(');
    if (open < 0 || closing(tokens,open) >= 0 || tokens.some(t=>t.value==='async') ||
        split(tokens.slice(open+1)).at(-1).length) return;
    const template = templates.find(t => t.prefix === 'view');
    return {label:'view', kind:'snippet', snippet:true, insertText:template.body[0],
        detail:template.description, sortText:'zzview', range:{start:character-word.length,end:character}};
}

function blocks(model,env,line,character,manual=false) {
    const context=codeContext(model,line,character);
    if (!context || context.start) return [];
    const suffix = model.lines[line].slice(character).trim();
    if (!suffix || /^[,)]/.test(suffix)) {
        const param = viewParameter(model,line,character,context.text,manual);
        if (param) return [param];
    }
    if (model.lineDepths[line]===null || suffix) return [];
    const match=/^\s*([A-Za-z_]\w*)?$/.exec(context.text);
    if (!match || (!manual && !match[1])) return [];
    const word=match[1] || '', scopes=scopesAt(model,line,character);
    const current=scopes.at(-1);
    if (!current || current.depth !== model.lineDepths[line]) return [];
    const has=kind=>scopes.some(s=>s.kind===kind);
    const windowName=[...env.names].find(([,s])=>s.type==='gui.Window' && !s.captured)?.[0];
    const allowed=new Set();
    if (current.kind==='module') {
        for (const name of ['fn','readonlyref','model','interface','enum','usingalias']) allowed.add(name);
        if (mainAvailable(model,scopes)) allowed.add('modelmain');
    } else if (current.kind==='model') {
        for (const name of ['fn','readonlyref','constmethod','readonlymethod','init','checkedinit']) allowed.add(name);
    } else if (has('function') && !has('lambda') && current.kind!=='match') {
        for (const name of ['if','for','forrev','forin','while','match','try','transaction','usingalias','fileread','filewrite']) allowed.add(name);
        if (followsIf(model,line)) allowed.add('elif');
        const fn=scopes.find(s=>s.kind==='function');
        if (model.tokens[fn.headerLine].some(t=>t.value==='async')) allowed.add('asyncgroup');
        else if (!windowName && !has('window')) allowed.add('guiwindow');
        else if (!has('canvas')) allowed.add('guidraw');
    }
    if (mainAvailable(model,scopes)) for (const name of ['main','mainvoid','mainargs']) allowed.add(name);
    const items=[];
    for (const template of templates) for (const prefix of [template.prefix].flat()) {
        if (!allowed.has(prefix) || !prefix.startsWith(word)) continue;
        if (has('transaction') && ['transaction','try','fileread','filewrite','asyncgroup','guiwindow','guidraw'].includes(prefix)) continue;
        if (prefix==='asyncgroup' && !env.resolve('task.group')) continue;
        if (prefix==='guiwindow' && !env.resolve('gui.open')) continue;
        if (prefix === 'mainvoid' && !word.startsWith('mainv')) continue;
        let insertText=template.body.join('\n');
        if (prefix==='guidraw') {
            if (!windowName) continue;
            insertText=insertText.replace('${1:window}',windowName).replace('${2:canvas}','${1:canvas}');
        }
        const exact=word===prefix && ['main','mainargs','mainvoid','modelmain'].includes(prefix);
        items.push({label:prefix,kind:'snippet',snippet:true,insertText,detail:template.description,
            sortText:(exact?'00':'zz')+prefix,preselect:exact,range:{start:character-word.length,end:character}});
    }
    return items;
}

function usedCases(model,line,before) {
    const scope=model.scopes.filter(s=>s.kind==='match' && scopeContains(model,s.id,line,before.length)).at(-1);
    const used=new Set();
    if (!scope) return used;
    for (let row=scope.startLine;row<=scope.endLine;row++) {
        if (model.lineDepths[row]!==scope.depth) continue;
        const ts=row===line ? lexLine(before) : model.tokens[row];
        if (ts[0]?.value!=='case') continue;
        const values = ts.slice(1).filter(t=>t.value!==';' && t.kind!=='comment');
        const wrapped = values[0]?.value==='(' && closing(values,0)===values.length-1;
        for (const part of split(wrapped ? values.slice(1,-1) : values))
            if (part.at(-1)?.kind==='id') used.add(part.at(-1).value);
    }
    return used;
}
module.exports={declaredName,blocks,usedCases,statementKeyword};
