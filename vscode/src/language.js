'use strict';
const { IMAGE_MEMBERS, CANVAS_MEMBERS, WINDOW_MEMBERS, STANDARD, DLL_SIGNATURES, KEYWORD_COMPLETIONS, properties, TEXT_METHODS } = require('./catalog');
const { TYPES, codeContext, visibleSymbols, visibleUsings, functionLabel, typeLabel, scopeContains, lexLine, closing, split, callableOf, hashCollectionShape, taggedShape } = require('./analysis');
const { declaredName, blocks, usedCases, statementKeyword } = require('./suggestions');
const { initializationContext } = require('./initialization');

function canonicalRandomOperation(name) {
    return name.replace(/^unsigned_int(?=_(?:8|16|32|64|128)$|$)/, 'uint');
}

const ioSubmodules = ['file','path','dir','csv','tsv','dsv','base64','json','sqlite','binary','gzip'];

function environment(project, line, character, headerEnvironments = new Map()) {
    const model = project.model;
    const imports = [...new Set(model.imports.map(i => i.path))];
    const usings = visibleUsings(model, line, character);
    const aliases = new Map();
    const names = new Map();
    const namespace = path => ({ name: path.split('.').at(-1), path, kind: 'namespace', documentation: `${path} 名前空間` });
    const modulesAt = path => model.imports.filter(i => i.path === path);
    const partial = path => {
        const declarations = modulesAt(path);
        return declarations.length > 0 && declarations.every(i => i.member);
    };
    const moduleSymbols = path => {
        const declarations = modulesAt(path), dll = declarations.find(i => i.dll)?.dll;
        const symbols = dll
            ? [...(DLL_SIGNATURES[dll.toLowerCase()] || []), ...(model.externs || []).filter(s => s.path.slice(0, s.path.lastIndexOf('.')) === path)]
            : (project.modules.get(path)?.symbols || []).filter(s => s.scopeId === 0 && s.visibility !== 'private');
        if (!partial(path)) return symbols;
        return symbols.filter(s => (dll || s.kind === 'function') && declarations.some(i => i.member === s.name));
    };
    const exported = (path) => {
        if (['io', 'math', 'lib', 'lib.random', 'time', 'task', 'net', 'plot', 'gui'].includes(path) ||
            (path.startsWith('io.') && ioSubmodules.includes(path.slice(3)))) return namespace(path);
        const randomPrefix = 'lib.random.';
        const builtinPath = path.startsWith(randomPrefix)
            ? randomPrefix + canonicalRandomOperation(path.slice(randomPrefix.length)) : path;
        const builtin = STANDARD.find(s => s.path === builtinPath);
        if (builtin) return builtin;
        const enumeration=STANDARD.find(s=>s.kind==='enum'&&path.startsWith(s.path+'.'));
        if(enumeration)return enumeration.members.find(m=>m.name===path.slice(enumeration.path.length+1));
        const modulePath = imports.filter(p => path === p || path.startsWith(p + '.')).sort((a, b) => b.length - a.length)[0];
        if (modulePath) {
            if (path === modulePath) return { ...namespace(path), partial: partial(path) };
            const name = path.slice(modulePath.length + 1);
            const [head,member]=name.split('.');
            const symbol=moduleSymbols(modulePath).find(s => s.name === head);
            return member?symbol?.kind==='enum'?symbol.members.find(m=>m.name===member):undefined:symbol;
        }
        if (imports.some(p => p.startsWith(path + '.'))) return { ...namespace(path), implicit: true };
        return undefined;
    };
    const resolve = (path, seen = new Set()) => {
        if (seen.has(path) || seen.size > 32) return undefined;
        seen.add(path);
        const [first, ...rest] = path.split('.');
        if (aliases.has(first)) return resolve(aliases.get(first) + (rest.length ? '.' + rest.join('.') : ''), seen);
        if (rest.length && names.get(first)?.kind === 'namespace' && names.get(first).path !== first)
            return resolve(names.get(first).path + '.' + rest.join('.'), seen);
        const container=names.get(first)||model.symbols.find(s=>s.kind==='enum'&&s.name===first&&s.scopeId===0);
        if(rest.length===1&&container?.kind==='enum')return container.members.find(m=>m.name===rest[0]);
        return (!rest.length ? names.get(path) : undefined) || exported(path);
    };
    const members = path => {
        const resolved = resolve(path);
        if(resolved?.kind==='enum')return resolved.members;
        if (resolved?.kind !== 'namespace') return [];
        const full = resolved.path, result = new Map();
        for (const item of STANDARD) if (item.path.startsWith(full + '.') && !item.path.slice(full.length + 1).includes('.')) result.set(item.name, item);
        if (full === 'lib') result.set('random',namespace('lib.random'));
        if (full === 'io') for(const child of ioSubmodules) result.set(child, namespace('io.'+child));
        for (const imported of imports) if (imported.startsWith(full + '.')) {
            const child = imported.slice(full.length + 1).split('.')[0];
            result.set(child, namespace(full + '.' + child));
        }
        for (const symbol of moduleSymbols(full)) result.set(symbol.name, symbol);
        return [...result.values()];
    };
    for (const symbol of STANDARD) if (!symbol.path.includes('.')) names.set(symbol.name, symbol);
    for (const root of ['io', 'math', 'lib', 'time', 'task', 'net', 'plot', 'gui', ...imports.map(p => p.split('.')[0])]) names.set(root, exported(root) || namespace(root));
    // Resolve module aliases first; fixed-point iteration handles global forward references.
    for (let pass = 0; pass <= usings.length; pass++) for (const u of usings) if (u.alias) {
        const target = resolve(u.path);
        if ((target?.kind === 'namespace' && !target.partial) || ['io.print', 'io.input'].includes(target?.path)) aliases.set(u.alias, target.path);
    }
    for (const [name, path] of aliases) names.set(name, { ...resolve(path), name });
    for (const u of usings) if (!u.alias) {
        const target = resolve(u.path);
        if (target?.partial) continue;
        if (target?.kind === 'namespace' && !target.implicit) for (const item of members(target.path)) {
            if (item.typeParameters || ['lib','task'].includes(target.path) && ['Error','ErrorCode'].includes(item.name)) continue;
            if (item.path === 'io.Table' || item.path === 'io.TableGroup') continue;
            names.set(item.name, item);
        }
        else if (target) names.set(u.path.split('.').at(-1), target);
    }
    for (const symbol of visibleSymbols(model, line, character)) names.set(symbol.name, symbol);
    const modelType = symbol => {
        if (!symbol || symbol.rank) return undefined;
        const source = symbol.uri && symbol.uri !== model.uri ? [...project.modules.values()].find(m => m.uri === symbol.uri) : model;
        const local = source?.symbols.find(s => ['model', 'interface', 'enum'].includes(s.kind) && s.scopeId === 0 && s.name === symbol.type);
        if (local) return local;
        const found = source && source !== model ? environment({ ...project, model: source }, symbol.line || 0, source.lines[symbol.line || 0]?.length || 0).resolve(symbol.type || '') : resolve(symbol.type || '');
        return ['model', 'interface', 'enum'].includes(found?.kind) ? found : undefined;
    };
    const owner = model.scopes.filter(s => s.kind === 'model' && scopeContains(model, s.id, line, character)).at(-1)?.owner;
    const canAccess = member => member.visibility !== 'private' || member.declaringModelId === owner?.modelId;
    for(const [name,symbol] of names)if(symbol.errorPatterns){
        const domains=symbol.errorPatterns.map(pattern=>resolve(pattern)?.type);
        const io=domains.length&&domains.every(type=>type==='io.ErrorCode');
        const net=domains.length&&domains.every(type=>type==='net.ErrorCode');
        const task=domains.length&&domains.every(type=>type==='task.ErrorCode');
        const sqlite=domains.length&&domains.every(type=>type==='io.sqlite.ErrorCode');
        names.set(name,{...symbol,type:io?'io.Error':net?'net.Error':task?'task.Error':sqlite?'io.sqlite.Error':'lib.Error'});
    }
    const env={ names, resolve, members, modelType, canAccess };
    const headerEnvironment = (line) => {
        if (!headerEnvironments.has(line))
            headerEnvironments.set(line, environment(project, line, model.lines[line].length, headerEnvironments));
        return headerEnvironments.get(line);
    };
    // Infer known call results and text chains for subsequent completion without
    // executing user functions or requiring a compiler during indexing.
    const lambda=project.model.scopes.filter(s=>s.kind==='lambda'&&scopeContains(project.model,s.id,line,character)).at(-1);
    if(lambda)for(const [name,symbol] of names)if(['variable','constant','parameter'].includes(symbol.kind)&&symbol.scopeId!==lambda.id)names.set(name,{...symbol,readonly:true,captured:true});
    for(let pass=0;pass<4;pass++)for(const [name,symbol] of names){
        if(symbol.type!=='auto')continue;
        if (symbol.iterationSource) {
            const header = headerEnvironment(symbol.line);
            const source = receiverSymbol(header, symbol.iterationSource);
            if (source?.type === 'gui.Window' || (source?.type === 'gui.Event' && /\.frames\s*\(/.test(symbol.iterationSource))) names.set(name, {...symbol, type:'gui.Event', rank:0});
            else if (source?.rank && (!source.type.startsWith('async ') || source.taskArray)) {
                const item = receiverSymbol(header, '(' + symbol.iterationSource + ')[0]');
                if (item) names.set(name, {...symbol, type:item.type, rank:item.rank,
                    taskArray:item.taskArray, resultRank:item.resultRank});
            }
            continue;
        }
        const initializer=(symbol.initializerText||'').trim();
        const initializerEnv = symbol.headerInitializer ? headerEnvironment(symbol.line) : env;
        const subscript = /^[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*\s*\[/.test(initializer);
        const possibleSetOperation = /\b(?:or|and|xor)\b|-/.test(initializer);
        if(!subscript && !possibleSetOperation && !initializer.startsWith('[') && !/\.(?:value|has_value|ok|error)\s*$|\.(?:contains|starts_with|ends_with|find|trim|split|replace)\s*\(|^\s*(?:await\s+)?[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*\s*\(|^\s*await\b|^\s*[A-Za-z_]\w*(?:\[[^\]]+\])*\s*$/.test(initializer))continue;
        const inferred=receiverSymbol(initializerEnv,symbol.initializerText,false,subscript || possibleSetOperation);
        if(inferred?.kind==='function' && /^[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*$/.test(initializer)){names.set(name,{...symbol,type:'func '+functionLabel({...inferred,name:'',moduleVisibility:undefined,declaringModelId:undefined}),rank:0,callable:inferred});continue;}
        if(inferred?.type && inferred.type!=='auto')names.set(name,{...symbol,type:inferred.type,rank:inferred.rank||0,callable:inferred.callable,taskArray:inferred.taskArray,resultRank:inferred.resultRank});
    }
    return env;
}

function snippetCall(symbol, name = symbol.name) {
    if (symbol.builtin && /^complex(?:_(?:64|128))?$/.test(symbol.path)) return `${name}(real=\${1:0.0}, imag=\${2:0.0})`;
    const params=symbol.builtin ? symbol.params.filter(p=>!p.optional) : symbol.params;
    if (!params.length && symbol.params.length) return `${name}($0)`;
    return `${name}(${params.map((p, i) => `${p.named ? p.name+'=' : p.ref ? p.view ? 'view ' : 'ref ' : ''}\${${i + 1}:${p.placeholder || p.default || p.name}}`).join(', ')})`;
}
function completion(symbol, label = symbol.name) {
    if (symbol.typeParameters) {
        const parameters = symbol.typeParameters;
        const labels = parameters.map(parameter => parameter.label).join(', ');
        const snippet = parameters.map((parameter, i) => '${' + (i + 1) + ':' + parameter.initial + '}').join(', ');
        return {label,kind:'type',detail:`${symbol.path}(${labels})`,documentation:symbol.documentation,
            insertText:`${label}(${snippet}) `,snippet:true,symbol};
    }
    return { label, kind: symbol.kind, detail: ['model', 'interface', 'enum'].includes(symbol.kind) ? `${symbol.kind} ${label}` : symbol.kind === 'function' ? functionLabel(symbol, label) : symbol.type ? typeLabel({ ...symbol, name: label }) : symbol.path,
        documentation: symbol.documentation || (symbol.visibility === 'private' ? 'private: 宣言元のモデル内からのみアクセスできます' : symbol.kind === 'function' ? 'ユーザー定義関数' : symbol.kind === 'constant' ? '定数' : 'ユーザー定義の変数'),
        insertText: symbol.kind === 'function' ? snippetCall(symbol, label) : label,
        snippet: symbol.kind === 'function', symbol };
}

function literalType(tokens) {
    const signed = tokens.length === 2 && ['+', '-'].includes(tokens[0].value);
    const token = signed ? tokens[1] : tokens[0];
    if (!token || tokens.length > (signed ? 2 : 1)) return undefined;
    const raw = token.value;
    if (!signed && ['true', 'false'].includes(raw)) return 'bool';
    if (token.kind !== 'number') return undefined;
    const basePrefix = /^0[bodx]/i.test(raw);
    if (!basePrefix && (raw.startsWith('i') || raw.endsWith('i'))) return 'complex_128';
    if (!basePrefix && /[.eE]/.test(raw)) {
        const value = Number(raw);
        return !Number.isFinite(value) || (Math.abs(value) < 2 ** -1022 && /[1-9]/.test(raw.split(/[eE]/)[0])) ? 'quadruple' : 'double';
    }
    if (raw.length > 130) return undefined;
    try {
        const integer = BigInt(raw.replace(/^0d/i, ''));
        if (integer >= (1n << 128n)) return undefined;
        const decimal = !basePrefix || /^0d/i.test(raw);
        if (integer > 0xffffffffffffffffn)
            return decimal && integer >= (1n << 127n) ? 'uint_128' : 'int_128';
        if (integer >= (1n << 63n) && decimal) {
            if (signed && tokens[0].value === '-' && integer === (1n << 63n)) return 'int_64';
            return 'uint_64';
        }
        const minLiteral = signed && tokens[0].value === '-' && integer === 2147483648n;
        return integer <= 2147483647n || minLiteral ? 'int' : 'int_64';
    } catch {
        return undefined;
    }
}

function integerShape(type) {
    const match = /^(u?int|unsigned int)(?:_(8|16|32|64|128))?$/.exec(type);
    return match && {unsigned:match[1] !== 'int', width:Number(match[2] || 32)};
}

function commonElementType(left, right) {
    if (left === right) return left;
    if (['str', 'char'].includes(left) && ['str', 'char'].includes(right)) return 'str';
    const reals = ['half', 'float', 'double', 'quadruple'];
    const complex = ['complex', 'complex_64', 'complex_128'];
    const a = integerShape(left), b = integerShape(right);
    if ((!a && !reals.includes(left) && !complex.includes(left)) ||
        (!b && !reals.includes(right) && !complex.includes(right))) return undefined;
    if (complex.includes(left) || complex.includes(right))
        return [left, right].some(t => t === 'complex_128' || t === 'double') ? 'complex_128' : 'complex';
    if (!a || !b) return reals[Math.max(reals.indexOf(left), reals.indexOf(right))];
    let width = Math.max(a.width, b.width);
    if (a.unsigned !== b.unsigned && (a.unsigned ? a.width >= b.width : b.width >= a.width)) width *= 2;
    if (width > 128) return undefined;
    return (a.unsigned && b.unsigned ? 'uint' : 'int') + (width === 32 ? '' : '_' + width);
}

function callableShape(symbol) {
    return functionLabel({...symbol, moduleVisibility:undefined, declaringModelId:undefined,
        params:symbol.params.map(p => ({...p, name:''}))}, '');
}

function arrayLiteralSymbol(env, text, tokens, includePrivate) {
    let element, hasNone = false;
    for (const part of split(tokens)) {
        if (!part.length) return undefined;
        if (part.length===2 && part[0].value==='[' && part[1].value===']') continue;
        if (part.length === 1 && part[0].value === 'none') {
            hasNone = true;
            continue;
        }
        const literal = literalType(part);
        const item = literal ? {type:literal, rank:0} :
            receiverSymbol(env, text.slice(part[0].start, part.at(-1).end), includePrivate);
        if (!item?.type || item.type === 'auto' || item.kind === 'namespace' ||
            ['enum','model','interface'].includes(item.kind)) return undefined;
        const callable = item.callable || callableOf(item);
        const type = item.kind === 'function' ?
            'func ' + functionLabel({...item, name:'', moduleVisibility:undefined, declaringModelId:undefined}) : item.type;
        const shape = {type, rank:item.rank || 0, taskArray:item.taskArray || 0, resultRank:item.resultRank, callable};
        if (!element) element = shape;
        else {
            if (element.rank !== shape.rank || element.taskArray !== shape.taskArray ||
                element.resultRank !== shape.resultRank) return undefined;
            if (element.type !== type) {
                if (element.callable && callable && callableShape(element.callable) === callableShape(callable)) continue;
                const common = !element.rank && !element.callable && !callable && commonElementType(element.type, type);
                if (!common) return undefined;
                element.type = common;
            }
        }
    }
    if (!element || hasNone && !element.callable) return undefined;
    if (element.type.startsWith('async '))
        return {...element, kind:'variable', taskArray:element.taskArray + 1,
            rank:element.taskArray ? element.rank + 1 : 1, resultRank:element.resultRank ?? element.rank};
    return {...element, kind:'variable', rank:element.rank + 1};
}

function sliceSelector(tokens) {
    const order = ['<', '<=', '>', '>='];
    let depth = 0, absolute = false;
    for (let i = 0; i < tokens.length; i++) {
        const {kind, value} = tokens[i];
        if (kind !== 'punct') continue;
        if (['(', '[', '{'].includes(value)) depth++;
        else if ([')', ']', '}'].includes(value)) depth--;
        else if (depth === 0 && value === '|') absolute = !absolute;
        else if (depth === 0 && !absolute && [...order, '==', '!=', ','].includes(value)) {
            if (!order.includes(value)) return false;
            const binding = tokens[i + 1];
            if (binding?.kind !== 'id') return false;
            if (order.includes(tokens[i + 2]?.value)) return true;
            const name = binding.value === 'unsigned' ? i + 3 : i + 2;
            return tokens[name]?.kind === 'id' && order.includes(tokens[name + 1]?.value);
        }
    }
    return false;
}

function hashCollectionMembers(symbol) {
    const shape = hashCollectionShape(symbol);
    if (!shape) return undefined;
    const {key,value} = shape;
    const parameter = {...key,name:value ? 'key' : 'value'};
    const methods = [
        {name:'contains',type:'bool',rank:0,params:[parameter],documentation:'登録済みか調べる。'},
        {...key,name:value ? 'keys' : 'values',rank:1,typeRank:1,params:[],documentation:'登録順の配列を返す。'},
    ];
    if (value)
        methods.unshift({...optionSymbol(value),name:'get',params:[parameter],
            mapFallback:{...value,name:'get',kind:'function',builtin:true,params:[parameter,{...value,name:'fallback'}]},
            documentation:'キーが未登録なら空のOptionを返す。第2引数を指定した場合は、未登録時にその値を返す。'});
    if (!symbol.readonly && !symbol.temporary) {
        if (!value)
            methods.push({name:'append',type:'bool',rank:0,params:[parameter],documentation:'要素を新規登録できた場合にtrueを返す。'});
        methods.push({name:'remove',type:'bool',rank:0,params:[parameter],documentation:'削除できた場合にtrueを返す。'});
    }
    return [properties.length, ...methods.map(method => ({...method,kind:'function',builtin:true}))];
}
function optionSymbol(payload) {
    return {kind:'variable',type:'lib.Option(' + payload.type + '[]'.repeat(payload.rank || 0) + ')',rank:0};
}

function taggedMembers(symbol) {
    const shape = taggedShape(symbol);
    if (!shape) return undefined;
    const {value, error} = shape;
    const members = [
        {name:error ? 'ok' : 'has_value',type:'bool',kind:'field',readonly:true,builtin:true,
            documentation:error ? '成功ならtrueを返す。' : '値が入っていればtrueを返す。'},
        {...value,name:'value',kind:'field',readonly:true,temporary:true,builtin:true,
            documentation:error ? '成功時の値を返す。失敗時はinvalid_result_accessが発生する。' : '入っている値を返す。空の場合はempty_optionが発生する。'},
        {...value,name:'value_or',kind:'function',temporary:true,builtin:true,params:[{...value,name:'fallback'}],
            documentation:error ? '失敗時は引数を返す。引数は常に評価する。' : '空の場合は引数を返す。引数は常に評価する。'},
    ];
    if (error)
        members.push({...error,name:'error',kind:'field',readonly:true,temporary:true,builtin:true,
            documentation:'失敗理由を返す。成功時はinvalid_result_accessが発生する。'});
    return members;
}

const setOperators = new Set(['or', 'and', 'xor', '-']);

// All operands must have the same Set type, so splitting at the top-level
// operators suffices to infer the result type regardless of their precedence.
function setOperationSymbol(env, text, tokens, includePrivate) {
    const starts = [0];
    let depth = 0;
    for (let i = 0; i < tokens.length; i++) {
        const {kind, value} = tokens[i];
        if (kind === 'punct' && ['(', '[', '{'].includes(value)) depth++;
        else if (kind === 'punct' && [')', ']', '}'].includes(value)) depth--;
        else if (depth === 0 && kind !== 'string' && kind !== 'comment' && setOperators.has(value)) {
            if (starts.at(-1) === i) return undefined;
            starts.push(i + 1);
        }
    }
    if (starts.length === 1 || starts.at(-1) === tokens.length) return undefined;

    let result, element;
    for (let i = 0; i < starts.length; i++) {
        const start = tokens[starts[i]].start;
        const end = i + 1 < starts.length ? tokens[starts[i + 1] - 1].start : text.length;
        const operand = receiverSymbol(env, text.slice(start, end), includePrivate, true);
        const shape = hashCollectionShape(operand);
        if (!shape || shape.value) return undefined;
        const integer = integerShape(shape.key.type);
        const type = integer ? `${integer.unsigned ? 'uint' : 'int'}_${integer.width}` : shape.key.type;
        if (result && element !== type) return undefined;
        if (!result) {
            result = operand;
            element = type;
        }
    }
    return {...result,kind:'variable',ref:false,view:false,readonly:false,temporary:true,expression:text};
}

function receiverSymbol(env, text, includePrivate = false, requireStart = false) {
    text=text.trim().replace(/\.\s*$/, '');
    const tokens=lexLine(text);
    const algebra = setOperationSymbol(env, text, tokens, includePrivate);
    if (algebra) return algebra;
    if(text.startsWith('await ')) {
        const value=receiverSymbol(env,text.slice(6),includePrivate,requireStart);
        if (!value?.type?.startsWith('async ') || value.taskArray) return undefined;
        const rank = value.resultRank ?? value.rank ?? 0;
        return {...value,type:value.type.slice(6),kind:'variable',rank,typeRank:rank,resultRank:undefined};
    }
    const valueOf = symbol => ({...symbol,kind:'variable',readonly:false,type:symbol.async?'async '+symbol.type:symbol.type,async:false});
    const memberOf = (symbol,name) => {
        if(symbol.kind==='enum')return symbol.members.find(m=>m.name===name);
        if(symbol.kind==='namespace')return env.resolve(symbol.path+'.'+name);
        const tagged = taggedMembers(symbol);
        if (tagged && name !== 'addr') return tagged.find(item => item.name === name);
        const collection = hashCollectionMembers(symbol);
        if(collection && name !== 'addr' && name !== 'value') return collection.find(item => item.name === name);
        if (symbol.type === 'gui.Image') return IMAGE_MEMBERS.find(item => item.name === name);
        if (symbol.type === 'gui.Canvas') return CANVAS_MEMBERS.find(item => item.name === name);
        if (symbol.type === 'gui.Window') return WINDOW_MEMBERS.find(item => item.name === name);
        if(symbol.type==='task.Group')return name==='cancel'?properties.cancel:undefined;
        if(symbol.type?.startsWith('async ') && !symbol.taskArray)return name==='cancel'?properties.cancel:name==='done'?{name,type:'bool',kind:'field',rank:0,readonly:true}:name==='state'?{name,type:'task.State',kind:'field',rank:0,readonly:true}:undefined;
        if(name==='value')return env.modelType(symbol)?.kind==='interface'?undefined:symbol;
        if(!symbol.rank && ['str','char'].includes(symbol.type)) {
            if(name==='length')return properties.length;
            const method=TEXT_METHODS.find(m=>m.name===name);if(method)return method;
        }
        if(symbol.rank){
            if(name==='length')return properties.length;
        }
        if(!symbol.rank && /^complex(?:_(?:64|128))?$/.test(symbol.type) && ['real','imag'].includes(name))
            return {...properties[name],type:symbol.type==='complex_128'?'double':'float'};
        const model = env.modelType(symbol);
        const memberName = model?.path === 'lib.random.Random' ? canonicalRandomOperation(name) : name;
        const member = model?.members.find(m => m.name === memberName);
        if (model?.path === 'io.sqlite.Connection' || model?.path === 'io.sqlite.Transaction') return member;
        if(!member || !includePrivate && (!env.canAccess(member) || symbol.readonly && member.kind==='function' && !member.readonly))return undefined;
        return member.kind==='field' && symbol.readonly?{...member,readonly:true}:member;
    };
    // Parse suffix expressions with balanced calls/indices. The lexer keeps dots
    // and brackets inside string arguments out of this traversal.
    for(let start=0;start<tokens.length && (!requireStart || start === 0);start++){
        if(start && tokens[start-1].value==='.')continue;
        let i=start,symbol;
        if (tokens[i].value === '(') {
            const end = closing(tokens, i);
            if (end < 0) continue;
            symbol = receiverSymbol(env, text.slice(tokens[i].end, tokens[end].start), includePrivate, requireStart);
            i = end + 1;
        } else if (tokens[i].value === '[') {
            if (i && (['id','number','string'].includes(tokens[i-1].kind) || [')',']'].includes(tokens[i-1].value))) continue;
            const end = closing(tokens, i, '[', ']');
            if (end < 0) continue;
            symbol = arrayLiteralSymbol(env, text, tokens.slice(i + 1, end), includePrivate);
            if (!symbol) return undefined;
            i = end + 1;
        } else if (tokens[i].kind === 'string') {
            symbol = {kind:'variable',type:'str',rank:0};
            i++;
        } else if (tokens[i].kind === 'id') {
            symbol = env.names.get(tokens[i].value);
            i++;
        } else continue;
        while(symbol && i<tokens.length){
            const token=tokens[i];
            if(token.value==='.' && tokens[i+1]?.kind==='id'){
                symbol=memberOf(symbol,tokens[i+1].value);i+=2;
            }else if(token.value==='['){
                const end=closing(tokens,i,'[',']');
                if(end<0)break;
                const collection = hashCollectionShape(symbol);
                if (collection) {
                    if (!collection.value) break;
                    symbol = {...collection.value,kind:'variable',temporary:true,uri:symbol.uri};
                    i = end + 1;
                    continue;
                }
                if(symbol.type?.startsWith('async ') && !symbol.taskArray || !symbol.rank && !['str','char'].includes(symbol.type))break;
                if (sliceSelector(tokens.slice(i + 1, end))) {
                    if (!symbol.rank) break;
                    symbol = {...valueOf(symbol), ref:false, view:false, temporary:true};
                    i = end + 1;
                    continue;
                }
                symbol=symbol.taskArray?{...valueOf(symbol),taskArray:symbol.taskArray-1,rank:symbol.taskArray===1?symbol.resultRank:Math.max(0,symbol.rank-1)}:{...valueOf(symbol),readonly:symbol.readonly,rank:Math.max(0,(symbol.rank||0)-1),type:symbol.rank?symbol.type:'char'};i=end+1;
            }else if(token.value==='('){
                const end=closing(tokens,i);if(end<0 || !['function','model','enum'].includes(symbol.kind)&&!callableOf(symbol))break;
                if(symbol.kind!=='function'&&callableOf(symbol))symbol={...callableOf(symbol),name:symbol.name};
                if (['io.json.parse','io.json.read','io.json.Value.read','io.binary.decode','io.binary.read','io.sqlite.Row.get'].includes(symbol.path)) {
                    const target = split(tokens.slice(i+1,end)).find(arg=>arg[0]?.value==='type'&&arg[1]?.value==='=');
                    const type = target?.slice(2).map(token=>token.value).join('');
                    symbol = type ? {...valueOf(symbol),type:type.replace(/(\[\])+$/,''),rank:(type.match(/\[\]/g)||[]).length} : valueOf(symbol);
                } else if (symbol.path?.startsWith('lib.random.') && ['normal','choice'].includes(symbol.name)) {
                    const args = split(tokens.slice(i + 1, end));
                    const part = args[0];
                    const input = symbol.name === 'choice' && part?.length && receiverSymbol(env, text.slice(part[0].start,part.at(-1).end),includePrivate);
                    symbol = {...valueOf(symbol),type:input?.type || symbol.type,rank:args.some(arg=>arg[0]?.value==='size' && arg[1]?.value==='=') ? 1 : 0};
                } else if (symbol.path === 'math.matmul' || symbol.path === 'math.polyval') {
                    const part = split(tokens.slice(i + 1, end))[1];
                    const right = part?.length && receiverSymbol(env, text.slice(part[0].start, part.at(-1).end), includePrivate);
                    symbol = {...valueOf(symbol), rank:right?.rank ?? (symbol.path === 'math.polyval' ? 0 : 1)};
                } else if (symbol.path === 'lib.interp' || symbol.path?.startsWith('math.') && symbol.name !== 'norm' && (symbol.params?.length === 1 || ['clamp','remap'].includes(symbol.name))) {
                    const part = split(tokens.slice(i + 1, end))[0];
                    const input = part?.length && receiverSymbol(env, text.slice(part[0].start, part.at(-1).end), includePrivate);
                    symbol = {...valueOf(symbol),rank:input?.rank || 0};
                } else if (symbol.mapFallback) {
                    const args = split(tokens.slice(i + 1, end));
                    symbol = valueOf(args.length === 2 ? symbol.mapFallback : symbol);
                } else if (symbol.optionConstructor) {
                    const args = split(tokens.slice(i + 1, end));
                    const part = args[0];
                    const literal = args.length === 1 && literalType(part);
                    const payload = literal ? {type:literal} : args.length === 1 && part.length &&
                        receiverSymbol(env, text.slice(part[0].start, part.at(-1).end), includePrivate, true);
                    symbol = payload?.type && payload.type !== 'auto' ? optionSymbol(payload) : valueOf(symbol);
                } else if (symbol.tableColumn) {
                    const args = split(tokens.slice(i + 1, end));
                    const type = args.find(part => part[0]?.value === 'type' && part[1]?.value === '=')?.slice(2)
                        .map(token => token.value).join(' ');
                    symbol = {...valueOf(symbol), type: type || 'str'};
                } else if (symbol.aggregate) {
                    const part = split(tokens.slice(i + 1, end))[0];
                    const input = part?.length && receiverSymbol(env, text.slice(part[0].start, part.at(-1).end), includePrivate);
                    let type = input?.rank === 1 ? input.type : 'auto';
                    const integer = integerShape(type);
                    if (type !== 'auto' && symbol.aggregate === 'mean')
                        type = type === 'quadruple' || integer?.width >= 64 ? 'quadruple' : 'double';
                    else if (type !== 'auto' && symbol.aggregate === 'sum')
                        type = integer ? (integer.unsigned ? 'uint_' : 'int_') + (integer.width <= 32 ? 64 : 128)
                                       : type === 'quadruple' ? 'quadruple' : 'double';
                    symbol = {...valueOf(symbol), type};
                } else if(symbol.collectionQuery){
                    const argumentsText=text.slice(tokens[i].end,tokens[end].start),part=split(lexLine(argumentsText))[0];
                    const first=part?.length&&receiverSymbol(env,argumentsText.slice(part[0].start,part.at(-1).end),includePrivate);
                    if (symbol.collectionQuery === 'find')
                        symbol = first?.rank ? optionSymbol({...first,rank:first.rank-1}) : valueOf(symbol);
                    else symbol=first?{...first,kind:'variable',readonly:false}:valueOf(symbol);
                } else if(symbol.builtin && ['task.all','task.with_timeout'].includes(symbol.path)) {
                    const argumentsText=text.slice(tokens[i].end,tokens[end].start),argTokens=split(lexLine(argumentsText))[0];
                    const first=argTokens?.length && receiverSymbol(env,argumentsText.slice(argTokens[0].start,argTokens.at(-1).end),includePrivate);
                    if (first?.type?.startsWith('async ') && (first.taskArray || 0) <= (symbol.path === 'task.all' ? 1 : 0)) {
                        const resultRank = (first.resultRank ?? first.rank ?? 0) + Number(symbol.path === 'task.all');
                        symbol = {...first,kind:'variable',readonly:false,taskArray:0,rank:resultRank,resultRank};
                    } else symbol = valueOf(symbol);
                } else symbol=valueOf(symbol);
                i=end+1;
            }else break;
        }
        if(symbol && i===tokens.length)return {...symbol,expression:text.slice(tokens[start].start).replace(/\.\s*$/,'')};
    }
    return undefined;
}

function receiverMembers(project, env, text) {
    const symbol = receiverSymbol(env, text.slice(0, -1));
    if (!symbol || !['variable', 'constant', 'parameter', 'field'].includes(symbol.kind)) return [];
    if (symbol.type === 'gui.Image') return IMAGE_MEMBERS;
    if (symbol.type === 'gui.Canvas') return CANVAS_MEMBERS;
    if (symbol.type === 'gui.Window') return WINDOW_MEMBERS;
    if(symbol.type==='task.Group')return [properties.cancel];
    if(symbol.type?.startsWith('async ') && !symbol.taskArray)return [properties.cancel,{name:'done',type:'bool',kind:'field',rank:0,readonly:true},{name:'state',type:'task.State',kind:'field',rank:0,readonly:true}];
    const tagged = taggedMembers(symbol);
    if (tagged) {
        if (!symbol.readonly && /^[A-Za-z_]\w*\.$/.test(text.trim())) return [properties.addr, ...tagged];
        return tagged;
    }
    const rank = symbol.rank || 0, result = [];
    const contract = env.modelType(symbol)?.kind === 'interface';
    if (!contract && /^[A-Za-z_]\w*\.$/.test(text.trim())) {
        if (!symbol.readonly) result.push(properties.addr);
        result.push({ ...properties.value, type: symbol.type });
    }
    const collection = hashCollectionMembers(symbol);
    if (collection) return [...result, ...collection];
    const model = env.modelType(symbol);
    if (model?.path === 'io.sqlite.Connection' || model?.path === 'io.sqlite.Transaction')
        return model.members.filter(m => !symbol.headerInitializer || m.name !== 'close');
    if (model && model.kind!=='enum') result.push(...model.members.filter(m => !m.initializer && env.canAccess(m) && (!symbol.readonly || m.kind !== 'function' || m.readonly)).map(m => m.kind === 'field' && symbol.readonly ? { ...m, readonly: true } : m));
    if (!rank && /^complex(?:_(?:64|128))?$/.test(symbol.type)) {
        const type=symbol.type==='complex_128'?'double':'float';
        result.push({...properties.real,type},{...properties.imag,type});
    }
    if (rank || ['str', 'char'].includes(symbol.type)) result.push(properties.length);
    if (!rank && ['str','char'].includes(symbol.type)) result.push(...TEXT_METHODS);
    if (rank && !symbol.readonly && !symbol.temporary) {
        const elementRank = symbol.taskArray === 1 ? symbol.resultRank || 0 : rank - 1;
        const append = {...properties.append, params:[{...properties.append.params[0],
            type:symbol.type, rank:elementRank, optional:!symbol.taskArray}]};
        result.push(append, properties.remove_at, properties.clear);
    }
    return result;
}
function enumContext(project,env,line,character,text){
    const call = callAt(project.model,line,character);
    if (call?.argName === 'scale' && env.resolve(call.path)?.path === 'gui.open')
        return env.resolve('gui.ScaleMode');
    const query = call && /^(\w+)\.is_(key|mouse)_(?:down|pressed|released)$/.exec(call.path);
    if (query && call.argument === 0 && receiverSymbol(env,query[1])?.type === 'gui.Window' &&
        /^\s*\w*$/.test(project.model.lines[line].slice(call.argStart,character)))
        return env.resolve(query[2] === 'key' ? 'gui.Key' : 'gui.MouseButton');
    if(/^\s*case\b/.test(text)){
        if(!project.model.scopes.some(s=>s.kind==='match'&&scopeContains(project.model,s.id,line,character)))return env.resolve('io.ErrorCode');
        const scope=project.model.scopes.filter(s=>s.kind==='match'&&scopeContains(project.model,s.id,line,character)).at(-1);
        const target=scope&&(env.resolve(scope.targetText)||receiverSymbol(env,scope.targetText));
        const type=env.modelType(target);return type?.kind==='enum'?type:undefined;
    }
    const expected=initializationContext(project,env,line,character,receiverSymbol,true);
    const type=env.modelType(expected);
    if(type?.kind==='enum')return type;
    const comparison=/([A-Za-z_]\w*(?:(?:\[[^\]]*\])|(?:\.[A-Za-z_]\w*))*)\s*(?:==|!=)\s*\w*$/.exec(text);
    const target=comparison&&receiverSymbol(env,comparison[1]);
    const compared=env.modelType(target);return compared?.kind==='enum'?compared:undefined;
}

const typeQualifiers = new Set(['public','private','const','readonly','ref','view','val','async','unsigned']);
function declarationTypeContext(model, line, context, before, after) {
    if (context.start || /^\s*\(/.test(after)) return false;
    const tokens = lexLine(before);
    if (tokens.every(t => typeQualifiers.has(t.value))) return true;
    const header = model.scopes.some(s => s.kind === 'function' && s.headerLine === line);
    const begin = tokens.findIndex(t => t.value === '(');
    if (!header || begin < 0 || closing(tokens, begin) >= 0) return false;
    return split(tokens.slice(begin + 1)).at(-1).every(t => typeQualifiers.has(t.value));
}

function tryCaseContext(model, line) {
    const current = model.lineDepths[line];
    if (current === null) return undefined;
    let hasCase = false, fallback = false;
    for (let row = line - 1; row >= 0; row--) {
        const tokens = model.tokens[row].filter(t => t.kind !== 'comment');
        const depth = model.lineDepths[row];
        if (!tokens.length || depth === null || depth > current) continue;
        if (depth < current) return undefined;
        if (tokens[0].value === 'try') return {hasCase, fallback};
        if (tokens[0].value !== 'case') return undefined;
        hasCase = true;
        const header = tokens.slice(1).map(t => t.value).join('');
        if (/^(?:\(error\)|\(\))(?=;|as)|^(?:;|as)/.test(header)) fallback = true;
    }
    return undefined;
}

function caseCompletions(model, env, line, before, word) {
    const head = /^\s*case\s*\(\s*$/.test(before);
    const statement = /^\s*$/.test(before) && /^ca(?:s(?:e)?)?$/.test(word);
    const code = /^\s*case\s*\(\s*error\s*\.\s*code\s*==\s*$/.test(before);
    if (!head && !statement && !code) return [];
    const context = tryCaseContext(model,line);
    if (!context || context.fallback) return [];
    if (code) return ['lib','io','task','net'].flatMap(ns =>
        (env.resolve(`${ns}.ErrorCode`)?.members || []).filter(m => m.name !== 'no_error').map(m => ({
            ...completion(m), insertText:m.path, sortText:`0${ns === 'lib' ? 0 : 1}${m.name}`
        })));
    const paths = context.hasCase ? ['error'] : ['success','error'];
    return paths.filter(name => !head || name.startsWith(word)).map((name,index) => ({
        label:head ? name : `case(${name})`, kind:'keyword',
        insertText:head ? name : `case(${name});`, sortText:`0${index}`,
        detail:name === 'success' ? '正常終了時の処理' : '回復可能なエラーを処理'
    }));
}

function complete(project, line, character) {
    const context = codeContext(project.model, line, character);
    if (!context) return [];
    const env = environment(project, line, character), text = context.text;
    if (context.format) {
        const word=/\S*$/.exec(text)[0];
        const end=character+(/^[^\s{}"']*/.exec(project.model.lines[line].slice(character))[0].length);
        const formats=[['0b','2進数'],['0o','8進数'],['0d','10進数'],['0x','16進数']];
        const string=project.model.tokens[line].find(t=>t.kind==='string' && t.start<character && t.end>=character);
        const call=string && callAt(project.model,line,string.start);
        if(!call || env.resolve(call.path)?.path!=='io.input')
            formats.push(['02','2桁に0埋め'],['.2','小数点以下2桁'],['<8','幅8で左寄せ'],
                ['>8','幅8で右寄せ'],['^8','幅8で中央寄せ']);
        return formats.filter(([code])=>code.startsWith(word)).map(([code,detail])=>({
            label:code,kind:'property',detail,insertText:code,snippet:false,range:{start:character-word.length,end}}));
    }
    const word = /[A-Za-z_0-9]*$/.exec(text)[0];
    const before = text.slice(0, text.length - word.length);
    const suffix = project.model.lines[line].slice(character);
    const tail = (word || /^[A-Za-z_]/.test(suffix)) ? /^[A-Za-z_0-9]*/.exec(suffix)[0] : '';
    const range = { start: character - word.length, end: character + tail.length };
    const after = suffix.slice(tail.length);
    const info = /([\w.]+)\(\s*(?:\w+\s*\)\.)?$/.exec(before);
    const infoName = info && env.resolve(info[1])?.path;
    if (infoName === 'math.finfo' || infoName === 'math.iinfo') {
        const real = infoName === 'math.finfo', fields = before.endsWith('.');
        const names = fields ? (real ? ['epsilon','tiny','min','max'] : ['min','max']) :
            real ? ['half','float','double','quadruple'] :
            ['int','uint'].flatMap(t=>['','_8','_16','_32','_64','_128'].map(s=>t+s));
        return names.filter(label=>label.startsWith(word)).map(label=>({
            label,kind:fields?'property':'type',insertText:label,snippet:false,range
        }));
    }
    if (/^\s*extern\b.*\bstr\s*\(\s*$/.test(before)) {
        return ['utf8', 'utf16'].filter(label => label.startsWith(word)).map(label => ({
            label, kind:'keyword', insertText:label, range, snippet:false
        }));
    }
    if (/^\s*extern\b.*[(,]\s*$/.test(before) && word && 'str'.startsWith(word)) {
        return ['str', 'str(utf8)', 'str(utf16)'].map(label => ({
            label, kind:'type', insertText:label + ' ', range, snippet:false
        })).concat([...TYPES].filter(t => t !== 'str' && t.startsWith(word)).map(label => ({
            label, kind:'type', insertText:label + ' ', range, snippet:false
        })));
    }
    if (!context.start) {
        const name = declaredName(project.model, env, line, character, before, word, range);
        if (name) return name;
    }
    const init = context.start === 0 && initializationContext(project, env, line, character, receiverSymbol);
    if (init?.stage === 'key') {
        const equal = /^\s*=/.test(after);
        return init.candidates.filter(p => (!init.used.has(p.name) || p.name === init.key?.value) && p.name.startsWith(word)).map(p => ({
            ...completion(p), kind: 'property', range, insertText: p.name + (equal ? '' : '='), snippet: false,
            documentation: init.model.initializer ? `${init.model.name}.init の${p.defaultText === undefined ? '必須' : '省略可能な'}引数` : 'モデルのフィールド初期値'
        }));
    }
    let items;
    const clause = /^\s*(import|using)\s+([^\n]*)$/.exec(text);
    if (clause) {
        if (/\bas\s+\w*$/.test(clause[2])) return [];
        const part = clause[2].split(',').at(-1).trim();
        const selection = clause[1] === 'import' && /^([\w.]+)\s+of(?:\s|$)/.exec(part);
        if (selection) {
            const path = selection[1], source = project.modules.get(path);
            const candidates = source ? source.symbols.filter(s => s.scopeId === 0 && s.kind === 'function' && s.visibility !== 'private')
                : [...(DLL_SIGNATURES[path.toLowerCase()] || []), ...(project.model.externs || []).filter(s =>
                    path.endsWith('.dll') && s.path.slice(0, s.path.lastIndexOf('.')) === path.slice(0, -4))];
            return candidates.filter(s => s.name.startsWith(word)).map(s => ({ ...completion(s), insertText: s.name, snippet: false, range }));
        }
        const base = part.includes('.') ? part.slice(0, part.lastIndexOf('.')) : '';
        const importing = clause[1] === 'import';
        const previous = new Set(clause[2].split(',').slice(0,-1).map(s=>s.trim()));
        const paths = new Set(['io','io.file','io.base64','io.json','io.sqlite','io.binary','io.gzip','net','net.url','net.tcp','net.udp','net.ws','net.http','plot','math','lib','lib.random','time','task','gui']);
        if (importing) {
            for (const path of [...(project.moduleNames || []), ...Object.keys(DLL_SIGNATURES)]) paths.add(path);
        } else {
            for (const [name,s] of env.names) if (s.kind==='namespace') paths.add(name);
        }
        for (const i of project.model.imports) {
            if (importing && i.line===line && i.start===range.start-base.length-(base ? 1 : 0)) continue;
            paths.add(importing && i.dll ? i.dll : i.path);
        }
        const moduleItems = new Map();
        for (const path of paths) if (!base || path.startsWith(base + '.')) {
            const label = (base ? path.slice(base.length + 1) : path).split('.')[0];
            if (label) moduleItems.set(label, completion({ name: label, path: base ? base + '.' + label : label, kind: 'namespace' }));
        }
        if (clause[1] === 'using' && base) for (const member of env.members(base)) if (!member.typeParameters)
            moduleItems.set(member.name, { ...completion(member), insertText: member.name, snippet: false });
        const prefix = base ? base+'.' : '';
        return [...moduleItems.values()].filter(i=>i.label.startsWith(word) && !previous.has(prefix+i.label))
            .map(i=>{
                const resolved = !importing && env.resolve(prefix+i.label);
                const needsDot = resolved && (resolved.partial || resolved.implicit) && !after.startsWith('.');
                return {...i,range,insertText:i.label+(needsDot?'.':''),
                    sortText:(i.label==='io'?'00':'10')+i.label,preselect:i.label==='io' && word==='i'};
            });
    } else if (before.endsWith('.')) {
        const qualified = /([A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*)\.$/.exec(before);
        items = (qualified ? env.members(qualified[1]) : []).map(s => completion(s));
        if (!items.length) items = receiverMembers(project, env, before).map(s => completion(s));
        if (qualified && env.names.get(qualified[1])?.type === 'gui.Window') {
            const drawing = project.model.scopes.some(s => s.kind === 'canvas' &&
                scopeContains(project.model,s.id,line,character));
            const looping = [...env.names.values()].some(s => s.iterationSource && s.type === 'gui.Event');
            const iteration = /^\s*for\s*\(?\s*\w+\s+in\s+\w+\.$/.test(before);
            items = items.filter(item => {
                if (iteration) return !drawing && !looping && item.label === 'frames';
                if (item.label === 'frames') return false;
                if (item.label === 'run') return !drawing && !looping;
                return !drawing || !['draw','load_image'].includes(item.label);
            });
        }
    } else {
        items = [...env.names].map(([label, s]) => completion(s, label));
        const typePosition = declarationTypeContext(project.model,line,context,before,after);
        const enumeration=enumContext(project,env,line,character,text);
        const cases = !context.start ? caseCompletions(project.model,env,line,before,word) : [];
        if (enumeration && /^\s*case\s+/.test(before) && !cases.some(item=>item.symbol)) {
            const used = usedCases(project.model,line,before);
            return enumeration.members.filter(m=>m.name.startsWith(word) && !used.has(m.name))
                .map(m=>({...completion(m),range,insertText:env.names.has(m.name) && m.path ? m.path : m.name}));
        }
        if(enumeration && !cases.some(item=>item.symbol))
            for (const member of enumeration.members) {
                if (!env.names.has(member.name)) items.push(completion(member));
                else if (enumeration.path?.startsWith('gui.')) items.push(completion(member, member.path));
            }
        for(const symbol of STANDARD) if(symbol.path.includes('.') && env.names.get(symbol.name)?.path!==symbol.path) items.push(completion(symbol,symbol.path));
        if (typePosition) items = items.filter(item => !TYPES.has(item.label));
        const atHead = !context.start && !before.trim() && project.model.lineDepths[line] !== null;
        const allowed = atHead && statementKeyword(project.model,line,character);
        for (const keyword of KEYWORD_COMPLETIONS) {
            if (allowed && !allowed(keyword)) continue;
            const type = TYPES.has(keyword);
            if (env.names.has(keyword) && !(type && typePosition)) continue;
            items.push({label:keyword, kind:type?'type':'keyword', detail:'QYNO 0.37.3',
                insertText:type && typePosition && !/^(?:\s|\[)/.test(after) ? keyword+' ' : keyword,
                ...(type && typePosition ? {sortText:'00'+keyword,preselect:keyword===word} : {})});
        }
        if (context.start || !typePosition && !/^\s*$/.test(before) && !/^\s*(?:case|for)\b/.test(before)) {
            items = items.filter(i=>i.kind!=='keyword' || ['true','false','none','not','bnot','await','ref','view','val','and','or','xor'].includes(i.label));
        }
        if (enumeration?.path?.startsWith('gui.')) {
            items = items.filter(item => item.kind === 'namespace' ||
                item.symbol?.type === enumeration.path || item.symbol?.path === enumeration.path ||
                enumeration.members.includes(item.symbol) ||
                (item.kind !== 'model' && env.modelType(item.symbol)?.kind === 'model'));
        }
        items.unshift(...cases);
        if (/^\s*for\s*\(?\s*(?:[A-Za-z_]\w*\s*,\s*)?(?:ref\s+)?[A-Za-z_]\w*\s+$/.test(before))
            items.unshift({label:'in',kind:'keyword',insertText:'in ',detail:'配列を走査'});
    }
    // A completion immediately before '(' must not insert a second argument list.
    const next = /^\s*\(/.test(after);
    const assignment=/^\s*(?:const\s+)?func\b.*=\s*(?:[A-Za-z_]\w*\.)*$/.test(before);
    const call = callAt(project.model, line, character);
    const callSignature = signature(project, line, character, call);
    const symbol = callSignature?.symbol;
    const imageArgument = symbol?.path === 'image' && symbol.params[call.argument]?.type === 'gui.Image';
    if (imageArgument && !before.endsWith('.')) {
        const selectors = IMAGE_MEMBERS.filter(s => s.kind === 'function');
        items = [...env.names].filter(([,s]) => s.type === 'gui.Image' && !s.captured)
            .flatMap(([label,s]) => [completion(s,label), ...selectors.map(item => completion(item,label+'.'+item.name))]);
    } else if (before.endsWith('.')) {
        const receiver = /([A-Za-z_]\w*)\.$/.exec(before)?.[1];
        if (env.names.get(receiver)?.type === 'gui.Image')
            items = items.filter(item => (item.kind === 'function') === imageArgument);
    }
    if (symbol?.namedOptions && call.argName === 'type' && symbol.params.some(p=>p.name==='type' && p.type==='type')) {
        const types = ['str','char','bool','half','float','double','quadruple',
            ...['int','uint'].flatMap(type=>['','_8','_16','_32','_64','_128'].map(width=>type+width))];
        return types.filter(type=>type.startsWith(word)).map(type=>({label:type,kind:'type',insertText:type,range}));
    }
    if ((symbol?.namedOptions || symbol?.inputForms) && /^\s*\w*$/.test(project.model.lines[line].slice(call.argStart, character))) {
        const positional = call.argument - call.namedArgs.size;
        const equal = /^\s*=/.test(after);
        if (symbol.inputForms) {
            if (call.argument === 0) items.unshift({label:'prompt', kind:'property',
                insertText:equal ? 'prompt' : 'prompt=', detail:'入力を促すメッセージ'});
        } else if (positional >= (symbol.positionalRequired ?? symbol.params.filter(p => !p.optional && !p.named).length)) {
            const options = symbol.params.slice(positional).filter(p => !call.namedArgs.has(p.name)).map(p => ({
                label: p.name, kind: 'property', insertText: p.name + (equal ? '' : '='),
                detail: typeLabel({ ...p, defaultText: p.defaultText ?? p.default })
            }));
            if (call.namedArgs.size || symbol.params[positional]?.named) items = options;
            else items.unshift(...options);
        }
    }
    const expectsFunction=assignment||callSignature?.symbol.params?.[callSignature.activeParameter]?.type?.startsWith('func ');
    if(expectsFunction)items=items.map(item=>item.kind==='function'?{...item,insertText:item.label,snippet:false}:item);
    const seen = new Set();
    const result = [];
    for (const item of items) {
        if (!item.label.startsWith(word) || seen.has(item.label)) continue;
        if (item.symbol?.uri === project.model.uri && item.symbol?.line === line &&
            item.symbol.start === range.start && item.symbol.end === range.end) continue;
        seen.add(item.label);
        result.push({...item, range, insertText: next && item.kind === 'function' ? item.label : item.insertText,
            snippet: next ? false : item.snippet});
    }
    if (!next && word) for (const block of blocks(project.model,env,line,character)) {
        if (seen.has(block.label)) {
            block.filterText = block.label;
            block.label += ' …';
        }
        result.push(block);
    }
    return result;
}

function symbolAt(project, line, character) {
    const context = codeContext(project.model, line, character);
    if (!context || context.format) return undefined;
    const text = project.model.lines[line];
    const init = context.start === 0 && initializationContext(project, environment(project, line, character), line, character, receiverSymbol);
    if (init?.keySymbol && init.key.line === line && character >= init.key.start && character <= init.key.end) return init.keySymbol;
    const declaration = project.model.symbols.find(s => s.line === line && character >= s.start && character <= s.end);
    if (declaration) return declaration;
    let start = character, end = character;
    while (start > context.start && /[A-Za-z0-9_.]/.test(text[start - 1])) start--;
    while (end < text.length && /[A-Za-z0-9_.]/.test(text[end])) end++;
    const full = text.slice(start, end), before = text.slice(start, character);
    // Choose the component under the pointer rather than a later member.
    const after = full.slice(before.length), stop = after.indexOf('.');
    const path = stop < 0 ? full : full.slice(0, before.length + stop);
    const env = environment(project, line, character);
    return env.resolve(path) || env.names.get(path) || receiverSymbol(env, text.slice(context.start,start+path.length), true) || enumContext(project,env,line,character,context.text)?.members.find(m=>m.name===path);
}

/** Find the innermost unmatched call; strings, interpolations and arrays are lexical. */
function callAt(model, line, character) {
    const context = codeContext(model, line, character);
    if (!context || context.format) return undefined;
    // Include the beginning of a continued call, keeping interpolation scopes local.
    let startLine = line;
    if (!context.start) while (startLine > 0 && model.lineDepths[startLine] === null) startLine--;
    const ts = [];
    for (let n = startLine; n < line; n++)
        for (const token of model.tokens[n]) if (token.kind !== 'comment') ts.push(token);
    ts.push(...context.tokens.filter(t => t.start < character && t.kind !== 'comment'));
    const stack = [];
    for (let i = 0; i < ts.length; i++) {
        const value = ts[i].value;
        if (value === '(') {
            let j = i - 1, path = '';
            while (j >= 0 && (ts[j].kind === 'id' || ts[j].value === '.')) path = ts[j--].value + path;
            const prefix = model.lines[ts[i].line].slice(context.start, ts[i].start);
            const simple=/((?:unsigned\s+)?[A-Za-z_]\w*(?:(?:\[[^\]\n]*\])|(?:\.[A-Za-z_]\w*))*)$/.exec(prefix)?.[1] || path;
            path=prefix.slice(0,prefix.length-simple.length).trimEnd().endsWith('.')?prefix.trim():simple;
            stack.push({ kind: '(', path, argument: 0, argStart: ts[i].end, argLine: ts[i].line, namedArgs: new Set() });
        } else if (value === '[' || value === '{') stack.push({ kind: value });
        else if (value === ')' || value === ']' || value === '}') stack.pop();
        else if (value === ',' && stack.at(-1)?.kind === '(') {
            const call = stack.at(-1);
            if (call.argName) call.namedArgs.add(call.argName);
            call.argument++;
            call.argName = undefined;
            call.argStart = ts[i].end;
            call.argLine = ts[i].line;
        } else if (value === '=' && stack.at(-1)?.kind === '(' && ts[i-1]?.kind === 'id') {
            const call = stack.at(-1);
            const prefix = model.lines[ts[i-1].line].slice(call.argLine === ts[i-1].line ? call.argStart : 0, ts[i-1].start);
            if (/^\s*$/.test(prefix)) call.argName = ts[i-1].value;
        }
    }
    const result = [...stack].reverse().find(s => s.kind === '(' && s.path);
    if (result && result.argLine !== line) result.argStart = 0;
    return result;
}
function signature(project, line, character, call = callAt(project.model, line, character)) {
    const env = environment(project, line, character);
    const init = initializationContext(project, env, line, character, receiverSymbol);
    if (init?.model?.initializer) {
        const symbol = init.model.initializer;
        return { symbol, label: functionLabel(symbol, `${init.model.name}.init`), activeParameter: Math.max(0, symbol.params.findIndex(p => p.name === init.key?.value)) };
    }
    if (!call) return undefined;
    let symbol = env.resolve(call.path) || env.names.get(call.path) || receiverSymbol(env, call.path);
    if (!symbol && call.path.includes('.')) {
        const last = call.path.split('.').at(-1);
        if (properties[last]?.kind === 'function' || ['column','sort_by','join'].includes(last))
            symbol = receiverMembers(project, env, call.path.slice(0, -last.length)).find(s => s.name === last);
    }
    if(symbol?.kind!=='function'&&callableOf(symbol))symbol={...callableOf(symbol),expression:symbol.expression,name:symbol.name};
    if(symbol?.kind==='enum')return {symbol,label:call.path+(symbol.path==='lib.ErrorCode'?'(value: io.ErrorCode / task.ErrorCode / net.ErrorCode / lib.ErrorCode)':'(value: integer / str / '+symbol.name+')'),activeParameter:0};
    if(symbol?.path==='io.print')return {symbol,label:functionLabel(symbol,call.path),activeParameter:call.argName==='sep'?1:call.argName==='end'?2:0};
    if (symbol?.path === 'math.remap' || symbol?.path === 'math.matmul') {
        const forms = symbol.name === 'remap'
            ? ['(a <= x <= b, c, d)', '(x, a, b, c, d)']
            : ['(T[][] A, T[] b)', '(T[][] A, T[][] B)'];
        const signatures = forms.map(form => ({symbol,label:call.path+form}));
        const activeSignature = Number(symbol.name === 'remap' && call.argument >= 3);
        return {...signatures[activeSignature],signatures,activeSignature,activeParameter:call.argument};
    }
    if (symbol?.path === 'math.clamp') {
        const args = {...symbol,params:['x','low','high'].map(name=>({name,type:'T',rank:0}))};
        const signatures = [{symbol,label:'T '+call.path+'(low <= x <= high)'},
            {symbol:args,label:functionLabel(args,call.path)}];
        const activeSignature = Number(call.argument > 0);
        return {...signatures[activeSignature],signatures,activeSignature,activeParameter:Math.min(call.argument,2)};
    }
    if (symbol?.mapFallback) {
        const signatures = [symbol, symbol.mapFallback].map(form => ({symbol:form,label:functionLabel(form,call.path)}));
        const activeSignature = Number(call.argument > 0);
        return {...signatures[activeSignature],signatures,activeSignature,activeParameter:activeSignature};
    }
    if (symbol?.inputForms) {
        const signatures = symbol.inputForms.map(form => ({
            symbol:{...symbol, ...form},
            label:form.params.some(p => p.label) ?
                `${form.type} ${call.path}(${form.params.map(p => p.label).join(', ')})` :
                functionLabel({...symbol, ...form}, call.path)
        }));
        const activeSignature = call.argName === 'prompt' ? 1 : 0;
        return {...signatures[activeSignature], signatures, activeSignature, activeParameter:0};
    }
    const named = symbol?.namedOptions || symbol?.builtin &&
        /^(?:(?:(?:unsigned )?int|uint)(?:_(?:8|16|32|64|128))?|str|complex(?:_(?:64|128))?)$/.test(symbol.path);
    const index = named && call.argName ? symbol.params.findIndex(p => p.name === call.argName) : call.argument;
    return symbol?.kind === 'function' ? { symbol, label: functionLabel(symbol, symbol.expression || call.path), activeParameter: Math.min(Math.max(0,index), Math.max(0, symbol.params.length - 1)) } : undefined;
}
function templateItems(project,line,character) {
    return blocks(project.model,environment(project,line,character),line,character,true);
}
module.exports = { environment, complete, templateItems, symbolAt, callAt, signature, completion, snippetCall };
