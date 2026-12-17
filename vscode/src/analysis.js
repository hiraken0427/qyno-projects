'use strict';

const TYPES = new Set(['complex', 'complex_64', 'complex_128', 'int', 'int_8', 'int_16', 'int_32', 'int_64', 'int_128', 'uint', 'uint_8', 'uint_16', 'uint_32', 'uint_64', 'uint_128', 'half', 'quadruple', 'unsigned', 'float', 'double', 'bool', 'str', 'char', 'file', 'void', 'Void', 'auto']);
const KEYWORDS = new Set(['auto', 'unsigned', 'async', 'await', 'with', 'func', 'const', 'ref', 'view', 'val', 'return', 'pass', 'if', 'elif', 'else', 'for', 'while', 'break', 'continue', 'and', 'or', 'xor', 'bnot', 'not', 'true', 'false', 'none', 'import', 'using', 'as', 'enum', 'match', 'case', 'try', 'finally', 'throw', 'model', 'interface', 'implements', 'public', 'private', 'readonly', 'extern']);
const identifierStart = c => /[A-Za-z_]/.test(c || '');
const identifierPart = c => /[A-Za-z0-9_]/.test(c || '');

function indentationColumns(prefix, tabSize) {
    let column = 0;
    for (const char of prefix) {
        if (char === '\t') column += tabSize - column % tabSize;
        else if (char === ' ') column++;
    }
    return column;
}

function blockPrefix(text) {
    const start = text.startsWith('\uFEFF') ? 1 : 0;
    return /^[ \t]*/.exec(text.slice(start))[0];
}

function blockDepth(text) {
    return Math.floor(indentationColumns(blockPrefix(text), 4) / 4);
}

// QYNO allows newlines inside parentheses, brackets and braces without opening or closing a block.
function bracketDepth(tokens, depth) {
    for (const {kind, value} of tokens) {
        if (kind !== 'punct') continue;
        if (value === '[' || value === '{' || value === '(') depth++;
        if ((value === ']' || value === '}' || value === ')') && depth) depth--;
    }
    return depth;
}

function interpolationEnd(text, open) {
    let depth=1, quote=null;
    for (let i=open+1;i<text.length;i++) {
        if (text[i]==='\\') { i++; continue; }
        if (quote) { if (text[i]===quote) quote=null; continue; }
        if (text[i]==='"' || text[i]==="'") { quote=text[i]; continue; }
        if (text[i]==='{') depth++;
        if (text[i]==='}' && --depth===0) return i;
    }
    return -1;
}
function offsetToken(token, offset) {
    return {...token,start:token.start+offset,end:token.end+offset,
        ...(token.interpolations ? {interpolations:token.interpolations.map(p=>({...p,start:p.start+offset,end:p.end+offset,
            tokens:p.tokens.map(t=>offsetToken(t,offset)),formatStart:p.formatStart===undefined?undefined:p.formatStart+offset}))} : {})};
}
function formatStart(tokens) {
    let depth=0;
    for (const t of tokens) {
        if (t.kind==='string') continue;
        if (['(','[','{'].includes(t.value)) depth++;
        else if ([')',']','}'].includes(t.value)) depth--;
        else if (t.value===':' && depth===0) return t.end;
    }
    return undefined;
}

