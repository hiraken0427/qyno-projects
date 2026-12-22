"""Check the extension against the expanded C registry and export a tool index."""
import json
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
REMOVED = {'io.file.try_open', 'time.try_parse', 'lib.length'}
# Compiler slots implemented as receiver methods, never namespace functions.
RECEIVERS = {'plot.' + m: 'plot.Figure.' + m for m in
             'append interactive pick replace reset_view select update'.split()}
RECEIVERS['plot.canvas'] = 'gui.Canvas.plot'


def bindings():
    src = subprocess.check_output([os.getenv('CC', 'gcc'), '-E', '-P', '-Iinclude',
                                   'src/modules/builtin.c'], text=True, cwd=ROOT)
    ids = re.findall(r'\bBI_\w+', src[src.index('BI_SQRT'):src.index('BI_COUNT')])
    table = src.split('static const BuiltinInfo builtins[BI_COUNT] = {')[1].split('};')[0]
    pairs = re.findall(r'\{([^{}]+)\}', table)
    if len(ids) != len(pairs) or len(set(ids)) != len(ids):
        raise ValueError('Builtin table and implementation IDs differ')
    result = {}
    for key, pair in zip(ids, pairs):
        path = '.'.join(re.findall(r'"([^"]+)"', pair))
        if path in REMOVED or '._' in path:
            continue
        path = RECEIVERS.get(path, path)
        if path in result:
            raise ValueError(f'Duplicate builtin {path}')
        result[path] = key
    return result


def symbols():
    script = """
    const c = require('./vscode/src/catalog');
    const result=[];
    function add(path,s) {
        const {kind,type,rank,params,documentation,awaitMode}=s;
        result.push({path,kind,type,rank,params,documentation,awaitMode});
        for(const m of s.members||[]) add(path+'.'+m.name,m);
    }
    for(const s of c.STANDARD) add(s.path,s);
    for(const [owner,items] of Object.entries({...c.CONTROL_MEMBERS,
        'gui.Canvas':c.CANVAS_MEMBERS,'gui.Window':c.WINDOW_MEMBERS,
        'gui.Image':c.IMAGE_MEMBERS,'str':c.TEXT_METHODS}))
        for(const item of items) add(owner+'.'+item.name,item);
    process.stdout.write(JSON.stringify(result));
    """
    return json.loads(subprocess.check_output(['node', '-e', script], cwd=ROOT))


def validate(rows, native):
    catalog = {}
    for row in rows:
        path = row['path']
        if path in {'net.udp.Socket.send_to', 'net.udp.Socket.send_to_async'}:
            path += '(' + ','.join(p['name'] for p in row['params']) + ')'
        if path in catalog or path in REMOVED or '._' in path:
            raise ValueError(f'Duplicate or private symbol {path}')
        catalog[path] = row
    missing = native.keys() - catalog.keys()
    if missing:
        raise ValueError(f'Unregistered symbols {sorted(missing)}')
    moved = (ROOT / 'src/modules/moved.def').read_text()
    for old, new in re.findall(r'MOVED\("([^"]+)", "([^"]+)"', moved):
        if not any(p == new or p.startswith(new + '.') for p in catalog):
            raise ValueError(f'Missing replacement {new}')
        if any(p == old or p.startswith(old + '.') for p in catalog):
            raise ValueError(f'Removed symbol {old}')
    math = (ROOT / 'src/features/numeric/math_api.def').read_text()
    for ns, name, arity in re.findall(r'MATH_API\(\w+,\s*"([\w.]+)",\s*"(\w+)",\s*(\d+)\)', math):
        path = ns + '.' + name
        if len(catalog[path].get('params', [])) < int(arity):
            raise ValueError(f'Missing parameter for {path}')
    time = (ROOT / 'src/features/time/time_api.def').read_text()
    returns = {'QUAD':'quadruple', 'INT':'int', 'BOOL':'bool', 'TEXT':'str', 'VOID':'void',
               'DATE':'time.DateTime', 'DURATION':'time.Duration', 'WEEKDAY':'time.Weekday'}
    for name, lo, hi, ret in re.findall(
            r'TIME_API\(\w+,\s*"(\w+)",\s*(\d+),\s*(\d+),\s*"\w*",\s*(\w+)\)', time):
        if name.startswith('_') or name=='try_parse':
            continue
        symbol = catalog['time.'+name]
        if symbol.get('type') != returns[ret] or not int(lo) <= len(symbol['params']) <= int(hi):
            raise ValueError(f'Incorrect time.{name} signature')
    return catalog