/** UTF-16 columns deliberately match VS Code positions, including emoji. */
function lexLine(text, line = 0) {
    const tokens = [];
    let i = 0;
    const add = (kind, start, end, extra = {}) => tokens.push({ kind, value: text.slice(start, end), start, end, line, ...extra });
    while (i < text.length) {
        const start = i;
        if (/\s|\uFEFF/.test(text[i])) { i++; continue; }
        if (text.startsWith('//', i)) { add('comment', i, text.length); break; }
        if (text[i] === '"' || text[i] === "'") {
            const quote = text[i++];
            const interpolations = [];
            let closed = false;
            while (i < text.length) {
                if (text[i] === '\\') { i = Math.min(text.length, i + 2); continue; }
                if (text[i] === quote) { i++; closed = true; break; }
                if (text[i] === '{') {
                    const open=i, begin=++i, found=interpolationEnd(text,open);
                    if (found>=0) i=found;
                    else while (i < text.length && text[i] !== '}' && text[i] !== quote) i++;
                    const end = i;
                    const nested = lexLine(text.slice(begin, end), line).map(t => offsetToken(t,begin));
                    interpolations.push({ start: begin, end, tokens: nested, formatStart:formatStart(nested) });
                    if (text[i] === '}') i++;
                    continue;
                }
                i++;
            }
            add('string', start, i, { closed, interpolations });
        } else if (/^(?:i[0-9]+(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?|[0-9]+(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?i)(?![A-Za-z0-9_])/.test(text.slice(i))) {
            const value=/^(?:i[0-9]+(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?|[0-9]+(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?i)(?![A-Za-z0-9_])/.exec(text.slice(i))[0];
            i+=value.length; add('number',start,i);
        } else if (identifierStart(text[i])) {
            while (identifierPart(text[++i])) { /* consume */ }
            add('id', start, i);
        } else if (/[0-9]/.test(text[i])) {
            if (text[i]==='0' && /[bodx]/i.test(text[i+1] || '')) {
                i+=2; while (/[A-Za-z0-9_]/.test(text[i] || '')) i++;
            } else {
                while (/[0-9]/.test(text[++i] || '')) { /* consume */ }
                if (text[i] === '.' && /[0-9]/.test(text[i + 1] || '')) {
                    i++; while (/[0-9]/.test(text[i] || '')) i++;
                }
                const exponent=/^[eE][+-]?[0-9]+/.exec(text.slice(i));
                if(exponent)i+=exponent[0].length;
            }
            add('number', start, i);
        } else {
            i += ['==', '!=', '<=', '>=', '++', '--', '+=', '-=', '*=', '/=', '%=', '<<', '>>'].includes(text.slice(i, i + 2)) ? 2 : 1;
            add('punct', start, i);
        }
    }
    return tokens;
}

function codeContext(model, line, character) {
    const text=model.lines[line] || '';
    const inside=token=>token.kind==='string' && character>token.start &&
        (character<token.end || !token.closed && character===token.end);
    const inString=token=> {
        const part=token.interpolations.find(p=>character>=p.start && character<=p.end);
        if (!part) return null;
        const nested=part.tokens.find(inside);
        if (nested) return inString(nested);
        const format=part.formatStart!==undefined && character>=part.formatStart;
        const start=format?part.formatStart:part.start;
        return {text:text.slice(start,character),start,tokens:part.tokens,format};
    };
    for (const token of model.tokens[line] || []) {
        if (token.kind==='comment' && character>=token.start) return null;
        if (inside(token)) return inString(token);
    }
    return {text:text.slice(0,character),start:0,tokens:model.tokens[line] || []};
}

function split(tokens, separator = ',') {
    const parts = []; let part = [], depth = 0;
    for (const token of tokens) {
        if (token.value === separator && depth === 0) { parts.push(part); part = []; continue; }
        if (['(', '[', '{'].includes(token.value)) depth++;
        if ([')', ']', '}'].includes(token.value)) depth--;
        part.push(token);
    }
    parts.push(part); return parts;
}
function closing(tokens, begin, open = '(', close = ')') {
    let depth = 0;
    for (let i = begin; i < tokens.length; i++) {
        if (tokens[i].value === open) depth++;
        if (tokens[i].value === close && --depth === 0) return i;
    }
    return -1;
}
// Header wrappers are optional; grouping inside expressions is preserved.
function ungroup(tokens) {
    while(tokens[0]?.value==='(' && closing(tokens,0)===tokens.length-1)tokens=tokens.slice(1,-1);
    return tokens;
}
function headerTokens(tokens,binding=false) {
    let end=tokens.findIndex(t=>t.value===';');if(end<0)end=tokens.length;
    if(binding){const as=tokens.findIndex(t=>t.value==='as');if(as>=0)end=Math.min(end,as);}
    return ungroup(tokens.slice(1,end));
}
function arrayDimensions(tokens, start = 0) {
    let end = start;
    const bounds = [];
    while (tokens[end]?.value === '[') {
        let depth = 1;
        const begin = ++end;
        for (; end < tokens.length && depth; end++) {
            if (tokens[end].value === '[') depth++;
            else if (tokens[end].value === ']') depth--;
        }
        bounds.push(tokens.slice(begin, depth ? end : end - 1).map(t => t.value).join(' '));
    }
    return {end, rank: bounds.length, bounds};
}
function rankOf(tokens) { return arrayDimensions(tokens).rank; }
function displayedArrayType(symbol) {
    if (symbol.type?.startsWith('async ')) {
        const resultRank = symbol.resultRank ?? (symbol.taskArray ? 0 : symbol.rank || 0);
        const counts = symbol.counts?.map(n=>'['+n+']').join('') ?? '[]'.repeat(symbol.taskArray || 0);
        return {type: 'async'+counts+symbol.type.slice(5)+'[]'.repeat(resultRank), suffix: ''};
    }
    const brackets = '[]'.repeat(symbol.rank || 0);
    const prefix = symbol.bounds && symbol.bounds.length === symbol.rank
        ? symbol.bounds.map(bound => `[${bound}]`).join('') : brackets;
    return {type: symbol.type + prefix, suffix: ''};
}
function visibilityLabel(symbol) { return symbol.declaringModelId ? `${symbol.visibility || 'public'} ` : symbol.moduleVisibility ? `${symbol.moduleVisibility} ` : ''; }
function typeLabel(symbol) {
    if (symbol.range) return symbol.name;
    if (symbol.encoding) return `str(${symbol.encoding}) ${symbol.name}`;
    const {type, suffix} = displayedArrayType(symbol);
    if (symbol.named) return `${symbol.name}=${type}${suffix}`;
    return `${visibilityLabel(symbol)}${symbol.kind === 'constant' ? 'const ' : ''}${symbol.ref ? symbol.view ? 'view ' : `ref ${symbol.readonly ? 'const ' : ''}` : ''}${type} ${symbol.name}${suffix}${symbol.kind === 'field' && symbol.readonly ? ' (readonly)' : ''}${symbol.defaultText !== undefined ? `=${symbol.defaultText}` : ''}`;
}
function functionLabel(symbol, name = symbol.name) {
    const {type, suffix} = displayedArrayType(symbol);
    return `${visibilityLabel(symbol)}${symbol.constMethod ? 'const ' : symbol.readonly ? 'const ' : ''}${symbol.async ? 'async ' : ''}${type} ${name}(${symbol.params.map(typeLabel).join(', ')})${suffix}`;
}

function parameterQualifier(tokens,start=0) {
    let end=start;
    const view=tokens[end]?.value==='view',ref=view||tokens[end]?.value==='ref';
    if(view){end++;return{end,ref:true,readonly:true,view:true};}
    if(['ref','val'].includes(tokens[end]?.value))end++;
    const readonly=ref&&tokens[end]?.value==='readonly';if(readonly)end++;
    return{end,ref,readonly,view:false};
}
function readBaseType(tokens, start, level) {
    let end = start;
    const unsigned = tokens[start]?.value === 'unsigned';
    if (unsigned) {
        if (!/^int(?:_(?:8|16|32|64|128))?$/.test(tokens[start + 1]?.value || '')) return null;
        end++;
    }
    if (tokens[end]?.kind !== 'id' || KEYWORDS.has(tokens[end].value) && !TYPES.has(tokens[end].value)) return null;
    while (tokens[end + 1]?.value === '.' && tokens[end + 2]?.kind === 'id') end += 2;
    let name = tokens.slice(start, end + 1).map(t => t.value).join(unsigned ? ' ' : '');
    if (tokens[start].libAlias && end === start + 2) name = 'lib.' + tokens[end].value;
    let collection, tagged;
    const map = name === 'lib.Map', set = name === 'lib.Set';
    const option = name === 'lib.Option', result = name === 'lib.Result';
    if ((map || set || option || result) && tokens[end + 1]?.value === '(') {
        const close = closing(tokens, end + 1);
        if (close < 0) return null;
        const args = split(tokens.slice(end + 2, close));
        if (args.length !== (map || result ? 2 : 1)) return null;
        const parts = args.map(part => readCallableType(part, 0, level + 1));
        if (parts.some((part, i) => !part || part.end !== args[i].length)) return null;
        const argument = part => ({type:part.name, rank:part.typeRank || 0, typeRank:part.typeRank, callable:part.callable});
        if (option || result) tagged = {value:argument(parts[0]), error:result ? argument(parts[1]) : undefined};
        else collection = {key:argument(parts[0]), value:set ? undefined : argument(parts[1])};
        name += '(' + parts.map(part => part.name + '[]'.repeat(part.typeRank || 0)).join(', ') + ')';
        end = close;
    }
    const shape = arrayDimensions(tokens, end + 1);
    return {name, end: shape.end, typeRank: shape.rank, bounds: shape.bounds, collection, tagged};
}

function readCallableType(tokens, start = 0, level = 0) {
    if (level > 32) return null;
    if (tokens[start]?.typeAlias) {
        const shape=arrayDimensions(tokens,start+1), inner=tokens[start].typeAlias;
        return {...inner, end:shape.end, typeRank:shape.rank+(inner.typeRank||0),
            bounds:[...shape.bounds,...(inner.bounds||[])]};
    }
    if (tokens[start]?.value === '(') {
        const inner = readCallableType(tokens, start + 1, level + 1);
        if (!inner || tokens[inner.end]?.value !== ')') return null;
        const shape = arrayDimensions(tokens, inner.end + 1);
        return {...inner, end:shape.end, typeRank:shape.rank + (inner.typeRank || 0),
            bounds:[...shape.bounds,...(inner.bounds || [])]};
    }
    if (tokens[start]?.value !== 'func') return readBaseType(tokens, start, level);
    const result = readCallableType(tokens, start + 1, level + 1);
    if (!result || tokens[result.end]?.value !== '(') return null;
    const close = closing(tokens, result.end);
    if (close < 0) return null;
    let parts = split(tokens.slice(result.end + 1, close));
    if (parts.length === 1 && (!parts[0].length || parts[0].length === 1 && ['void', 'Void'].includes(parts[0][0].value))) parts = [];
    const params = [];
    for (const part of parts) {
        const {end: at, ref, readonly, view} = parameterQualifier(part);
        const value = readCallableType(part, at, level + 1);
        if (!value) return null;
        const named = part[value.end]?.kind === 'id';
        const name = named ? part[value.end].value : 'arg' + (params.length + 1);
        params.push({name, type: value.name, ...arrayShape(value, part.slice(value.end + Number(named))),
            ref, readonly, view, callable: value.callable});
    }
    const shape = arrayDimensions(tokens, close + 1);
    const callable = {type: result.name, params, ...arrayShape(result, []),
        kind: 'function', name: '', callable: result.callable};
    const {type, suffix} = displayedArrayType(callable);
    return {name: 'func ' + type + '(' + params.map(typeLabel).join(', ') + ')' + suffix, end: shape.end, callable, typeRank:shape.rank, bounds:shape.bounds};
}
function callableOf(symbol){if(!symbol)return undefined;if(symbol.kind==='function')return symbol;if(symbol.rank)return undefined;return symbol.callable||(/^(?:func)\b/.test(symbol.type||'')?readCallableType(lexLine(symbol.type))?.callable:undefined);}

function hashCollectionShape(symbol) {
    if (!symbol?.rank && /^lib\.(Map|Set)\(/.test(symbol?.type || ''))
        return readCallableType(lexLine(symbol.type))?.collection;
}
function taggedShape(symbol) {
    if (!symbol?.rank && /^lib\.(?:Option|Result)\(/.test(symbol?.type || ''))
        return readCallableType(lexLine(symbol.type))?.tagged;
}
function readType(tokens, start) {
    const task = tokens[start]?.value === 'async';
    const counts = task ? arrayDimensions(tokens, start + 1) : null;
    if (task) start = counts.end;
    const type = readCallableType(tokens, start);
    if (!type || tokens[type.end]?.kind !== 'id') return null;
    return {...type, name: (task ? 'async ' : '') + type.name, task, counts};
}

function arrayShape(type, suffix) {
    const {rank, bounds} = arrayDimensions(suffix);
    return {rank: type.typeRank || rank, typeRank: type.typeRank,
        bounds: type.bounds?.map((bound, i) => bound || bounds[i] || '')};
}

// Keep the original token text and offsets for navigation. Only type parsing
// needs the canonical module name, including for nested type arguments.
function moduleAliases(tokens, lines) {
    const aliases = new Map();
    for (let i = 0; i < tokens.length; i++) {
        if (tokens[i][0]?.value !== 'using' || blockDepth(lines[i])) continue;
        for (const part of split(tokens[i].slice(1))) {
            if (part[1]?.value === 'as' && part[2]?.kind === 'id')
                aliases.set(part[2].value, part[0].value);
        }
    }
    return aliases;
}

function markLibTypes(tokens, aliases) {
    for (let i = 0; i + 3 < tokens.length; i++) {
        if (tokens[i + 1].value !== '.' || tokens[i + 3].value !== '(' ||
            !['Map','Set','Option','Result'].includes(tokens[i + 2].value)) continue;
        let path = tokens[i].value;
        for (let j = 0; j < aliases.size && aliases.has(path); j++) path = aliases.get(path);
        if (path === 'lib') tokens[i].libAlias = true;
    }
}

function analyze(text, uri = '') {
    const declarationShape = (type, suffix) => {
        if (!type.task) return arrayShape(type, suffix);
        const resultRank = type.typeRank || 0;
        const taskArray = type.counts?.rank || 0;
        return {rank: taskArray || resultRank, resultRank, taskArray, counts:type.counts?.bounds};
    };
    const lines = text.split(/\r?\n/);
    const tokens = lines.map(lexLine);
    const scopes = [{ id: 0, parent: null, depth: 0, startLine: 0, endLine: lines.length - 1, kind: 'module' }];
    const aliases = new Map([[0, moduleAliases(tokens, lines)]]);
    const symbols = [], imports = [], usings = [], externs = [], stack = [scopes[0]], tryHeaders=new Map();
    const newScope = (line, depth, kind, parent, headerVisible = false) => {
        const scope = { id: scopes.length, parent: parent.id, depth, startLine: headerVisible ? line : line + 1, endLine: lines.length - 1, headerLine: line, kind };
        scopes.push(scope); return scope;
    };
    const declare = (token, properties) => {
        if (!token || token.kind !== 'id' || KEYWORDS.has(token.value)) return null;
        const symbol = { name: token.value, uri, line: token.line, start: token.start, end: token.end, visibleAfter: lines[token.line].length + 1, rank: 0, ref: false, ...properties };
        symbols.push(symbol); return symbol;
    };
    const declareList = (parts, properties, scope, type = {}) => {
        for(const part of split(parts)){
            const name=part[0];if(!name)continue;
            let depth=0,equal=-1;
            for(let i=1;i<part.length;i++){
                if(!depth&&part[i].value==='='){equal=i;break;}
                if(['(','[','{'].includes(part[i].value))depth++;
                if([')',']','}'].includes(part[i].value))depth--;
            }
            const suffix=part.slice(1,equal<0?part.length:equal);
            const variable=declare(name,{...properties,...declarationShape(type, suffix),visibleAfter:part.at(-1).end+1,
                ...(equal<0?{}:{initializerText:lines[name.line].slice(part[equal].end,part.at(-1).end).trim(),initializerStart:part[equal+1]?.start,initializerEnd:part.at(-1).end})});
            if (variable?.type === 'auto' && equal >= 0) {
                let remaining = bracketDepth(part.slice(equal+1),0);
                if (remaining) {
                    // Resolve a call whose arguments span several physical lines.
                    const chunks = [variable.initializerText];
                    for (let row=name.line+1; remaining && row<tokens.length; row++) {
                        const more = tokens[row].filter(t => t.kind !== 'comment');
                        remaining = bracketDepth(more,remaining);
                        if (more.length) chunks.push(lines[row].slice(0,more.at(-1).end));
                    }
                    if (!remaining) variable.initializerText = chunks.join(' ');
                }
            }
            if(scope.kind==='model'&&variable)scope.owner?.members.push(variable);
        }
    };
    const typeAliases = new Map();
    function aliasInfo(ts) {
        if (ts[0]?.value !== 'using' || ts.at(-2)?.value !== 'as') return null;
        const def = ts.slice(1,-2);
        if (!def.length || !(TYPES.has(def[0].value) || def[0].typeAlias || typeAliases.has(def[0].value) ||
            def.some(t=>t.value==='[' || t.value==='('))) return null;
        const inner = readCallableType(def);
        if (!inner || inner.end !== def.length) return null;
        return {inner, name:ts.at(-1), label:lines[ts[0].line].slice(def[0].start,def.at(-1).end)};
    }
    // Resolve forward references without expanding recursive aliases forever.
    const definitions = tokens.filter(row=>row[0]?.value==='using' && !blockDepth(lines[row[0].line]))
        .map(row=>row.filter(t=>t.kind!=='comment')).filter(row=>row.at(-2)?.value==='as');
    const byName = new Map(definitions.map(row=>[row.at(-1).value,row]));
    function bindAlias(name, active=new Set()) {
        if (typeAliases.has(name)) return typeAliases.get(name);
        const row=byName.get(name);
        if (!row || active.has(name) || active.size>=32) return null;
        active.add(name);
        for (const t of row.slice(1,-2)) if (byName.has(t.value)) t.typeAlias=bindAlias(t.value,active);
        active.delete(name);
        const info=aliasInfo(row);
        if (info) typeAliases.set(name,info.inner);
        return info?.inner;
    }
    for (const name of byName.keys()) bindAlias(name);
    const lineDepths = [];
    let brackets = 0;
    for (let line = 0; line < lines.length; line++) {
        const ts = tokens[line].filter(t => t.kind !== 'comment');
        const continued = brackets > 0;
        brackets = bracketDepth(ts, brackets);
        const indent = lineDepths[line] = continued ? null : blockDepth(lines[line]);
        if (continued || !ts.length) continue;
        while (stack.length > 1 && stack.at(-1).depth > indent) stack.pop().endLine = line - 1;
        const scope = stack.at(-1);
        if (!aliases.has(scope.id)) aliases.set(scope.id, aliases.get(scope.parent));
        const visibleAliases = aliases.get(scope.id);
        if (visibleAliases.size) markLibTypes(ts, visibleAliases);
        if (ts[0]?.value==='using' && scope.id) {
            for (const token of ts.slice(1,-2)) {
                token.typeAlias=symbols.findLast(s=>s.alias && s.name===token.value &&
                    stack.some(parent=>parent.id===s.scopeId))?.alias || typeAliases.get(token.value);
            }
        }
        const alias=aliasInfo(ts);
        if (alias) {
            declare(alias.name,{kind:'type',type:alias.label,scopeId:scope.id,alias:alias.inner});
            continue;
        }
        for (const token of ts) {
            if (token.kind!=='id') continue;
            const local=symbols.findLast(s=>s.alias && s.name===token.value && stack.some(scope=>scope.id===s.scopeId));
            const base=local?.alias || typeAliases.get(token.value);
            if (base) token.typeAlias=base;
        }
        if (['import', 'using'].includes(ts[0].value)) {
            for (const part of split(ts.slice(1))) {
                const importing = ts[0].value === 'import';
                const modifier = part.findIndex((t, i) => i > 0 && part[i - 1].value !== '.' && t.value === (importing ? 'of' : 'as'));
                const pathTokens = modifier < 0 ? part : part.slice(0, modifier);
                const writtenPath = pathTokens.map(t => t.value).join('');
                if (!/^[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*$/.test(writtenPath)) continue;
                const dll = importing && writtenPath.endsWith('.dll') ? writtenPath : null;
                const path = dll ? dll.slice(0, -4) : writtenPath;
                const value = modifier >= 0 ? part[modifier + 1]?.value : null;
                const item = { path, dll, member: importing ? value : null, alias: importing ? null : value, scopeId: scope.id, line, start: pathTokens[0].start, end: pathTokens.at(-1).end, visibleAfter: lines[line].length };
                if (scope.id && item.alias)
                    aliases.set(scope.id, new Map(aliases.get(scope.id)).set(item.alias, item.path));
                (ts[0].value === 'import' ? imports : usings).push(item);
            }
            continue;
        }
        if (indent > 0 && ts[0].value === 'with') {
            let end = line;
            while (brackets > 0 && end + 1 < tokens.length) {
                end++;
                lineDepths[end] = null;
                brackets = bracketDepth(tokens[end], brackets);
            }
            const group = ts[1]?.value === 'task' && ts[3]?.value === 'group';
            const drawing = ts[2]?.value === '.' && ts[3]?.value === 'draw';
            const image = ts[2]?.value === '.' && ts[3]?.value === 'load_image';
            const window = ts[1]?.value === 'gui' && ts[3]?.value === 'open';
            const body = newScope(end, indent + 1, group ? 'asyncGroup' : drawing ? 'canvas' : image ? 'image' : window ? 'window' : 'resource', scope);
            const as = tokens[end].findIndex(t => t.value === 'as');
            if (as >= 0) {
                const type = group ? 'task.Group' : drawing ? 'gui.Canvas' : image ? 'gui.Image' : window ? 'gui.Window' : 'auto';
                const initializerText = tokens.slice(line, end + 1).flat().slice(1)
                    .filter(t => t.line < end || t.start < tokens[end][as].start).map(t => t.value).join('');
                declare(tokens[end][as+1], {kind:'variable', type, rank:0, headerInitializer:true,
                    initializerText, readonly:true, scopeId:body.id, visibleAfter:0});
            }
            stack.push(body);
            line = end;
            continue;
        }
        const visibilityOffset=['public','private'].includes(ts[0]?.value)?1:0;
        if (['model', 'interface', 'enum'].includes(ts[visibilityOffset]?.value) && ts[visibilityOffset+1]?.kind === 'id') {
            const body = newScope(line, indent + 1, ts[visibilityOffset].value, scope, true);
            const model = declare(ts[visibilityOffset+1], { visibility:visibilityOffset?ts[0].value:'public', moduleVisibility:visibilityOffset?ts[0].value:undefined, kind: ts[visibilityOffset].value, type: ts[visibilityOffset+1].value, scopeId: scope.id, bodyScopeId: body.id, members: [], visibleAfter: 0 });
            if (model) model.modelId = `${uri}:${model.line}:${model.start}`;
            body.owner = model; stack.push(body); continue;
        }
        if(scope.kind==='enum' && ts[0]?.kind==='id' && !KEYWORDS.has(ts[0].value)){
            const previous=scope.owner.members.at(-1);
            const raw=ts[1]?.value==='='?ts.slice(2).map(t=>t.value).join(''):undefined;
            let enumValue;
            try{enumValue=raw===undefined?(previous?.enumValue===undefined && previous?undefined:(previous?.enumValue??-1)+1):Number(BigInt(raw.replace(/^0d/i,'')));}catch{}
            const member=declare(ts[0],{kind:'enumMember',type:scope.owner.name,readonly:true,visibility:scope.owner.visibility,
                declaringEnumId:scope.owner.modelId,enumValue,scopeId:scope.id,visibleAfter:0});
            if(member)scope.owner.members.push(member);
            continue;
        }
        const external = scope.id === 0 && ts[0].value === 'extern';
        let index = external ? 1 : 0;
        const visibility = ['public', 'private'].includes(ts[index]?.value) ? ts[index++].value : 'public';
        const constMethod = ['model', 'interface'].includes(scope.kind) && ts[index]?.value === 'const';
        const readonly = constMethod || ts[index]?.value === 'readonly'; if (readonly) index++;
        const member = ['model', 'interface'].includes(scope.kind) ? { visibility, declaringModelId: scope.owner?.modelId } : scope.id===0 ? { visibility,moduleVisibility:visibilityOffset?visibility:undefined } : {};
        const constant = ts[index]?.value === 'const'; if (constant) index++;
        const modifier = ['ref', 'val'].includes(ts[index]?.value) ? ts[index++].value : null;
        if (constant && !['model', 'interface'].includes(scope.kind) && ts[index]?.kind === 'id' &&
            !KEYWORDS.has(ts[index].value) && ts[index + 1]?.value === '=') {
            declareList(ts.slice(index), { ...member, kind: 'constant', type: 'auto', readonly: true, scopeId: scope.id }, scope);
            continue;
        }
        const omittedReturn = (indent === 0 || ['model', 'interface'].includes(scope.kind)) &&
            ts[index]?.kind === 'id' && !KEYWORDS.has(ts[index].value) && ts[index + 1]?.value === '(';
        const declaredType = omittedReturn ? { name: 'auto', end: index } : readType(ts, index);
        if (declaredType) {
            const type = declaredType.name;
            index = declaredType.end - 1;
            const qualifiedStart = index + 1;
            if (external) {
                while (ts[index + 2]?.value === '.' && ts[index + 3]?.kind === 'id') index += 2;
            }
            const name = ts[index + 1];
            if ((indent === 0 || ['model', 'interface'].includes(scope.kind)) && ts[index + 2]?.value === '(') {
                const end = closing(ts, index + 2);
                const body = newScope(line, indent + 1, 'function', scope, true);
                const params = [];
                const parameterTokens = ts.slice(index + 3, end < 0 ? ts.length : end);
                const voidMarker = parameterTokens.length === 1 && ['void', 'Void'].includes(parameterTokens[0].value);
                for (const part of split(voidMarker ? [] : parameterTokens)) {
                    const q=parameterQualifier(part);let p=q.end;
                    const {ref,readonly,view}=q;
                    const encoded = external && part[p]?.value === 'str' && part[p + 1]?.value === '(' &&
                        ['utf8', 'utf16'].includes(part[p + 2]?.value) && part[p + 3]?.value === ')';
                    const parameterType = encoded ? { name:'str', end:p+4, encoding:part[p + 2].value } : readType(part, p) || (part[p]?.kind === 'id' && !KEYWORDS.has(part[p].value) && !TYPES.has(part[p].value) &&
                        (!part[p + 1] || part[p + 1].value === '[') ? { name: 'auto', end: p } : null);
                    if (!parameterType) continue;
                    p = parameterType.end - 1;
                    const equal = part.findIndex((t, n) => n > p + 1 && t.value === '=');
                    const parameter = declare(part[p + 1], { kind: 'parameter', type: parameterType.name, encoding:parameterType.encoding, ...declarationShape(parameterType, part.slice(p + 2, equal < 0 ? part.length : equal)), ref, readonly, view, scopeId: body.id, visibleAfter: part[p + 1]?.end || 0,
                        ...(equal < 0 ? {} : { defaultText: lines[line].slice(part[equal].end, part.at(-1).end).trim() }) });
                    if (parameter) params.push(parameter);
                }
                const fn = declare(name, { ...member, readonly, constMethod, initializer: scope.kind === 'model' && name.value === 'init', kind: 'function', async: declaredType.task, type: type.replace(/^async /, ''), ...arrayShape(declaredType, end < 0 ? [] : ts.slice(end + 1)), params, scopeId: scope.id, bodyScopeId: body.id, visibleAfter: 0 });
                body.owner = fn;
                if (external && fn) {
                    fn.path = ts.slice(qualifiedStart, index + 2).map(t => t.value).join('');
                    externs.push(symbols.pop());
                }
                if (['model', 'interface'].includes(scope.kind)) {
                    scope.owner?.members.push(fn);
                    if (fn?.initializer && scope.owner) scope.owner.initializer = fn;
                    symbols.push({ name: 'this', type: scope.owner?.name, rank: 0, ref: true, readonly, kind: 'parameter', scopeId: body.id, line, start: -1, end: -1, visibleAfter: 0 });
                }
                if (end >= 0 && ts[end + 1]?.value === '=') body.endLine = line;
                else if (scope.kind !== 'interface' && ts.some(t => t.value === ';')) stack.push(body);
                else body.endLine = line;
                continue;
            }
            declareList(ts.slice(index+1), { ...member, kind: scope.kind === 'model' ? 'field' : constant ? 'constant' : 'variable', type, ref: modifier === 'ref', readonly: constant, scopeId: scope.id }, scope, declaredType);
        }
        if (ts[0].value === 'for') {
            const header=headerTokens(ts);
            const index = header[0]?.kind === 'id' && header[1]?.value === ',' ? header[0] : undefined;
            let elementAt = index ? 2 : 0;
            const ref = header[elementAt]?.value === 'ref';
            if (ref) elementAt++;
            const element = header[elementAt];
            if (element?.kind === 'id' && header[elementAt + 1]?.value === 'in') {
                const body = newScope(line, indent + 1, 'for', scope);
                const source = lines[line].slice(header[elementAt + 1].end, header.at(-1).end).trim();
                if (index) declare(index, {kind:'variable', type:'int_64', loop:true, readonly:true, scopeId:body.id});
                declare(element, {kind:'variable', type:'auto', loop:true, ref, readonly:!ref,
                    scopeId:body.id, iterationSource:source});
                stack.push(body);
                continue;
            }
            let depth=0,counter=-1;
            for(let i=0;i<header.length;i++){
                if(header[i].value==='(')depth++;
                if(header[i].value===')')depth--;
                if(depth===0&&['<','<=','>','>='].includes(header[i].value)){counter=i+1;break;}
            }
            const body=newScope(line,indent+1,'for',scope,true);
            if(counter>=0){
                const typed=TYPES.has(header[counter]?.value)?readType(header,counter):null;
                const token=header[typed?typed.end:counter];
                declare(token,{kind:'variable',type:typed?typed.name:'auto',loop:true,scopeId:body.id,visibleAfter:token?.end||0});
            }
            stack.push(body);
        } else if(ts[0].value==='match'){
            const body=newScope(line,indent+1,'match',scope);body.targetText=headerTokens(ts).map(t=>t.value).join('');stack.push(body);
        } else if(ts[0].value==='try'){
            const as=ts.findIndex(t=>t.value==='as');
            tryHeaders.set(`${scope.id}:${indent}`,{binding:as<0?null:ts[as+1],patterns:[]});
            if (ts.some(t => t.value === ';')) {
                const body = newScope(line, indent + 1, 'try', scope);
                const header = headerTokens(ts, true);
                const type = readType(header, 0);
                if (type && header[arrayDimensions(header, type.end + 1).end]?.value === '=') {
                    declareList(header.slice(type.end), {kind:'variable', type:type.name,
                        scopeId:body.id, headerInitializer:true}, body, type);
                }
                stack.push(body);
            }
        } else if(ts[0].value==='case'&&ts.some(t=>t.value===';')){
            const body=newScope(line,indent+1,'case',scope),header=tryHeaders.get(`${scope.id}:${indent}`);
            const patternTokens=headerTokens(ts,true);
            const success=header && patternTokens.length===1 && patternTokens[0].value==='success';
            const errorPrefix=header && patternTokens[0]?.value==='error' &&
                (patternTokens.length===1 || patternTokens.slice(1,4).map(t=>t.value).join('')==='.code==');
            const content=errorPrefix?patternTokens.slice(4):patternTokens;
            const patterns=success?[]:split(content).map(p=>ungroup(p).map(t=>t.value).join('')).filter(Boolean);
            if(header && !success){
                header.patterns.push(...patterns);
                if(header.binding)declare(header.binding,{kind:'variable',type:'io.Error',errorPatterns:header.patterns,legacyErrorBinding:true,readonly:true,scopeId:body.id,visibleAfter:0});
            }
            const as=ts.findIndex(t=>t.value==='as');
            if(as>=0 || errorPrefix)declare(errorPrefix?patternTokens[0]:ts[as+1],{kind:'variable',type:'lib.Error',errorPatterns:patterns,readonly:true,scopeId:body.id,visibleAfter:0});
            stack.push(body);
        } else if(ts[0].value==='finally'&&ts.some(t=>t.value===';')){
            tryHeaders.delete(`${scope.id}:${indent}`);stack.push(newScope(line,indent+1,'finally',scope));
        } else if (['if', 'elif', 'else', 'while', 'case'].includes(ts[0].value) && ts.some(t => t.value === ';')) {
            stack.push(newScope(line, indent + 1, ts[0].value, scope));
        }
    }
    const result={ uri, text, lines, tokens, scopes, symbols, imports, usings, externs, lineDepths };
    indexLambdas(result);return result;
}

function indexLambdas(model) {
    for(let line=0;line<model.tokens.length;line++) {
        const tokens=model.tokens[line];
        for(let i=0;i<tokens.length;i++) {
            if(tokens[i].value!=='func'||tokens[i+1]?.value!=='(')continue;
            const close=closing(tokens,i+1);
            if(close<0||tokens[close+1]?.value!=='=')continue;
            let end=close+2,depth=0;
            for(;end<tokens.length;end++){
                const value=tokens[end].value;
                if(!depth&&[',',')',']','}'].includes(value))break;
                if(['(','[','{'].includes(value))depth++;
                if([')',']','}'].includes(value))depth--;
            }
            const startCharacter=tokens[i].start,endCharacter=tokens[end]?.start??model.lines[line].length;
            const parents=model.scopes.filter(s=>line>=s.startLine&&line<=s.endLine&&
                (s.kind!=='lambda'||startCharacter>s.startCharacter&&endCharacter<=s.endCharacter));
            const parent=parents.sort((a,b)=>b.depth-a.depth||b.id-a.id)[0]||model.scopes[0];
            const scope={id:model.scopes.length,parent:parent.id,kind:'lambda',depth:parent.depth+1,
                startLine:line,endLine:line,startCharacter,endCharacter};
            model.scopes.push(scope);
            const target=parent.kind==='lambda'?undefined:model.symbols.find(s=>s.line===line&&s.initializerStart===startCharacter);
            const expected=target&&callableOf(target),params=[];
            const parts=split(tokens.slice(i+2,close));
            if(parts.length===1&&parts[0].length===1&&['void','Void'].includes(parts[0][0].value))parts.length=0;
            let element;
            const before=model.lines[line].slice(0,startCharacter);
            const query=/\b(?:filter|count|any|all)\s*\(\s*([A-Za-z_]\w*)\s*,\s*$/.exec(before);
            if(query)element=model.symbols.filter(s=>s.name===query[1]&&s.line<=line).at(-1);
            for(let n=0;n<parts.length;n++){
                const part=parts[n],q=parameterQualifier(part);let p=q.end;
                const {ref,readonly,view}=q;
                const typed=readType(part,p),name=typed?part[typed.end]:part[p]?.value==='auto'?part[p+1]:part[p];
                if(!name||name.kind!=='id'||(!typed && TYPES.has(name.value)))continue;
                const inferred=expected?.params[n]||(parts.length===1&&element?{type:element.type,rank:Math.max(0,(element.rank||0)-1)}:undefined);
                const parameter={name:name.value,type:typed?.name||inferred?.type||'auto',...(typed ? arrayShape(typed, part.slice(typed.end+1)) : {rank: inferred?.rank || 0}),
                    ref,readonly,view,kind:'parameter',scopeId:scope.id,line,start:name.start,end:name.end,visibleAfter:tokens[close+1].end,uri:model.uri};
                params.push(parameter);model.symbols.push(parameter);
            }
            scope.params=params;
            if(target){
                const body=tokens.slice(close+2,end),first=body[0];let type=expected?.type||'auto',rank=expected?.rank||0;
                if(!expected){
                    if(body.some(t=>['==','!=','<','<=','>','>=','and','or','xor','not'].includes(t.value)))type='bool';
                    else if(first?.kind==='string')type='str';
                    else if(first?.kind==='number')type=/[.eE]/.test(first.value)?'double':'int';
                    else if(first?.value==='true'||first?.value==='false')type='bool';
                    else if(first?.kind==='id')type=params.find(p=>p.name===first.value)?.type||model.symbols.find(s=>s.name===first.value&&s.line<=line)?.type||'auto';
                }
                target.callable={kind:'function',name:target.name,type,rank,params};
                if(target.type==='auto')target.type='func '+type+'('+params.map(typeLabel).join(', ')+')'+'[]'.repeat(rank);
            }
        }
    }
}

function scopeContains(model, scopeId, line, character) {
    const scope = model.scopes[scopeId];
    if (!scope || line < scope.startLine || line > scope.endLine) return false;
    if(scope.kind==='lambda'&&(character<scope.startCharacter||character>scope.endCharacter))return false;
    if (scope.depth && !model.lines[line]?.trim() && blockDepth(model.lines[line].slice(0, character)) < scope.depth)
        return false;
    return scope.parent === null || scopeContains(model, scope.parent, line, character);
}
function visibleSymbols(model, line, character) {
    return model.symbols.filter(s => s.kind !== 'field' && !['model', 'interface', 'enum'].includes(model.scopes[s.scopeId]?.kind) && scopeContains(model, s.scopeId, line, character) &&
        (s.scopeId === 0 || s.line < line || s.line === line && s.visibleAfter <= character));
}
function visibleUsings(model, line, character) {
    return model.usings.filter(u => scopeContains(model, u.scopeId, line, character) &&
        (u.scopeId === 0 || u.line < line || u.line === line && u.visibleAfter <= character));
}
module.exports = { TYPES, KEYWORDS, lexLine, codeContext, analyze, split, closing, visibleSymbols, visibleUsings, scopeContains, typeLabel, functionLabel, readCallableType, callableOf, hashCollectionShape, taggedShape, indentationColumns, blockPrefix, bracketDepth };