# Track the public spelling starting at the pre-migration baseline.
def public_since(path, moved):
    if path in ('Error', 'ErrorCode') or path.startswith(('Error.', 'ErrorCode.')):
        return '0.39.4'
    if path == 'io.File':
        return '0.39.1'
    if path == 'math.digits':
        return '0.39.6'
    if any(path == name or path.startswith(name + '.') for name in moved):
        return '0.39.3'
    return '0.38.11'


def unit(path):
    if path in ('io.file.tell', 'io.file.size', 'io.file.write_bytes'):
        return 'bytes'
    if path == 'lib.size':
        return 'bits'
    if path == 'math.digits':
        return 'decimal digits'
    if path.startswith('time.in_'):
        return path[8:]
    if path in ('time.now', 'time.monotonic', 'time.cpu', 'time.elapsed', 'time.parse',
                'time.to_timestamp', 'time.to_seconds', 'io.file.modified_at'):
        return 'seconds'
    return None


def error_domains(path, kind):
    if kind != 'function':
        return []
    if path == 'time.parse':
        return ['invalid_input']
    if path == 'math.digits':
        return ['non_finite_value']
    if path.startswith(('io.file.', 'io.dir.', 'io.path.', 'csv.', 'tsv.', 'dsv.',
                        'json.', 'gzip.', 'binary.')):
        return ['io']
    if path.startswith(('sqlite.', 'net.', 'task.')):
        return [path.split('.')[0]]
    if path.startswith(('math.', 'linalg.', 'fft.', 'stats.', 'plot.', 'gui.')):
        return ['runtime']
    return None


def export():
    native = bindings()
    catalog = validate(symbols(), native)
    moves = (ROOT / 'src/modules/moved.def').read_text()
    moved = re.findall(r'MOVED\("[^"]+", "([^"]+)"', moves)
    result = []
    for path, row in sorted(catalog.items()):
        root = path.split('.')[0]
        mode = row.get('awaitMode', 'sync')
        effects = ['suspend'] if mode != 'sync' else []
        if path in ('io.file.open', 'sqlite.open', 'sqlite.memory', 'gui.open'):
            effects.append('acquire')
        if path.endswith('.close'):
            effects.append('release')
        if path.startswith(('math.', 'stats.', 'linalg.', 'fft.')):
            effects.append('pure')
        if path.startswith(('io.file.', 'net.', 'sqlite.')) and row['kind']=='function':
            if mode == 'sync':
                effects.append('blocking')
            if path.split('.')[-1].startswith(('read', 'write')):
                effects.append('read' if '.read' in path else 'write')
        if path.startswith(('csv.', 'dsv.', 'tsv.', 'json.', 'gzip.', 'binary.')):
            if path.endswith(('.read', '.write')):
                effects.extend([path.split('.')[-1], 'blocking'])
        if path in ('time.sleep', 'time.sleep_until'):
            effects.append('blocking')
        key = native.get(path, path)
        result.append(dict(id=key, kind=row['kind'], module=root, name=row['path'],
                           signature={k: row[k] for k in ('type','rank','params') if k in row},
                           since=public_since(path, moved), visibility='public', implementation=key,
                           origin='builtin' if path in native else 'supplement',
                           targets=['windows'] if root=='gui' else ['linux','windows'],
                           effects=effects, await_mode=mode, unit=unit(path),
                           errors=error_domains(path, row['kind']), doc_key=path))
    output = ROOT / 'build/public-api.json'
    output.parent.mkdir(exist_ok=True)
    output.write_bytes((json.dumps(result, ensure_ascii=False, indent=2)+'\n').encode('utf-8'))
    print(f'{len(native)} native bindings, {len(result)} public entries')


if __name__ == '__main__':
    export()
