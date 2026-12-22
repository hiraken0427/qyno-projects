'use strict';
// Reference: QYNO 0.39.1. No runtime dependency on a compiler installation.
const NAMED_OPTION_CALLS = new Set([
    'gui.open', 'io.file.read_text', 'io.file.read_text_async', 'io.file.read_bytes_async',
    'io.file.read_lines', 'io.file.read_lines_async', 'io.file.write_lines', 'io.file.write_lines_async',
    'io.file.open', 'io.file.try_open', 'io.file.seek', 'io.dir.list', 'io.path.info',
    'math.isclose',
    'lib.allclose',
    'lib.var',
    'lib.std',
    'math.irfft',
    'math.fftfreq',
    'math.rfftfreq',
    'net.addresses',
    'net.ws.connect', 'net.http.listen', 'net.resolve', 'net.udp.bind', 'net.tcp.connect', 'net.tcp.listen',
    'io.encode',
    'io.decode',
    'io.sqlite.open','io.sqlite.Row.get','io.binary.encode','io.binary.decode','io.binary.read','io.binary.write',
    'io.gzip.compress','io.gzip.decompress','io.gzip.write','io.gzip.read','time.at_offset',
    'io.json.parse',
    'io.json.format',
    'io.json.read',
    'io.json.write',
    'net.http.get',
    'net.http.head',
    'net.http.post',
    'net.http.put',
    'net.http.patch',
    'net.http.delete',
    'net.http.download',
    'net.http.upload',
    'math.round', 'math.ceil', 'math.floor',
    'time.to_datetime', 'time.iso_format', 'time.format', 'time.format_duration',
    'lib.random.char', 'lib.random.str', 'lib.random.normal', 'lib.random.choice',
    ...['io.csv', 'io.tsv', 'io.dsv'].flatMap(ns => ['read', 'parse', 'format', 'write'].map(name => ns + '.' + name))
]);
const netFields = fields => Object.entries(fields).map(([name,type])=>({name,type,kind:'field',visibility:'public',readonly:true,builtin:true}));
const netOption = (name,type) => ({name,type,named:true,optional:true});
const netTimeout = netOption('timeout','double');
function netModel(path, fields, methods = []) {
    const asyncMethods = new Set(['accept','receive','send_to','read','read_exact','read_line','write','write_line','send','respond']);
    methods = methods.flatMap(m => asyncMethods.has(m[0]) ?
        [m,[m[0]+'_async','async '+m[1],m[2],'await で直接待機する。']] : [m]);
    return {name:path.split('.').at(-1),path,type:path,kind:'model',builtin:true,
        members:[...netFields(fields),...methods.map(([name,result,params=[],doc='']) =>
            ({...callable(path+'.'+name,result,params,doc),namedOptions:true}))]};
}
const callable = (path, type, params, documentation) => ({
    kind: 'function', name: path.split('.').at(-1), path, type: type.replace(/(\[\])+$/, ''), rank: (type.match(/\[\]/g) || []).length,
    params: params.map(p => typeof p === 'string' ? { name: p, type: 'value', rank: 0 } : { rank: 0, ...p }),
    namedOptions: NAMED_OPTION_CALLS.has(path) || path.startsWith('gui.') || path.startsWith('plot.') || (path.startsWith('net.') && path.endsWith('_async')),
    documentation, builtin: true
});
const INTEGER_TYPES = ['uint', 'uint_8', 'uint_16', 'uint_32', 'uint_64', 'uint_128', 'int_8', 'int_16', 'int_32', 'int_64', 'int_128'];
const IO_CODES = ['no_error','not_found','permission_denied','already_exists','invalid_path','not_regular_file','too_many_open_files','no_space','read_only','broken_pipe','resource_busy','io_error','unsupported_operation','out_of_range','system_error','not_directory','directory_not_empty','invalid_data'];
const IO_ERROR_CODE = {name:'ErrorCode',path:'io.ErrorCode',type:'io.ErrorCode',kind:'enum',builtin:true,members:IO_CODES.map((name,enumValue)=>({name,path:'io.ErrorCode.'+name,type:'io.ErrorCode',kind:'enumMember',readonly:true,builtin:true,enumValue,documentation:'回復可能なファイルI/Oエラー分類'}))};
const IO_ERROR = {name:'Error',path:'io.Error',type:'io.Error',kind:'model',builtin:true,members:[['code','io.ErrorCode'],['message','str'],['operation','str'],['path','str'],['os_code','int_64'],['source','str'],['line','int'],['column','int'],['data_line','int_64'],['data_column','int_64'],['record','int'],['field','int']].map(([name,type])=>({name,type,kind:'field',rank:0,visibility:'public',builtin:true,documentation:'発生時点のI/Oエラー情報'}))};
const enumType=(path,names)=>({name:path.split('.').at(-1),path,type:path,kind:'enum',builtin:true,members:names.map((name,enumValue)=>({name,path:path+'.'+name,type:path,kind:'enumMember',readonly:true,builtin:true,enumValue}))});
const TASK_STATE=enumType('task.State',['pending','running','waiting','cancelling','completed','failed','cancelled']);
const TASK_ERROR_CODE=enumType('task.ErrorCode',['no_error','cancelled','timed_out','group_failed','invalid_state']);
const COMMON_ERROR_CODE=enumType('lib.ErrorCode',['no_error','index_out_of_range','runtime_failure',
    'division_by_zero','conversion_failed','invalid_input','end_of_input',
    'empty_collection','non_finite_value','arithmetic_overflow','key_not_found','empty_option','invalid_result_access','dll_load_failed','dll_symbol_not_found','dll_invalid_string','dll_encoding_failed',
    'invalid_window_size','window_already_open','window_creation_failed','window_operation_failed','math_domain','shape_mismatch','singular_matrix','rank_deficient','invalid_plot_argument','plot_limit','plot_render_failed']);
for (const member of COMMON_ERROR_CODE.members.slice(1)) member.enumValue += 131072;
const COMMON_ERROR={name:'Error',path:'lib.Error',type:'lib.Error',kind:'model',builtin:true,
    members:[['code','lib.ErrorCode',0],['message','str',0],['source','str',0],['line','int',0],['column','int',0],['domain','str',0],['errors','lib.Error',1]].map(([name,type,rank])=>({name,type,rank,kind:'field',visibility:'public',readonly:true,builtin:true}))};
const TASK_ERROR={name:'Error',path:'task.Error',type:'task.Error',kind:'model',builtin:true,
    members:[['code','task.ErrorCode',0],['message','str',0],['source','str',0],['line','int',0],['column','int',0],['errors','lib.Error',1]].map(([name,type,rank])=>({name,type,rank,kind:'field',visibility:'public',builtin:true}))};
const PATH_KIND=enumType('io.path.PathKind',['other','regular_file','directory','link']);
const PATH_INFO={name:'PathInfo',path:'io.path.PathInfo',type:'io.path.PathInfo',kind:'model',builtin:true,
    members:[['kind','io.path.PathKind'],['has_size','bool'],['size_bytes','int_64'],['modified_at','quadruple']].map(([name,type])=>({name,type,kind:'field',rank:0,visibility:'public',builtin:true}))};
const SEEK_ORIGIN=enumType('io.file.SeekOrigin',['begin','current','end']);
const WEEKDAY=enumType('time.Weekday',['monday','tuesday','wednesday','thursday','friday','saturday','sunday']);
const DATE_TIME={name:'DateTime',path:'time.DateTime',type:'time.DateTime',kind:'model',builtin:true,members:[['year','int','1970'],['month','int','1'],['day','int','1'],['hour','int','0'],['minute','int','0'],['second','quadruple','0.0'],['offset_minutes','int','0']].map(([name,type,defaultText])=>({name,type,defaultText,kind:'field',rank:0,visibility:'public',builtin:true}))};
const STOPWATCH={name:'Stopwatch',path:'time.Stopwatch',type:'time.Stopwatch',kind:'model',builtin:true,members:['start','stop','elapsed','lap','reset','restart','is_running'].map(name=>({...callable(name,name==='is_running'?'bool':['stop','elapsed','lap'].includes(name)?'quadruple':'void',[],'停止期間を除く累積時間を秒数で扱います。'),readonly:['elapsed','is_running'].includes(name),visibility:'public'}))};
const RANDOM_FUNCTIONS = [
    ...['int_8','int_16','int','int_32','int_64','int_128','uint_8','uint_16','uint','uint_32','uint_64','uint_128'].map(name=>callable('lib.random.'+name,name,[{name:'min <= _ < max',type:'range',range:true,optional:true,placeholder:'0 <= _ < 10'}],'不等式の整数解から一様に生成。省略時は型の全域。中央の名前は宣言不要の仮の名前です。')),
    ...['half','float','double','quadruple'].map(name=>callable('lib.random.'+name,name,[{name:'min < _ < max',type:'range',range:true,placeholder:'0 < _ < 1'}],'有限の小数範囲を不等式で指定。開いた端点を返しません。範囲省略不可。')),
    callable('lib.random.normal','double',[{name:'mean',type:'double',optional:true},{name:'std',type:'double',optional:true},{name:'size',type:'int',optional:true,named:true}],'正規分布から標本を生成する。sizeを指定すると配列を返す。'),
    callable('lib.random.choice','T',['values',{name:'size',type:'int',optional:true,named:true},{name:'replace',type:'bool',optional:true,named:true}],'配列から抽出する。replace=falseで同じ添字を除く。'),
    callable('lib.random.shuffle','void',[{name:'values',type:'T',rank:1,ref:true}],'配列の順序を無作為に入れ替える。'),
    callable('lib.random.bool','bool',[],'trueとfalseを各1/2で生成します。'),
    callable('lib.random.char','char',[{name:'candidates',type:'str',optional:true,placeholder:'"ABCDEF"'}],'候補の書記素クラスタから抽選。省略時は印字可能ASCII。'),
    callable('lib.random.str','str',[{name:'count',type:'int_64',placeholder:'8'},{name:'candidates',type:'str',optional:true,placeholder:'"ABCDEF0123456789"'}],'指定長のASCII文字列。候補は印字可能ASCII。暗号用ではありません。'),
    callable('lib.random.seed','void',[{name:'value',type:'uint_64',placeholder:'42'}],'固定シードへ再初期化し、両OSで同じ列を再現します。')
];
const RANDOM_GENERATOR={name:'Random',path:'lib.random.Random',type:'lib.random.Random',kind:'model',builtin:true,
    initializer:{...callable('init','void',[{name:'seed',type:'uint_64',defaultText:'0',optional:true}],'固定シード。省略時0。'),initializer:true,visibility:'public'},
    members:RANDOM_FUNCTIONS.map(fn=>({...fn,path:'lib.random.Random.'+fn.name,visibility:'public',readonly:false}))};
const TABLE_COLUMN = {
    ...callable('io.Table.column', 'str', [
        {name:'column', type:'str / int_64', placeholder:'"name"'},
        {name:'type', type:'type', optional:true, defaultText:'str'},
        {name:'missing', type:'str', optional:true, defaultText:'"error"'}
    ], '列を値の配列として返す。missing="skip" は空欄を除く。'),
    rank:1, readonly:true, visibility:'public', namedOptions:true, tableColumn:true
};
const TABLE_GROUP_BY = {
    ...callable('io.Table.group_by', 'io.TableGroup', [
        {name:'column', type:'str / int_64', placeholder:'"name"'}
    ], '指定した列の値ごとに行をまとめ、キーが最初に現れた順に返す。'),
    rank:1, readonly:true, visibility:'public'
};
const TABLE_GROUP = { name: 'TableGroup', path: 'io.TableGroup', type: 'io.TableGroup', kind: 'model', builtin: true,
    members: [['key', 'str'], ['table', 'io.Table']].map(([name, type]) => ({
        name, type, rank: 0, kind: 'field', visibility: 'public', builtin: true
    }))
};
const TABLE = { name: 'Table', path: 'io.Table', type: 'io.Table', kind: 'model', builtin: true,
    members: [...[['header', 1], ['rows', 2]].map(([name, rank]) => ({
        name, type: 'str', rank, kind: 'field', visibility: 'public', builtin: true
    })), TABLE_COLUMN, TABLE_GROUP_BY, {
        ...callable('io.Table.select','io.Table',[
            {name:'columns',type:'str[] / int[]',placeholder:'["name"]'}
        ], '指定した順に列を選び、新しい表を返す。'),
        readonly:true, visibility:'public'
    }, {
        ...callable('io.Table.sort_by','io.Table',[
            {name:'column',type:'str / int_64',placeholder:'"name"'},
            {name:'type',type:'type',optional:true,defaultText:'str'},
            {name:'descending',type:'bool',optional:true,defaultText:'false'}
        ], '列の値で行を並べ替える。同じ値の行は元の順序を保つ。'),
        readonly:true, visibility:'public', namedOptions:true
    }, {
        ...callable('io.Table.filter_rows','io.Table',[
            {name:'predicate',type:'func bool(str[])'}
        ], '条件がtrueになる行を元の順序で返す。'),
        readonly:true, visibility:'public'
    }, {
        ...callable('io.Table.join','io.Table',[
            {name:'other',type:'io.Table'},
            {name:'on',type:'str',named:true,placeholder:'"id"'}
        ], '両方の表でキーが一致する行を結合する。列名は on= で指定する。'),
        readonly:true, visibility:'public', namedOptions:true
    }]
};
const TABLE_FUNCTIONS = ['io.csv', 'io.tsv', 'io.dsv'].flatMap(ns => {
    const path = { name: 'path', type: 'str' };
    const table = { name: 'table', type: 'io.Table' };
    const delimiter = ns === 'io.dsv' ? [{ name: 'delimiter', type: 'str', placeholder: '";"' }] : [];
    const readOptions = [
        { name: 'header', type: 'bool', optional: true, defaultText: 'true' },
        { name: 'max_bytes', type: 'int_64', optional: true, defaultText: '67108864' }
    ];
    const writeOptions = [
        { name: 'newline', type: 'str', optional: true, defaultText: '"\\n"' },
        { name: 'bom', type: 'bool', optional: true, defaultText: 'false' }
    ];
    return [
        callable(ns + '.read', 'io.Table', [path, ...delimiter, ...readOptions], 'UTF-8のファイルから表を読み取る。'),
        callable(ns + '.parse', 'io.Table', [{ name: 'text', type: 'str' }, ...delimiter, ...readOptions], '文字列を表として読み取る。'),
        callable(ns + '.format', 'str', [table, ...delimiter, ...writeOptions], '表を文字列に変換する。'),
        callable(ns + '.write', 'int_64', [path, table, ...delimiter, ...writeOptions], '表を書き込み、バイト数を返す。')
    ];
});
const guiFields = fields => fields.map(([name,type]) => ({
    name, type, kind: 'field', rank: 0, visibility: 'public', builtin: true, readonly: true
}));
const integerParams = (...names) => names.map(name => ({name, type:'int'}));
const drawOption = (name, defaultText, type='int') => ({name, type, optional:true, defaultText});
const color = drawOption('color','0x000000');
const fill = drawOption('fill','false','bool');
const drawingMethod = (name, params, documentation, result='void') => ({
    ...callable(name, result, params, documentation), namedOptions:true
});
const imageOption = (name, value, type) => ({...drawOption(name, value, type), named:true});
const IMAGE_MEMBERS = [
    ...guiFields([['width','int'],['height','int']]),
    {...drawingMethod('frame',[...integerParams('index','columns'), drawOption('rows','1')],
        '画像を等分し、左上から横方向に0始まりの番号でコマを選ぶ。canvas.image の第3引数に直接記述する。','gui.Image'),
        positionalRequired:1},
    callable('region','gui.Image',integerParams('x','y','width','height'),
        '元画像の一部を指定する。canvas.image の第3引数に直接記述する。')
];
const PLOT_METHODS = [
    ['line','void',['x','y',netOption('label','str'),netOption('color','int'),netOption('width','double'),netOption('style','str'),netOption('marker','str'),netOption('alpha','double'),netOption('samples','int'),netOption('x','value'),netOption('y','value'),netOption('missing','str'),netOption('x_type','str')],'折れ線を描く。'],
    ['clear','void',[],'パネルの系列を消去する。'],
    ['reset','void',[],'図全体を初期化する。'],
    ['show','void',[netOption('width','int'),netOption('height','int')],'Windowsで図を表示する。'],
    ['title','void',['text'],'表題を設定する。'],
    ['xlabel','void',['text'],'横軸の名前を設定する。'],
    ['ylabel','void',['text'],'縦軸の名前を設定する。'],
    ['grid','void',[netOption('enabled','bool')],'補助線を設定する。'],
    ['legend','void',[netOption('enabled','bool'),netOption('position','str')],'凡例を設定する。'],
    ['xlim','void',['min','max'],'横軸の範囲を決める。'],
    ['ylim','void',['min','max'],'縦軸の範囲を決める。'],
    ['xticks','void',['values',netOption('labels','str[]')],'横軸の目盛りを指定する。'],
    ['yticks','void',['values',netOption('labels','str[]')],'縦軸の目盛りを指定する。'],
    ['scatter','void',['x','y',netOption('size','double'),netOption('marker','str'),netOption('label','str'),netOption('color','int'),netOption('alpha','double'),netOption('samples','int'),netOption('x','value'),netOption('y','value'),netOption('missing','str'),netOption('x_type','str')],'散布図を描く。'],
    ['bar','void',['x','y',netOption('width','double'),netOption('base','double'),netOption('label','str'),netOption('color','int'),netOption('alpha','double'),netOption('x','value'),netOption('y','value'),netOption('missing','str'),netOption('x_type','str')],'棒グラフを描く。'],
    ['area','void',['x','y',netOption('base','double'),netOption('label','str'),netOption('color','int'),netOption('alpha','double')],'面グラフを描く。'],
    ['step','void',['x','y',netOption('where','str'),netOption('label','str'),netOption('color','int'),netOption('alpha','double'),netOption('width','double'),netOption('style','str')],'階段グラフを描く。'],
    ['hist','void',['values',netOption('bins','value'),netOption('density','bool'),netOption('label','str'),netOption('color','int'),netOption('alpha','double'),netOption('column','value'),netOption('missing','str')],'ヒストグラムを描く。'],
    ['box','void',['values',netOption('label','str'),netOption('whisker','double'),netOption('color','int'),netOption('alpha','double')],'箱ひげ図を描く。'],
    ['errorbar','void',['x','y','error',netOption('cap','double'),netOption('label','str'),netOption('color','int'),netOption('width','double')],'誤差棒を描く。'],
    ['pie','void',['values',netOption('labels','str[]'),netOption('colors','int[]'),netOption('percent','bool')],'円グラフを描く。'],
    ['select','void',['row','col'],'描画先を選ぶ。'],
    ['save','void',['path',netOption('width','int'),netOption('height','int'),netOption('overwrite','bool')],'PNGまたはSVGに保存する。'],
    ['xtime','void',[netOption('format','str'),netOption('offset_minutes','int')],'日時軸の書式を設定する。'],
    ['heatmap','void',['z',netOption('x','value'),netOption('y','value'),netOption('palette','str'),netOption('vmin','double'),netOption('vmax','double')],'ヒートマップを描く。'],
    ['contour','void',['z',netOption('x','value'),netOption('y','value'),netOption('levels','value'),netOption('palette','str')],'等高線を描く。'],
    ['colorbar','void',[netOption('enabled','bool'),netOption('label','str')],'色尺度を表示する。'],
    ['polar','void',['theta','r',netOption('label','str'),netOption('color','int'),netOption('alpha','double'),netOption('width','double'),netOption('style','str'),netOption('marker','str')],'極座標で描く。'],
    ['vector','void',['x','y','u','v',netOption('label','str'),netOption('color','int'),netOption('alpha','double'),netOption('width','double'),netOption('scale','double'),netOption('normalize','bool')],'ベクトル場を描く。'],
    ['xscale','void',['mode',netOption('base','double')],'横軸の尺度を設定する。'],
    ['yscale','void',['mode',netOption('base','double')],'縦軸の尺度を設定する。'],
    ['replace','void',['index','x','y'],'系列を置き換える。'],
    ['append','void',['index','x','y',netOption('limit','int')],'系列に点を追加する。'],
    ['interactive','void',[netOption('enabled','bool')],'マウス操作を切り替える。'],
    ['reset_view','void',[],'表示範囲を戻す。'],
    ['update','void',['window','x','y','width','height'],'入力を反映する。'],
    ['pick','lib.Option(plot.Point)',['px','py','width','height',netOption('radius','double')],'近くの点を取得する。'],
];
const FIGURE_ONLY = new Set(['select','replace','append','interactive','reset_view','update','pick']);
const CANVAS_MEMBERS = [
    drawingMethod('plot',[{name:'figure',type:'plot.Figure'},...integerParams('x','y','width','height')],'図全体を指定範囲に描く。'),
    drawingMethod('image',[...integerParams('x','y'), {name:'image',type:'gui.Image'},
        drawOption('width','自然幅'),drawOption('height','自然高'),
        imageOption('flip_x','false','bool'), imageOption('flip_y','false','bool'), imageOption('rotate','0')],
        '画像全体、region の範囲、frame の1コマを描く。反転後に時計回りに90度単位で回転する。拡縮する場合は幅と高さを両方指定する。'),
    ...guiFields([['width','int'],['height','int']]),
    drawingMethod('line',[...integerParams('x1','y1','x2','y2'), color, drawOption('thickness','1')],
        '2点を結ぶ線分を描く。'),
    drawingMethod('rect',[...integerParams('x','y','width','height'), color, fill],
        '左上の座標と幅、高さを指定して矩形を描く。'),
    drawingMethod('circle',[...integerParams('x','y','radius'), color, fill],
        '中心と半径を指定して円を描く。'),
    drawingMethod('text',[...integerParams('x','y'), {name:'text',type:'str'}, color, drawOption('size','16')],
        '左上の座標を指定して文字を描く。文字の高さはピクセル単位である。')
];
// Desktop controls
const CONTROL_TYPES = ["Label", "Button", "TextBox", "NumberBox", "CheckBox", "Radio", "Dropdown", "List", "Slider", "Progress", "Panel", "Menu", "MenuItem", "Tabs", "Page", "StatusBar", "TableView", "PlotView"];
const CONTROL_API = [
    ["Container", "label", "gui.Label", "NEW", "Stext"],
    ["Container", "button", "gui.Button", "NEW", "Stext"],
    ["Control", "id", "int", "GET", ""],
    ["Text", "text", "str", "RW", ""],
    ["Control", "enabled", "bool", "RW", ""],
    ["Control", "visible", "bool", "RW", ""],
    ["Control", "accessible_name", "str", "RW", ""],
    ["Control", "focused", "bool", "GET", ""],
    ["Control", "focus", "bool", "CALL", ""],
    ["Control", "x", "int", "GET", ""],
    ["Control", "y", "int", "GET", ""],
    ["Control", "width", "int", "GET", ""],
    ["Control", "height", "int", "GET", ""],
    ["Click", "on_click", "func void()", "HANDLER", ""],
    ["Container", "textbox", "gui.TextBox", "NEW", "stext splaceholder bmultiline bpassword bread_only imax_length"],
    ["Container", "numberbox", "gui.NumberBox", "NEW", "dvalue dmin dmax dstep idecimals bread_only"],
    ["Edit", "read_only", "bool", "RW", ""],
    ["TextBox", "placeholder", "str", "RW", ""],
    ["TextBox", "max_length", "int", "RW", ""],
    ["Numeric", "value", "double", "RW", ""],
    ["NumberBox", "valid", "bool", "GET", ""],
    ["NumberBox", "commit", "bool", "CALL", ""],
    ["Edit", "select_all", "void", "CALL", ""],
    ["Change", "on_change", "func void()", "HANDLER", ""],
    ["Edit", "on_submit", "func void()", "HANDLER", ""],
    ["Container", "checkbox", "gui.CheckBox", "NEW", "Stext bchecked"],
    ["Container", "radio", "gui.Radio", "NEW", "Stext Sgroup bchecked"],
    ["Container", "dropdown", "gui.Dropdown", "NEW", "Aitems iselected"],
    ["Container", "list", "gui.List", "NEW", "Aitems iselected"],
    ["Container", "slider", "gui.Slider", "NEW", "Dmin Dmax dvalue dstep"],
    ["Container", "progress", "gui.Progress", "NEW", "dvalue dmax bindeterminate"],
    ["Toggle", "checked", "bool", "RW", ""],
    ["Radio", "group", "str", "GET", ""],
    ["Choice", "items", "str[]", "RW", ""],
    ["Choice", "selected", "int", "RW", ""],
    ["Choice", "selected_text", "lib.Option(str)", "GET", ""],
    ["Slider", "min", "double", "GET", ""],
    ["Slider", "step", "double", "GET", ""],
    ["Bar", "max", "double", "GET", ""],
    ["Progress", "indeterminate", "bool", "RW", ""],
    ["Container", "row", "gui.Panel", "NEW", ""],
    ["Container", "column", "gui.Panel", "NEW", ""],
    ["Container", "grid", "gui.Panel", "NEW", "Irows Icols"],
    ["Layout", "padding", "int", "RW", ""],
    ["Layout", "gap", "int", "RW", ""],
    ["Window", "dpi", "int", "GET", ""],
    ["Window", "ui_scale", "double", "GET", ""],
    ["MenuRoot", "menu", "gui.Menu", "CALL", "Stext"],
    ["Menu", "item", "gui.MenuItem", "CALL", "Stext sshortcut benabled bchecked"],
    ["Menu", "separator", "void", "CALL", ""],
    ["MenuItem", "shortcut", "str", "GET", ""],
    ["Container", "tabs", "gui.Tabs", "NEW", ""],
    ["Tabs", "page", "gui.Page", "CALL", "Stext"],
    ["Page", "index", "int", "GET", ""],
    ["Tabs", "selected", "int", "RW", ""],
    ["Tabs", "count", "int", "GET", ""],
    ["Window", "statusbar", "gui.StatusBar", "CALL", "stext"],
    ["Container", "table", "gui.TableView", "NEW", "tdata bsortable"],
    ["TableView", "data", "io.Table", "RW", ""],
    ["TableView", "display_data", "io.Table", "CALL", ""],
    ["TableView", "row_count", "int", "GET", ""],
    ["TableView", "column_count", "int", "GET", ""],
    ["TableView", "selected", "int", "RW", ""],
    ["TableView", "selected_row", "lib.Option(str[])", "GET", ""],
    ["TableView", "sort", "void", "CALL", "Kcolumn itype bdescending"],
    ["TableView", "reset_sort", "void", "CALL", ""],
    ["TableView", "clear", "void", "CALL", ""],
    ["TableView", "on_select", "func void()", "HANDLER", ""],
    ["TableView", "on_activate", "func void()", "HANDLER", ""],
    ["Container", "plot", "gui.PlotView", "NEW", ""],
    ["PlotView", "show", "void", "CALL", "Pgraph"],
    ["PlotView", "line", "void", "CALL", "Vx vy"],
    ["PlotView", "clear", "void", "CALL", ""],
    ["PlotView", "pixel_width", "int", "GET", ""],
    ["PlotView", "pixel_height", "int", "GET", ""],
    ["Handler", "busy", "bool", "GET", ""],
    ["Handler", "cancel", "bool", "CALL", ""],
    ["Window", "icon", "gui.Image", "RW", ""],
    ["Window", "opacity", "double", "RW", ""],
    ["Window", "topmost", "bool", "RW", ""],
    ["Window", "theme", "gui.Theme", "RW", ""],
    ["Window", "minimize", "void", "CALL", ""],
    ["Window", "maximize", "void", "CALL", ""],
    ["Window", "restore", "void", "CALL", ""],
];
function controlMembers(type) {
    const groups = [type];
    if (['Window','Menu'].includes(type)) groups.push('MenuRoot');
    if (['Menu','Page'].includes(type)) groups.push('Text');
    if (type==='MenuItem') groups.push('Toggle');
    if (type!=='Window') groups.push('Control');
    if (['Window','Panel','Page'].includes(type)) groups.push('Container');
    if (['Label','Button','TextBox','NumberBox','CheckBox','Radio','StatusBar','MenuItem'].includes(type)) groups.push('Text');
    if (['List','Dropdown'].includes(type)) groups.push('Choice');
    if (['TextBox','NumberBox'].includes(type)) groups.push('Edit');
    if (['Button','MenuItem'].includes(type)) groups.push('Click');
    if (['CheckBox','Radio','Dropdown','List','Slider','TextBox','NumberBox','Tabs'].includes(type)) groups.push('Change');
    if (['CheckBox','Radio'].includes(type)) groups.push('Toggle');
    if (['Slider','Progress'].includes(type)) groups.push('Bar');
    if (['Slider','Progress','NumberBox'].includes(type)) groups.push('Numeric');
    if (groups.includes('Click') || groups.includes('Change') || type==='TableView') groups.push('Handler');
    if (['Window','Panel'].includes(type)) groups.push('Layout');
    return CONTROL_API.filter(([receiver])=>groups.includes(receiver)).map(([,name,result,mode,spec])=>{
        if (!['NEW','CALL'].includes(mode)) return {...guiFields([[name,result]])[0],readonly:mode==='GET'};
        if(mode==='NEW') spec+=' |ix iy iwidth iheight benabled bvisible saccessible_name igrow irow icol irow_span icol_span'+(result==='gui.Panel'?' ipadding igap':'');
        let named=false;
        const params=spec.split(' ').filter(Boolean).map(key=>{
            if(key.startsWith('|')) { named=true; key=key.slice(1); }
            const ch=key[0];
            return {name:key.slice(1),type:({s:'str',i:'int',b:'bool',d:'double',a:'str[]',t:'io.Table',p:'plot.Figure',v:'double[]'})[ch.toLowerCase()]||'value',
                optional:ch===ch.toLowerCase(),named};
        });
        return drawingMethod(name,params,'',result);
    });
}
const CONTROL_MEMBERS = Object.fromEntries(CONTROL_TYPES.map(t=>['gui.'+t,controlMembers(t)]));
const WINDOW_MEMBERS = [
    ...controlMembers('Window'),
    {...guiFields([['accept_files','bool']])[0],readonly:false},
    ...guiFields([['handle','HWND'],['width','int'],['height','int'],['focused','bool'],['fps','int'],
        ['client_width','int'],['client_height','int'],['scale_x','double'],['scale_y','double'],
        ['mouse_x','int'],['mouse_y','int'],['mouse_inside','bool'],['wheel_x','double'],['wheel_y','double']]),
    {...guiFields([['fullscreen','bool']])[0],readonly:false,documentation:'全画面表示を取得、変更する。'},
    callable('is_key_down','bool',[{name:'key',type:'gui.Key'}],'指定したキーの押下状態を返す。'),
    callable('is_mouse_down','bool',[{name:'button',type:'gui.MouseButton'}],'指定したマウスボタンの押下状態を返す。'),
    callable('is_key_pressed','bool',[{name:'key',type:'gui.Key'}],'今回のフレームでキーの押下を検出したか。リピートは含まない。'),
    callable('is_key_released','bool',[{name:'key',type:'gui.Key'}],'今回のフレームでキーの解放を検出したか。'),
    callable('is_mouse_pressed','bool',[{name:'button',type:'gui.MouseButton'}],'今回のフレームでボタンの押下を検出したか。'),
    callable('is_mouse_released','bool',[{name:'button',type:'gui.MouseButton'}],'今回のフレームでボタンの解放を検出したか。'),
    drawingMethod('draw',[drawOption('background','0xFFFFFF')],
        'with window.draw() as canvas; で描画を開始する。', 'gui.Canvas'),
    callable('run','void',[],'終了要求までイベントを処理する。'),
    callable('frames','gui.Event',[],'for の走査対象として使う。fps が正の場合にフレームを受け取る。'),
    drawingMethod('load_image',[{name:'path',type:'str'},imageOption('embed','false','bool')],
        'PNG画像を読み込む。embed=true では呼び出し元の .qy からの定数パスを使う。画像の検査はビルド時に行う。','gui.Image'),
    callable('set_title','void',[{name:'title',type:'str'}],'タイトルを変更する。')
];
const STANDARD = [
    enumType('gui.EventKind', ['opened','resized','close_requested','key_down','key_up','text_input',
        'mouse_move','mouse_down','mouse_up','mouse_wheel','mouse_leave','mouse_cancelled','focus_gained','focus_lost','frame','files_dropped','clicked','changed','submitted','command','activated','sorted','plot_resized','handler_completed']),
    enumType('gui.Key', ['unknown', ...'abcdefghijklmnopqrstuvwxyz',
        ...Array.from({length:10}, (_,i) => 'digit_'+i), ...Array.from({length:10}, (_,i) => 'numpad_'+i),
        'numpad_add','numpad_subtract','numpad_multiply','numpad_divide','numpad_decimal','numpad_enter',
        ...Array.from({length:24}, (_,i) => 'f'+(i+1)),
        'escape','enter','space','tab','backspace','insert','delete','home','end','page_up','page_down',
        'left','right','up','down','left_shift','right_shift','left_ctrl','right_ctrl','left_alt','right_alt',
        'caps_lock','num_lock','scroll_lock']),
    enumType('gui.Theme', ['system','light','dark']),
    enumType('gui.ScaleMode', ['dynamic','fit','stretch','integer']),
    enumType('gui.MouseButton', ['unknown','left','right','middle','x1','x2']),
    { name:'Event', path:'gui.Event', type:'gui.Event', kind:'model', builtin:true,
      members:guiFields([['row','int'],['column','int'],['checked','bool'],['selected_index','int'],['number','double'],['source_id','int'],['paths','str[]'],['kind','gui.EventKind'],['width','int'],['height','int'],
          ['client_width','int'],['client_height','int'],['key','gui.Key'],['repeat','bool'],['text','str'],['ctrl','bool'],['shift','bool'],['alt','bool'],
          ['button','gui.MouseButton'],['x','int'],['y','int'],['wheel_x','double'],['wheel_y','double'],['delta','double'],
          ['elapsed','double'],['index','int_64'],['fps','double']]) },
    ...CONTROL_TYPES.map(name=>({name,path:'gui.'+name,kind:'type',type:'gui.'+name,builtin:true})),
    { name:'Window', path:'gui.Window', kind:'type', builtin:true, documentation:'スコープで管理するウィンドウ。' },
    { name:'Image', path:'gui.Image', kind:'type', builtin:true, documentation:'読み込み済みのPNG画像。' },
    ...PLOT_METHODS.filter(([name])=>!FIGURE_ONLY.has(name)).map(([name,ret,args,doc])=>callable('plot.'+name,ret,args,doc)),
    callable('plot.figure','plot.Figure',[netOption('rows','int'),netOption('cols','int')],'独立した図を作る。'),
    netModel('plot.Figure',{},PLOT_METHODS),
    netModel('plot.Point',{row:'int',col:'int',series:'int',index:'int_64',x:'double',y:'double'}),
    callable('gui.message', 'void', [{name:'text',type:'str',optional:false},{name:'title',type:'str',optional:true}], 'メッセージを表示する。'),
    callable('gui.warning', 'void', [{name:'text',type:'str',optional:false},{name:'title',type:'str',optional:true}], '警告を表示する。'),
    callable('gui.error', 'void', [{name:'text',type:'str',optional:false},{name:'title',type:'str',optional:true}], 'エラーを表示する。'),
    callable('gui.confirm', 'bool', [{name:'text',type:'str',optional:false},{name:'title',type:'str',optional:true},{name:'default_yes',type:'bool',optional:true}], 'はいを選択するとtrueを返す。'),
    callable('gui.open_file', 'lib.Option(str)', [{name:'filter',type:'str',optional:true},{name:'title',type:'str',optional:true},{name:'initial',type:'str',optional:true}], 'パスを選択する。取消時は空のOptionを返す。'),
    callable('gui.open_files', 'lib.Option(str[])', [{name:'filter',type:'str',optional:true},{name:'title',type:'str',optional:true},{name:'initial',type:'str',optional:true}], 'パスを選択する。取消時は空のOptionを返す。'),
    callable('gui.open_folder', 'lib.Option(str)', [{name:'title',type:'str',optional:true},{name:'initial',type:'str',optional:true}], 'パスを選択する。取消時は空のOptionを返す。'),
    callable('gui.save_file', 'lib.Option(str)', [{name:'filter',type:'str',optional:true},{name:'title',type:'str',optional:true},{name:'initial',type:'str',optional:true},{name:'name',type:'str',optional:true},{name:'extension',type:'str',optional:true}], 'パスを選択する。取消時は空のOptionを返す。'),
    callable('io.clipboard.read', 'lib.Option(str)', [], 'クリップボードの文字列を取得する。'),
    callable('io.clipboard.write', 'void', [{name:'text',type:'str',optional:false}], '文字列をコピーする。'),
    callable('io.clipboard.clear', 'void', [], 'クリップボードを空にする。'),
    callable('gui.screen_width', 'int', [], '主画面の幅をピクセル単位で返す。'),
    callable('gui.screen_height', 'int', [], '主画面の高さをピクセル単位で返す。'),
    callable('gui.notify', 'void', [{name:'text',type:'str',optional:false},{name:'title',type:'str',optional:true}], 'ウィンドウから通知を送る。'),
    callable('gui.open', 'gui.Window', [
        {name:'title',type:'str'}, {name:'width',type:'int',optional:true,defaultText:'800'},
        {name:'height',type:'int',optional:true,defaultText:'600'}, {name:'fps',type:'int',optional:true,defaultText:'0'},
        {name:'scale',type:'gui.ScaleMode',optional:true,named:true,defaultText:'dynamic'},
        {name:'fullscreen',type:'bool',optional:true,named:true,defaultText:'false'}
    ], 'auto window = gui.open("QYNO") でウィンドウを開く。ブロックを出ると閉じる。'),
    {name:'Map',path:'lib.Map',kind:'type',builtin:true,documentation:'キー型と値型を指定して空のMapを宣言する。',
        typeParameters:[{label:'キー型',initial:'str'},{label:'値型',initial:'int'}]},
    {name:'Set',path:'lib.Set',kind:'type',builtin:true,documentation:'要素型を指定して空のSetを宣言する。',
        typeParameters:[{label:'要素型',initial:'str'}]},
    {name:'Option',path:'lib.Option',kind:'type',builtin:true,documentation:'値が未設定の状態を持てる型。初期値は空。',
        typeParameters:[{label:'値型',initial:'int'}]},
    {...callable('lib.some','lib.Option(T)',[{name:'value',type:'T'}],'指定した値を持つOptionを返す。'),optionConstructor:true},
    {name:'Result',path:'lib.Result',kind:'type',builtin:true,documentation:'成功時の値または失敗理由を持つ型。初期値が必要。',
        typeParameters:[{label:'成功時の型',initial:'int'},{label:'失敗理由の型',initial:'str'}]},
    callable('lib.ok','lib.Result(T, E)',[{name:'value',type:'T'}],'期待するResult型の成功結果を作る。'),
    callable('lib.err','lib.Result(T, E)',[{name:'reason',type:'E'}],'期待するResult型の失敗結果を作る。'),
    enumType('net.ws.Kind',['text','binary']),
    netModel('net.ws.Message',{kind:'net.ws.Kind',bytes:'uint_8[]'},[['text','str']]),
    netModel('net.ws.Connection',{close_code:'lib.Option(int)',close_reason:'str'},[
        ['send','int_64',['data',netTimeout]],['receive','lib.Option(net.ws.Message)',[netTimeout]],['close','void']]),
    ...['connect','connect_async'].map(name=>callable('net.ws.'+name,(name==='connect'?'':'async ')+'net.ws.Connection',
        ['url',netOption('headers','lib.Map(str,str)'),netTimeout,netOption('max_bytes','int_64')],name==='connect'?'WebSocketに接続する。':'await で直接待機し、WebSocketに接続する。')),
    callable('net.http.listen','net.http.Server',[netOption('port','int'),netOption('host','str'),netOption('backlog','int')],'端末内からHTTP要求を受け付ける。'),
    netModel('net.http.Server',{local:'net.Endpoint'},[['accept','net.http.Exchange',[netTimeout,netOption('max_bytes','int_64')]],['close','void']]),
    netModel('net.http.Exchange',{request:'net.http.Request'},[['respond','void',['status',netOption('body','str'),netOption('bytes','uint_8[]'),netOption('json','value'),netOption('headers','lib.Map(str,str)'),netTimeout]],['close','void']]),
    netModel('net.http.Request',{method:'str',path:'str',query:'lib.Option(str)',body:'str',bytes:'uint_8[]',length:'int_64'},[['header','lib.Option(str)',['name']],['headers','str[]',['name']]]),
    netModel('net.udp.Datagram',{peer:'net.Endpoint',bytes:'uint_8[]'}),
    netModel('net.udp.Socket',{local:'net.Endpoint'},[['receive','net.udp.Datagram',[netOption('max_bytes','int_64'),netTimeout]],['send_to','int_64',['data','host','port',netTimeout]],['send_to','int_64',['data','peer',netTimeout]],['close','void']]),
    callable('net.udp.bind','net.udp.Socket',[netOption('port','int'),netOption('host','str')],'UDPソケットを開く。'),
    netModel('net.Endpoint',{address:'str',port:'int',family:'net.Family'}),
    netModel('net.tcp.Stream',{local:'net.Endpoint',peer:'net.Endpoint'},[
        ['read','uint_8[]',[netOption('max_bytes','int_64'),netTimeout]],
        ['read_exact','uint_8[]',['count',netTimeout]],
        ['read_line','lib.Option(str)',[netOption('max_bytes','int_64'),netTimeout]],
        ['write','int_64',['data',netTimeout]],['write_line','int_64',['text',netTimeout]],['close','void']]),
    netModel('net.tcp.Listener',{local:'net.Endpoint'},[['accept','net.tcp.Stream',[netTimeout]],['close','void']]),
    callable('net.tcp.connect','net.tcp.Stream',['host','port',netOption('family','net.Family'),netTimeout],'TCPで接続する。'),
    callable('net.tcp.connect_async','async net.tcp.Stream',['host','port',netOption('family','net.Family'),netTimeout],'await で直接待機し、TCPで接続する。'),
    callable('net.tcp.listen','net.tcp.Listener',['port',netOption('host','str'),netOption('backlog','int')],'TCP接続を待ち受ける。'),
    enumType('net.Family',['any','ipv4','ipv6']),
    enumType('net.ErrorCode',['no_error', 'invalid_argument', 'name_not_found', 'resolve_failed', 'timeout', 'connection_refused', 'unreachable', 'connection_lost', 'tls_failed', 'certificate_invalid', 'invalid_url', 'invalid_header', 'invalid_response', 'redirect_limit', 'redirect_denied', 'size_limit', 'unavailable', 'system_error','address_in_use','address_unavailable','closed','unexpected_eof','resource_limit','message_too_large','protocol_error']),
    {...TASK_ERROR,path:'net.Error',type:'net.Error',members:[['code','net.ErrorCode'],['message','str'],['operation','str'],['host','str'],['os_code','int_64'],['source','str'],['line','int'],['column','int']].map(([name,type])=>({name,type,rank:0,kind:'field',visibility:'public',builtin:true}))},
    {name:'Url',path:'net.url.Url',type:'net.url.Url',kind:'model',builtin:true,
        members:[...Object.entries({scheme:'str',host:'str',port:'int',explicit_port:'bool',path:'str',query:'lib.Option(str)',fragment:'lib.Option(str)'}).map(([name,type])=>({name,type,kind:'field',visibility:'public',readonly:true,builtin:true})),callable('net.url.Url.text','str',[],'URLを再構成する。')]},
    callable('io.binary.encode','uint_8[]',['value',netOption('max_bytes','int_64')],'型付きバイナリを扱う。'),
    callable('io.binary.decode','T',['bytes',{name:'type',type:'type',named:true},netOption('max_bytes','int_64')],'型付きバイナリを扱う。'),
    callable('io.binary.write','int_64',['path','value',netOption('max_bytes','int_64')],'型付きバイナリを扱う。'),
    callable('io.binary.read','T',['path',{name:'type',type:'type',named:true},netOption('max_bytes','int_64')],'型付きバイナリを扱う。'),
    callable('io.gzip.compress','uint_8[]',['bytes',netOption('level','int'),netOption('max_bytes','int_64')],'gzip形式のバイト列を扱う。'),
    callable('io.gzip.decompress','uint_8[]',['bytes',netOption('max_bytes','int_64')],'gzip形式のバイト列を扱う。'),
    callable('io.gzip.write','int_64',['path','bytes',netOption('level','int'),netOption('max_bytes','int_64')],'gzip形式のバイト列を扱う。'),
    callable('io.gzip.read','uint_8[]',['path',netOption('max_bytes','int_64')],'gzip形式のバイト列を扱う。'),
    callable('io.sqlite.open','io.sqlite.Connection',['path',netOption('read_only','bool'),netOption('create','bool'),netTimeout],'SQLiteファイルに接続する。'),
    callable('io.sqlite.memory','io.sqlite.Connection',[],'メモリ上にデータベースを作成する。'),
    enumType('io.sqlite.Mode',['deferred','immediate','exclusive']),
    netModel('io.sqlite.Transaction',{},[['insert_table','int_64',['name','table']],['execute','int_64',['sql']],['query','io.sqlite.Rows',['sql',netOption('max_rows','int_64'),netOption('max_bytes','int_64')]],['commit','void'],['rollback','void']]),
    netModel('io.sqlite.Connection',{},[['transaction','io.sqlite.Transaction',[netOption('mode','io.sqlite.Mode')]],['insert_table','int_64',['name','table']],['execute','int_64',['sql']],['query','io.sqlite.Rows',['sql',netOption('max_rows','int_64'),netOption('max_bytes','int_64')]],['close','void']]),
    netModel('io.sqlite.Rows',{columns:'str[]',rows:'io.sqlite.Row[]'},[['to_table','io.Table',[netOption('null_text','str'),netOption('blob','str')]]]),
    netModel('io.sqlite.Row',{},[['kind','io.sqlite.Kind',['column']],['get','T',['column',{name:'type',type:'type',named:true}]]]),
    enumType('io.sqlite.Kind',['missing','integer','real','text','blob']),
    enumType('io.sqlite.ErrorCode','no_error unavailable open_failed read_only busy closed invalid_sql multiple_statements unsupported_statement constraint parameter_mismatch column_not_found ambiguous_column null_value type_mismatch out_of_range invalid_data size_limit transaction_state io_error system_error invalid_argument'.split(' ')),
    enumType('io.json.Kind',['null_value','boolean','number','string','array','object']),
    {name:'Value',path:'io.json.Value',type:'io.json.Value',kind:'model',builtin:true,
        members:[{name:'kind',type:'io.json.Kind',kind:'field',builtin:true},{name:'length',type:'int',kind:'field',builtin:true},
            callable('io.json.Value.get','lib.Option(io.json.Value)',['key'],'キーまたは添字を指定して取得する。'),
            callable('io.json.Value.contains','bool',['key'],'キーの有無を返す。'),
            callable('io.json.Value.keys','str[]',[],'キーの一覧を返す。'),
            callable('io.json.Value.read','auto',['type'],'指定した型で読み込む。')]},
    {name:'Response',path:'net.http.Response',type:'net.http.Response',kind:'model',builtin:true,
        members:[...Object.entries({status:'int',ok:'bool',url:'str',body:'str',bytes:'uint_8[]',length:'int_64'}).map(([name,type])=>({name,type,kind:'field',visibility:'public',readonly:true,builtin:true})),
            callable('net.http.Response.header','lib.Option(str)',['name'],'先頭のヘッダーを返す。'),
            callable('net.http.Response.headers','str[]',['name'],'同名のヘッダーを順に返す。')]},
    {name:'Download',path:'net.http.Download',type:'net.http.Download',kind:'model',builtin:true,
        members:Object.entries({status:'int',url:'str',path:'str',saved:'bool',written:'int_64'}).map(([name,type])=>({name,type,kind:'field',visibility:'public',readonly:true,builtin:true}))},
    TASK_STATE,
    callable('task.group','task.Group',[],'withで子タスクの終了と後始末を管理する。'),
    callable('task.first','async T',[{name:'jobs',type:'async T'}],'最初の成功を選び、残りをキャンセルして全件の終了を待つ。'),
    callable('task.all','async T[]',[{name:'jobs',type:'async T'}],'同じ完了型のタスクを待ち、入力順の配列を返すタスクを作る。'),
    callable('task.with_timeout','async T',[{name:'job',type:'async T'},{name:'seconds',type:'quadruple'}],'期限切れでは対象をキャンセルし、後始末を待って通知する。'),
    callable('task.yield','async void',[],'次の実行機会へ制御を譲るタスクを返す。'),
    callable('time.sleep_async','async void',[{name:'seconds',type:'quadruple'}],'指定した秒数を待つタスクを返す。'),
    COMMON_ERROR_CODE, COMMON_ERROR, TASK_ERROR_CODE, TASK_ERROR, PATH_KIND, PATH_INFO, SEEK_ORIGIN, WEEKDAY, DATE_TIME, STOPWATCH, RANDOM_GENERATOR, ...RANDOM_FUNCTIONS,
    callable('time.now', "quadruple", [], "UNIX時刻の秒数。日時用。OSによる時刻変更の影響を受けます。"),
    callable('time.monotonic', "quadruple", [], "後戻りしない時計の秒数。起点は非公開で、処理時間や期限の計測に使います。"),
    callable('time.cpu', "quadruple", [], "プロセスが使用したuser+kernelのCPU秒数。"),
    callable('time.elapsed', "quadruple", [{"name": "start", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.sleep', "void", [{"name": "seconds", "type": "quadruple"}], "有限・非負の期間だけ待機します。秒単位。0は即時復帰。"),
    callable('time.sleep_until', "void", [{"name": "deadline", "type": "quadruple"}], "monotonicの指定期限まで待ちます。過去の期限なら即時復帰。"),
    callable('time.nanoseconds', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.microseconds', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.milliseconds', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.seconds', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.minutes', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.hours', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.days', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.weeks', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.in_nanoseconds', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.in_microseconds', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.in_milliseconds', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.in_seconds', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.in_minutes', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.in_hours', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.in_days', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.in_weeks', "quadruple", [{"name": "value", "type": "quadruple"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    netModel('time.Duration',{nanoseconds:'int_128'}),
    callable('time.duration','time.Duration',['seconds'],'秒数を期間に変換する。'),
    callable('time.to_seconds','quadruple',['duration'],'期間を秒数に変換する。'),
    callable('time.parse_datetime','time.DateTime',['text'],'時差を保持して日時を読み取る。'),
    callable('time.add','time.DateTime',['date','duration'],'日時に期間を加える。'),
    callable('time.between','time.Duration',['start','end'],'日時の差を求める。'),
    callable('time.at_offset','time.DateTime',['date','offset_minutes'],'固定オフセットを変更する。'),
    callable('time.to_datetime', "time.DateTime", [{"name": "timestamp", "type": "quadruple"}, {"name": "offset_minutes", "type": "int", "optional": true, "default": "0"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.to_timestamp', "quadruple", [{"name": "date", "type": "time.DateTime"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.weekday', "time.Weekday", [{"name": "date", "type": "time.DateTime"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.day_of_year', "int", [{"name": "date", "type": "time.DateTime"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.is_leap_year', "bool", [{"name": "year", "type": "int"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.days_in_month', "int", [{"name": "year", "type": "int"}, {"name": "month", "type": "int"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.iso_format', "str", [{"name": "timestamp", "type": "quadruple"}, {"name": "offset_minutes", "type": "int", "optional": true, "default": "0"}], "日時を小数秒9桁と必須のZ/固定オフセットで表示します。"),
    callable('time.format', "str", [{"name": "timestamp", "type": "quadruple"}, {"name": "pattern", "type": "str", "placeholder": "\"%Y-%m-%d %H:%M:%S\""}, {"name": "offset_minutes", "type": "int", "optional": true, "default": "0"}], "UTC/固定オフセットで日時を表示。%fは6桁、%Nは9桁。"),
    callable('time.parse', "quadruple", [{"name": "text", "type": "str"}], "秒単位のquadrupleを使用するtime標準関数。UTC/固定オフセットに対応します。"),
    callable('time.try_parse', "bool", [{"name": "text", "type": "str"}, {"name": "destination", "type": "quadruple", "ref": true}], "ISO日時を解析。失敗時falseで出力先を保持します。出力先はref quadruple。"),
    callable('time.format_duration', "str", [{"name": "seconds", "type": "quadruple"}, {"name": "digits", "type": "int", "optional": true, "default": "3"}], "[-][Dd ]HH:MM:SSの形式で期間を表示。digitsは0〜9。"),
    ...['NANOSECOND','MICROSECOND','MILLISECOND','SECOND','MINUTE','HOUR','DAY','WEEK'].map(name=>({name,path:'time.'+name,type:'quadruple',kind:'constant',readonly:true,builtin:true,documentation:'秒単位の時間定数'})),
    IO_ERROR_CODE, IO_ERROR, TABLE, TABLE_GROUP, ...TABLE_FUNCTIONS,
    ...['sum', 'min', 'max', 'mean'].map(name => ({
        ...callable('lib.' + name, 'auto', [{name:'values', type:'number', rank:1}],
            {sum:'配列の合計を求める。',min:'配列の最小値を返す。',max:'配列の最大値を返す。',mean:'配列の算術平均を求める。'}[name]),
        aggregate:name
    })),
    ...['complex','complex_32','complex_64','complex_128','complex_256'].map(type=>callable(type,type,[{name:'real',type:({complex_32:'half',complex_64:'float',complex_256:'quadruple'}[type]||'double'),optional:true,defaultText:'0.0'},{name:'imag',type:({complex_32:'half',complex_64:'float',complex_256:'quadruple'}[type]||'double'),optional:true,defaultText:'0.0'}], '複素数を構築します。complexはcomplex_128の別名。real / imagは実数、値1個なら実数または複素数から変換できます。i4.0 / 4.0iも使用できます。')),

    ...INTEGER_TYPES.map(type => callable(type, type, [{name:'value',type:'integer / half / float / double / quadruple / str'},{name:'base',type:'int',optional:true,defaultText:'0'}], 'intとuintはそれぞれ符号付きと符号なしの32bit型です。範囲を検査して整数型へ変換します。strの変換にはbase=0/2/8/10/16を指定できます。')),
    callable('math.sqrt', 'half / float / double / quadruple / complex_32 / complex_64 / complex / complex_256', ['x'], '平方根を返します。複素数は主平方根、64bit以下のint引数はdouble、int_128引数はquadrupleに変換します。'),
    callable('math.abs', 'integer / half / float / double / quadruple', ['x'], '絶対値。複素数は実数の大きさを返します。|x| の表記も使用できます。'),
    callable('math.round', 'integer / half / float / double / quadruple', ['x', { name: 'digits', type: 'int', optional: true, default: '0' }], '指定桁で四捨五入します。'),
    callable('math.ceil', 'integer / half / float / double / quadruple', ['x', { name: 'digits', type: 'int', optional: true, default: '0' }], '指定桁で天井関数に従って丸めます。'),
    callable('math.sign', 'int', ['x'], 'Rの符号。負なら−1、±0なら0、正なら1'),
    callable('math.lerp', 'T', ['a', 'b', 't'], 'aからbへ割合tで補間。t=0、1では端点をそのまま返し、外挿を許す'),
    callable('math.hypot', 'T', ['x', 'y'], '原点からのユークリッド距離'),
    callable('math.distance', 'T', ['x1', 'y1', 'x2', 'y2'], '2点間のユークリッド距離'),
    callable('math.remap', 'T', ['x', 'a', 'b', 'c', 'd'], 'aをc、bをdへ移す。a < b を要求し、c > d と c=d も許す'),
    callable('math.cbrt', 'T', ['x'], '負数も含む実立方根。±0の符号を維持'),
    callable('math.gcd', 'T', ['a', 'b'], '同じ型の整数2個を受け非負の結果を返す。gcd(0,0)=0。片方が零ならlcmは0'),
    callable('math.lcm', 'T', ['a', 'b'], '同じ型の整数2個を受け非負の結果を返す。gcd(0,0)=0。片方が零ならlcmは0'),
    callable('math.trunc', 'T', ['x'], '零方向に丸める。'),
    callable('math.roundeven', 'T', ['x'], '最も近い整数に丸める。中間なら偶数を取る。'),
    callable('math.fmod', 'T', ['x', 'y'], '商を零方向に丸めた剰余。結果の符号はx。y=0 は零除算'),
    callable('math.isclose', 'bool', ['a', 'b', {name:'rtol',type:'value',optional:true,named:true}, {name:'atol',type:'value',optional:true,named:true}], '相対・絶対許容誤差による比較。許容誤差は名前付き指定'),
    callable('math.isfinite', 'bool', ['x'], '有限値か判定する'),
    callable('math.isinf', 'bool', ['x'], '無限大か判定する'),
    callable('math.isnan', 'bool', ['x'], 'NaNか判定する'),
    callable('math.copysign', 'T', ['x', 'y'], '小数xの大きさと小数yの符号を組み合わせる。負の零を含む'),
    callable('math.fma', 'T', ['a', 'b', 'c'], 'Pに変換した3値について積と和を無限精度で求め、最終結果のみ丸めた値'),
    {name:'i',path:'math.i',kind:'constant',type:'complex_128',readonly:true,builtin:true,rank:0},
    ...['pi','tau','e','sqrt2','ln2','ln10'].map(name=>({
        name,path:'math.'+name,kind:'constant',type:'double',readonly:true,builtin:true,rank:0
    })),
    callable('math.sin', 'T', ['x'], 'ラジアン。tanは有限な入力値に対して計算する'),
    callable('math.cos', 'T', ['x'], 'ラジアン。tanは有限な入力値に対して計算する'),
    callable('math.tan', 'T', ['x'], 'ラジアン。tanは有限な入力値に対して計算する'),
    callable('math.asin', 'T', ['x'], '−1≤x≤1。主値は順に [−π/2,π/2]、[0,π]'),
    callable('math.acos', 'T', ['x'], '−1≤x≤1。主値は順に [−π/2,π/2]、[0,π]'),
    callable('math.atan', 'T', ['x'], 'atanは (−π/2,π/2)、atan2は [−π,π]。符号付き零で軸を区別'),
    callable('math.atan2', 'T', ['y', 'x'], 'atanは (−π/2,π/2)、atan2は [−π,π]。符号付き零で軸を区別'),
    callable('math.radians', 'T', ['x'], '度からラジアン、ラジアンから度'),
    callable('math.degrees', 'T', ['x'], '度からラジアン、ラジアンから度'),
    callable('math.sinh', 'T', ['x'], '双曲線関数。大きな絶対値でのtanhは±1に近づく'),
    callable('math.cosh', 'T', ['x'], '双曲線関数。大きな絶対値でのtanhは±1に近づく'),
    callable('math.tanh', 'T', ['x'], '双曲線関数。大きな絶対値でのtanhは±1に近づく'),
    callable('math.asinh', 'T', ['x'], '逆双曲線関数。acosh は x ≥ 1、atanh は −1 < x < 1。'),
    callable('math.acosh', 'T', ['x'], '逆双曲線関数。acosh は x ≥ 1、atanh は −1 < x < 1。'),
    callable('math.atanh', 'T', ['x'], '逆双曲線関数。acosh は x ≥ 1、atanh は −1 < x < 1。'),
    callable('math.finfo', 'T', ['type'], '1の直上との間隔、最小有限値、最大有限値、最小正規正数'),
    callable('math.iinfo', 'T', ['type'], '表現できる整数の両端'),
    callable('math.exp', 'T', ['x'], '自然指数関数'),
    callable('math.exp2', 'T', ['x'], '2のx乗'),
    callable('math.expm1', 'T', ['x'], ' eˣ−1。零の近くで直接差を取らない'),
    callable('math.log', 'T', ['x'], '自然対数'),
    callable('math.log2', 'T', ['x'], '2を底とする対数'),
    callable('math.log10', 'T', ['x'], '常用対数'),
    callable('math.log1p', 'T', ['x'], ' ln(1+x)。微小なxでも変化を残す'),
    callable('math.conj', 'K', ['z'], '実部を保ち、虚部の符号を反転。±0も反転'),
    callable('math.arg', 'T', ['z'], 'atan2(z.imag, z.real)。偏角の単位はラジアン'),
    callable('math.erf', 'T', ['x'], '誤差関数と相補誤差関数'),
    callable('math.erfc', 'T', ['x'], '誤差関数と相補誤差関数'),
    callable('math.gamma', 'T', ['x'], 'Γ(x) と ln(絶対値Γ(x))。零と負の整数は定義域外'),
    callable('math.lgamma', 'T', ['x'], 'Γ(x) と ln(絶対値Γ(x))。零と負の整数は定義域外'),
    callable('lib.arange', 'I[]', [{name:'range',type:'range',range:true,placeholder:'0 <= _ < 10'}, {name:'step',type:'update',optional:true,placeholder:'_ += 2'}], '不等式で整数列を作る。更新式を省略すると1ずつ進む。'),
    callable('lib.linspace', 'W[]', [{name:'range',type:'range',range:true,placeholder:'0 <= _ <= 1'}, {name:'n',type:'int'}], '等間隔にn点を取る。右端を含めるかは不等号で指定する。'),
    callable('lib.allclose', 'bool', ['a', 'b', {name:'rtol',type:'value',optional:true,named:true}, {name:'atol',type:'value',optional:true,named:true}], '同形の実数配列を比較しboolを返す。許容値の規則と参照側はiscloseと共通'),
    callable('lib.prod', 'S', ['a'], '空積は1。積を求める'),
    callable('lib.cumsum', 'S[]', ['a'], '空は空。先頭から対象の要素を含む累積値'),
    callable('lib.cumprod', 'S[]', ['a'], '空は空。先頭から対象の要素を含む累積値'),
    callable('lib.argmin', 'int', ['a'], '空配列はエラーとなる。同値は最初の添字を返す'),
    callable('lib.argmax', 'int', ['a'], '空配列はエラーとなる。同値は最初の添字を返す'),
    callable('lib.ptp', 'S', ['a'], '空配列はエラーとなる。最大値と最小値の差を拡張した型で計算'),
    callable('lib.median', 'W', ['a'], '空配列はエラーとなる。偶数個なら中央2値の中点'),
    callable('lib.var', 'W', ['a', {name:'ddof',type:'int',optional:true,named:true}], '空配列はエラーとなる。ddofは名前付きのintで 0≤ddof<N。違反はD'),
    callable('lib.std', 'W', ['a', {name:'ddof',type:'int',optional:true,named:true}], '空配列はエラーとなる。ddofは名前付きのintで 0≤ddof<N。違反はD'),
    callable('lib.quantile', 'W', ['a', 'q'], '空配列はエラーとなる。qは0〜1、pは0〜100の有限な実数。両端を含み範囲外はエラーとなる'),
    callable('lib.percentile', 'W', ['a', 'p'], '空配列はエラーとなる。qは0〜1、pは0〜100の有限な実数。両端を含み範囲外はエラーとなる'),
    callable('lib.diff', 'W[]', ['y'], '空・1点は空。N≥2なら y[i+1] - y[i] をN−1個返す'),
    callable('lib.gradient', 'W[]', ['y', 'x'], 'N≥2、xは狭義単調。両端を含むN個の近似微分値'),
    callable('lib.trapezoid', 'W', ['y', 'x'], '空はE、1点は0。与えた順序で符号付き面積を求める'),
    callable('lib.interp', 'W', ['x', 'xp', 'fp'], 'xpとfpは長さ2以上、xpは狭義昇順。問い合わせxはスカラーまたは1次元配列'),
    callable('math.dot', 'W', ['a', 'b'], 'Σaᵢbᵢ。複素数でも共役を取らない'),
    callable('math.vdot', 'W', ['a', 'b'], 'Σconj(aᵢ)bᵢ。実数ではdotと同じ'),
    callable('math.norm', 'W', ['a'], 'ベクトルの2ノルム、行列のフロベニウスノルム'),
    callable('math.matmul', 'W[][]', ['a', 'b'], '(m) の配列'),
    callable('lib.transpose', 'T[][]', ['a'], '入力と同じ要素型で (n,m)。共役は取らない'),
    callable('math.solve', 'W[]', ['a', 'b'], '長さnのW[]。Ax=bの解'),
    callable('math.lstsq', 'W[]', ['a', 'b'], '長さnのW[]。二乗残差を最小にする係数'),
    callable('math.polyfit', 'W[]', ['x', 'y', 'degree'], '長さdegree+1のW[]。定数項から昇順'),
    callable('math.polyval', 'W', ['c', 'x'], 'スカラーならW、配列ならW[]'),
    callable('math.fft', 'complex_128[] / complex_256[]', [{name:'x',type:'real / complex',rank:1}], 'N点の複素スペクトル'),
    callable('math.ifft', 'complex_128[] / complex_256[]', [{name:'spectrum',type:'complex_128 / complex_256',rank:1}], 'N点の複素時系列'),
    callable('math.rfft', 'complex_128[] / complex_256[]', [{name:'x',type:'real',rank:1}], '0〜floor(N/2)の非負周波数成分'),
    callable('math.irfft', 'double[] / quadruple[]', [{name:'spectrum',type:'complex_128 / complex_256',rank:1}, {name:'n',type:'int',optional:true,named:true}], 'n点の実数時系列'),
    callable('math.fftfreq', 'double[]', ['n', {name:'d',type:'double',optional:true,named:true}], 'FFTの周波数。dは標本間隔。'),
    callable('math.rfftfreq', 'double[]', ['n', {name:'d',type:'double',optional:true,named:true}], '実数FFTの周波数。dは標本間隔。'),
    callable('net.hostname', 'str', [], 'ローカルのホスト名。ドメイン名の補完や外部照会はしない'),
    callable('net.addresses', 'str[]', [{name:'family',type:'net.Family',optional:true,named:true}, {name:'loopback',type:'bool',optional:true,named:true}], '有効なローカルインターフェースのユニキャストアドレス。該当なしは空配列'),
    callable('net.resolve', 'str[]', ['host', {name:'family',type:'net.Family',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}], '指定ホストのアドレス。指定系列の候補がない場合はname_not_found'),
    callable('net.resolve_async', 'async str[]', ['host', {name:'family',type:'net.Family',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}], '指定ホストのアドレス。指定系列の候補がない場合はname_not_found'),
    callable('io.encode', 'uint_8[]', ['text', {name:'encoding',type:'str',optional:true,named:true}, {name:'bom',type:'bool',optional:true,named:true}], 'strを指定した文字コードのバイト列にする'),
    callable('io.decode', 'str', ['data', {name:'encoding',type:'str',optional:true,named:true}, {name:'bom',type:'bool',optional:true,named:true}], 'uint_8[]を厳密に復号する'),
    callable('io.base64.encode', 'str', ['data'], 'strを指定した文字コードのバイト列にする'),
    callable('io.base64.decode', 'uint_8[]', ['text'], 'uint_8[]を厳密に復号する'),
    callable('net.url.parse', 'net.url.Url', ['text'], 'HTTPまたはHTTPSの絶対URLを分解する'),
    callable('net.url.encode', 'str', ['text'], 'パスの1区画やクエリ値のUTF-8をパーセント符号化する'),
    callable('net.url.decode', 'str', ['text'], 'パーセント表記を1回だけ復号する'),
    callable('net.url.join', 'str', ['base', 'reference'], '絶対URLに対し相対参照を解決する。両引数はstr'),
    callable('io.json.parse', 'io.json.Value', ['text', {name:'type',type:'type',optional:true,named:true}], 'io.json.Value'),
    callable('io.json.format', 'str', ['value', {name:'indent',type:'int',optional:true,named:true}], 'str'),
    callable('io.json.read', 'io.json.Value', ['path', {name:'type',type:'type',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}], '指定型。typeを省略するとValue'),
    callable('io.json.write', 'int_64', ['path', 'value', {name:'indent',type:'int',optional:true,named:true}], 'int_64。UTF-8で書いたバイト数'),
    callable('net.http.get', 'net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.get_async', 'async net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.head', 'net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.head_async', 'async net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.post', 'net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}, {name:'body',type:'str',optional:true,named:true}, {name:'bytes',type:'uint_8[]',optional:true,named:true}, {name:'json',type:'value',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.post_async', 'async net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}, {name:'body',type:'str',optional:true,named:true}, {name:'bytes',type:'uint_8[]',optional:true,named:true}, {name:'json',type:'value',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.put', 'net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}, {name:'body',type:'str',optional:true,named:true}, {name:'bytes',type:'uint_8[]',optional:true,named:true}, {name:'json',type:'value',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.put_async', 'async net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}, {name:'body',type:'str',optional:true,named:true}, {name:'bytes',type:'uint_8[]',optional:true,named:true}, {name:'json',type:'value',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.patch', 'net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}, {name:'body',type:'str',optional:true,named:true}, {name:'bytes',type:'uint_8[]',optional:true,named:true}, {name:'json',type:'value',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.patch_async', 'async net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}, {name:'body',type:'str',optional:true,named:true}, {name:'bytes',type:'uint_8[]',optional:true,named:true}, {name:'json',type:'value',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.delete', 'net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.delete_async', 'async net.http.Response', ['url', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}], '`net.http` に GET、HEAD、POST、PUT、PATCH、DELETE を追加した。本文には文字列、バイト列、JSON を指定できる。'),
    callable('net.http.download', 'net.http.Download', ['url', 'path', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}, {name:'overwrite',type:'bool',optional:true,named:true}], 'GETの200だけを指定したファイルに保存する'),
    callable('net.http.download_async', 'async net.http.Download', ['url', 'path', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'redirects',type:'int',optional:true,named:true}, {name:'overwrite',type:'bool',optional:true,named:true}], 'GETの200だけを指定したファイルに保存する'),
    callable('net.http.upload', 'net.http.Response', ['url', 'path', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'max_upload_bytes',type:'int_64',optional:true,named:true}, {name:'method',type:'str',optional:true,named:true}], 'ファイル本体をPOSTする。本文の型はapplication/octet-stream'),
    callable('net.http.upload_async', 'async net.http.Response', ['url', 'path', {name:'headers',type:'lib.Map(str,str)',optional:true,named:true}, {name:'timeout',type:'double',optional:true,named:true}, {name:'max_bytes',type:'int_64',optional:true,named:true}, {name:'max_upload_bytes',type:'int_64',optional:true,named:true}, {name:'method',type:'str',optional:true,named:true}], 'ファイル本体をPOSTする。本文の型はapplication/octet-stream'),
    callable('math.clamp', 'T', ['x', 'low', 'high'], '整数または小数を両端を含む範囲に収める。'),
    callable('math.floor', 'integer / half / float / double / quadruple', ['x', { name: 'digits', type: 'int', optional: true, default: '0' }], '指定桁で床関数に従って丸めます。'),
    callable('int','int',[{name:'value',type:'int / float / double / str'},{name:'base',type:'int',optional:true,defaultText:'0'}], '数値を32bit符号付きint（int_32）に範囲検査付きで変換します。64bitはint_64を明示します。strは接頭辞を自動判定し、base=0/2/8/10/16を指定できます。baseはstrの変換にだけ使えます。'),
    ...['half', 'float', 'double', 'quadruple'].map(type => callable(type, type, ['value'], `数値を ${type} に変換します。halfはbinary16、quadrupleはbinary128。half / quadrupleは10進文字列からも変換できます。`)),
    callable('char', 'char', [{ name: 'text', type: 'str / char' }], 'Unicode拡張書記素クラスタを1個含む文字列へ変換します。'),
    callable('str','str',[{name:'value',type:'integer / half / quadruple / str / char'},{name:'base',type:'int',optional:true,defaultText:'10'},{name:'prefix',type:'bool',optional:true,defaultText:'false'}], '整数を2/8/10/16進に文字列化します。prefix=trueで接頭辞を付けます。base/prefixはintの変換にだけ使えます。half / quadrupleは10進表示で文字列化できます。str/charの従来の変換も利用できます。'),
    callable('io.print', 'void', [{ name: 'values', type: 'value...', optional: true, placeholder: '"text"' }, { name: 'sep', type: 'str', optional: true, default: '" "' }, { name: 'end', type: 'value', optional: true, default: '"\\n"' }], '値を表示する。複数引数、sep、end、{式:書式}を指定できる。文字列リテラルの[...]は端末用の数式として表示する。'),
    {...callable('io.input', 'context / bool', [{ name: 'target', type: 'value', optional: true }], 'input(target) は直接入力。値を返す形式は input() / input(prompt=message)。入力先を指定した形式は bool を返します。'),
        inputForms: [
            {type:'bool', params:[{name:'target', type:'value'}],
                documentation:'変数や配列要素に直接読み込みます。入力テンプレートの {変数} も入力先を表します。'},
            {type:'context', params:[{name:'prompt',type:'value',label:'prompt=message'}],
                documentation:'プロンプトを表示し、入力値を返します。プロンプトには補間を含まない値を指定します。'},
            {type:'context', params:[], documentation:'プロンプトを表示せず、入力値を返します。'}
        ]},
    callable('lib.size', 'int_64', ['value'], '値のビット数。型の論理幅またはUTF-8本体・全要素の合計を返します。実メモリ確保量・予約容量・管理情報は含みません。'),
    callable('lib.length', 'int_64', ['value'], '文字列は書記素数、配列は外側の要素数、MapとSetは登録件数、数値は符号を除いた整数部分の10進桁数。0は1桁。'),
    ...['join','basename','dirname','extension','stem','is_absolute','is_relative','normalize','with_extension'].map(name=>callable('io.path.'+name, ['is_absolute','is_relative'].includes(name)?'bool':'str',
        name==='join'?[{name:'base',type:'str'},{name:'child',type:'str'}]:name==='with_extension'?[{name:'path',type:'str'},{name:'extension',type:'str'}]:[{name:'path',type:'str'}],
        ({join:'パス2個を結合します。',basename:'末尾の名前を取得します。',dirname:'親パスを取得します。',extension:'最後の拡張子をドット付きで返します。',stem:'拡張子を除いた末尾の名前を返します。',is_absolute:'完全な絶対パスか判定します。',is_relative:'完全な絶対パスでないか判定します。',normalize:'区切りと余分な . を整理します。.. は保持します。',with_extension:'拡張子を変更します。空文字なら削除します。'})[name]+' 生成先OSの規則で処理し、ファイルへはアクセスしません。')),
    callable('io.path.info','io.path.PathInfo',[{name:'path',type:'str / char'},{name:'follow_links',type:'bool',optional:true,default:'false',defaultText:'false'}],'パスの種別、通常ファイルのサイズ、更新日時を取得する。既定では最後のリンクを追跡しない。末尾の区切りはルート以外で取り除く。'),
    callable('io.dir.exists','bool',[{name:'path',type:'str / char'}],'ディレクトリの存在を確認する。'),
    callable('io.dir.create','void',[{name:'path',type:'str / char'}],'ディレクトリを1階層作成する。既存の項目はエラーとなる。'),
    {...callable('io.dir.list','str',[{name:'path',type:'str / char'},{name:'max_entries',type:'int_64',optional:true,default:'1048576',defaultText:'1048576'},{name:'max_name_bytes',type:'int_64',optional:true,default:'67108864',defaultText:'67108864'}],'直下の名前をUTF-8のバイト順で返す。'),rank:1},
    callable('io.dir.remove','void',[{name:'path',type:'str / char'}],'空のディレクトリを削除する。リンクは削除しない。'),
    {...callable('lib.find','lib.Option(T)',[{name:'values',type:'array'},{name:'predicate',type:'func bool(value)'}],'条件に合う最初の要素をOptionで返す。未検出なら空。'),collectionQuery:'find'},
    {...callable('lib.filter','auto',[{name:'values',type:'array'},{name:'predicate',type:'func bool(value)'}],'条件に合う要素を入力順の新しい配列として返す。'),collectionQuery:true},
    callable('lib.count','int_64',[{name:'values',type:'array'},{name:'predicate',type:'func bool(value)'}],'条件に合う要素の数を返す。'),
    callable('lib.any','bool',[{name:'values',type:'array'},{name:'predicate',type:'func bool(value)'}],'条件に合う要素が見つかればtrueを返す。空配列はfalse。'),
    callable('lib.all','bool',[{name:'values',type:'array'},{name:'predicate',type:'func bool(value)'}],'すべての要素が条件に合えばtrueを返す。空配列もtrue。'),
    callable('io.file.read_text_async','async str',[{name:'path',type:'str / char'},{name:'max_bytes',type:'int_64',optional:true,default:'67108864',defaultText:'67108864'}],'UTF-8のファイルを非同期で読み込む。awaitで文字列を取得する。'),
    callable('io.file.write_text_async','async int_64',[{name:'path',type:'str / char'},{name:'text',type:'str / char'}],'文字列を非同期で上書きする。awaitで書き込みバイト数を取得する。'),
    callable('io.file.append_text_async','async int_64',[{name:'path',type:'str / char'},{name:'text',type:'str / char'}],'文字列を非同期で追記し、書き込みバイト数を返す。'),
    {...callable('io.file.read_lines_async','async str',[{name:'path',type:'str / char'},{name:'max_bytes',type:'int_64',optional:true,defaultText:'67108864'},{name:'max_lines',type:'int_64',optional:true,defaultText:'1048576'}],'UTF-8のファイルを非同期で行の配列として読み込む。'),rank:1},
    callable('io.file.write_lines_async','async int_64',[{name:'path',type:'str / char'},{name:'lines',type:'str',rank:1},{name:'newline',type:'str / char',optional:true,defaultText:'"\\n"'},{name:'final_newline',type:'bool',optional:true,defaultText:'true'}],'行の配列を非同期で書き込み、バイト数を返す。'),
    {...callable('io.file.read_bytes_async','async uint_8',[{name:'path',type:'str / char'},{name:'max_bytes',type:'int_64',optional:true,defaultText:'67108864'}],'ファイル全体を非同期でバイト配列として読み込む。'),rank:1},
    callable('io.file.write_bytes_async','async int_64',[{name:'path',type:'str / char'},{name:'data',type:'uint_8',rank:1}],'バイト配列を非同期で上書きし、書き込んだバイト数を返す。'),
    callable('io.file.append_bytes_async','async int_64',[{name:'path',type:'str / char'},{name:'data',type:'uint_8',rank:1}],'バイト配列を非同期で追記し、書き込んだバイト数を返す。'),
    callable('io.file.read_text','str',[{name:'path',type:'str / char'},{name:'max_bytes',type:'int_64',optional:true,default:'67108864',defaultText:'67108864'}],'UTF-8のファイルを文字列として読み込む。開閉は内部で行う。'),
    {...callable('io.file.read_lines','str',[{name:'path',type:'str / char'},{name:'max_bytes',type:'int_64',optional:true,default:'67108864',defaultText:'67108864'},{name:'max_lines',type:'int_64',optional:true,default:'1048576',defaultText:'1048576'}],'UTF-8のファイルを行の配列として読み込む。'),rank:1},
    ...['write_text','append_text'].map(name=>callable('io.file.'+name,'int_64',[{name:'path',type:'str / char'},{name:'text',type:'str / char'}],name==='write_text'?'文字列を上書きし、バイト数を返す。':'文字列を追記し、バイト数を返す。')),
    callable('io.file.write_lines','int_64',[{name:'path',type:'str / char'},{name:'lines',type:'str',rank:1},{name:'newline',type:'str / char',optional:true,default:'"\\n"',defaultText:'"\\n"'},{name:'final_newline',type:'bool',optional:true,default:'true',defaultText:'true'}],'行の配列を書き込み、バイト数を返す。'),
    callable('io.file.remove','void',[{name:'path',type:'str / char'}],'通常のファイルを削除する。リンクは削除しない。'),
    ...['copy','move'].map(name=>callable('io.file.'+name,'void',[{name:'source',type:'str / char'},{name:'destination',type:'str / char'}],name==='copy'?'ファイルの内容をコピーする。既存の出力先は上書きしない。':'同じファイルシステム内で移動する。既存の出力先は上書きしない。')),
    callable('io.dir.current','str',[],'現在の作業ディレクトリを絶対パスで取得します。実行ファイルの場所とは異なります。'),
    callable('io.dir.change','void',[{name:'path',type:'str'}],'既存ディレクトリへ移動します。絶対・相対パスに対応。プロセス全体の相対パスの基準を変更します。'),
    callable('io.path.absolute','str',[{name:'path',type:'str'}],'現在の作業ディレクトリを基準に絶対パスを生成します。存在を要求せず、.. は保持します。constでは使用不可。'),
    ...['tell','size','modified_at'].map(name=>callable('io.file.'+name,name==='modified_at'?'quadruple':'int_64',[{name:'source',type:'io.File'}],name==='modified_at'?'最終更新日時をUNIX秒数で取得。':'論理位置または内容のバイト数を取得。位置を変更しません。')),
    callable('io.file.seek','int_64',[{name:'source',type:'io.File'},{name:'offset',type:'int_64'},{name:'origin',type:'io.file.SeekOrigin',optional:true,default:'io.file.SeekOrigin.begin',defaultText:'io.file.SeekOrigin.begin'}],'バイナリの先頭〜EOFへ移動し、位置を返します。currentは先読みを除いた論理位置。'),
    callable('io.file.try_open','bool',[{name:'path',type:'str'},{name:'destination',type:'io.File',ref:true},{name:'error',type:'io.Error',ref:true},{name:'mode',type:'str',optional:true,default:'"r"'}],'成功時trueとfile、失敗時falseとErrorを返します。出力先は未オープンが必要。falseではcaseへ移りません。'),
    callable('io.file.open', 'io.File', [{ name: 'path', type: 'str', placeholder: '"path.txt"' }, { name: 'mode', type: 'str', optional: true, default: '"r"' }], '通常ファイルを開きます。r/w/a はUTF-8、rb/wb/ab はバイナリ。w/wb は切り詰め、a/ab は追記。正常終了の全経路で明示的な close が必要です。'),
    callable('io.file.close', 'void', [{ name: 'source', type: 'io.File' }], '共有ハンドルを閉じます。二重 close と未オープンの close は許可されます。'),
    callable('io.file.is_open', 'bool', [{ name: 'source', type: 'io.File' }], 'ハンドルが開いているかを返します。'),
    callable('io.file.read', 'str', [{ name: 'source', type: 'io.File' }], '現在位置から EOF まで UTF-8 で読みます。改行・BOM・NUL を保持します。'),
    callable('io.file.read_line', 'bool', [{ name: 'source', type: 'io.File' }, { name: 'line', type: 'str', ref: true }], '改行を除いた1行を読みます。空行は true と空文字列、EOF は false で出力先を保持します。LF / CRLF / CR に対応します。'),
    callable('io.file.write', 'int_64', [{ name: 'destination', type: 'io.File' }, { name: 'value', type: 'value', placeholder: '"text"' }], 'print と同じ書式で書き込み、UTF-8のバイト数をint_64で返します。改行は自動追加しません。'),
    {...callable('io.file.read_bytes', 'uint_8', [{name:'source',type:'io.File'},{name:'count',type:'int_64'}], 'rbから最大countバイトを読み、実際に読んだ要素数の配列を返します。countは非負で必須。EOFは空配列。不足分を補完しないよう受け取り先はdata[]を推奨。'),rank:1},
    callable('io.file.write_bytes', 'int_64', [{name:'destination',type:'io.File'},{name:'data',type:'uint_8',rank:1}], 'wb/abへ全要素を1バイトずつ書き、バイト数を返します。dataは読み取り専用で観測しref不要。UTF-8・改行変換は行いません。'),
    callable('io.file.exists', 'bool', [{ name: 'path', type: 'str', placeholder: '"path.txt"' }], '通常ファイルの存在を確認します。相対パスは実行時の作業ディレクトリが基準です。')
];
const KEYWORD_COMPLETIONS = ['complex', 'complex_32', 'complex_64', 'complex_128', 'complex_256', 'int', 'int_8', 'int_16', 'int_32', 'int_64', 'int_128', 'uint', 'uint_8', 'uint_16', 'uint_32', 'uint_64', 'uint_128', 'half', 'quadruple', 'float', 'double', 'bool', 'str', 'char', 'io.File', 'void', 'auto', 'func', 'const', 'ref', 'view', 'return', 'pass', 'if', 'elif', 'else', 'for', 'while', 'break', 'continue', 'and', 'or', 'xor', 'band','bxor','bor','bnot', 'not', 'true', 'false', 'none', 'import', 'using', 'as', 'enum', 'match', 'case', 'async', 'await', 'with', 'try', 'finally', 'throw', 'model', 'interface', 'implements', 'public', 'private', 'extern'];
const TEXT_METHODS = [
    callable('contains','bool',[{name:'value',type:'str / char'}],'書記素境界で完全一致する部分を含むか。空検索はtrue。'),
    callable('starts_with','bool',[{name:'value',type:'str / char'}],'書記素境界で先頭から完全一致するか。'),
    callable('ends_with','bool',[{name:'value',type:'str / char'}],'書記素境界で末尾まで完全一致するか。'),
    callable('find','lib.Option(int_64)',[{name:'value',type:'str / char'}],'最初の一致の書記素番号を返す。未検出なら空のOption。'),
    callable('trim','str',[],'両端のUnicode 17 White_Spaceクラスタを除いた新しい文字列。'),
    {...callable('split','str',[{name:'separator',type:'str / char'}],'完全一致で分割し、空要素を保持。空区切りはエラー。'),rank:1},
    callable('replace','str',[{name:'old',type:'str / char'},{name:'new',type:'str / char'}],'元の文字列の重ならない一致を全置換。空oldはエラー。')
].map(method=>({...method,readonly:true}));
const properties = {
    cancel: {...callable('cancel','bool',[],'キャンセルを要求する。最初の有効な要求ならtrue。'),readonly:true},
    real: { name:'real',kind:'property',type:'float',readonly:true,documentation:'複素数の実部。読み取り専用です。' },
    imag: { name:'imag',kind:'property',type:'float',readonly:true,documentation:'複素数の虚部。読み取り専用です。' },
    length: { name: 'length', kind: 'property', type: 'int_64', documentation: '配列の要素数、または文字列のUnicode拡張書記素クラスタの数。読み取り専用です。' },
    addr: { name: 'addr', kind: 'property', type: 'address', documentation: '変数の場所。ref 変数の場合は現在参照している場所です。' },
    value: { name: 'value', kind: 'property', documentation: '変数の値。ref 変数では参照先の値です。' },
    append: callable('append', 'void', [{ name: 'value', optional: true }], '要素を追加します。append() は型ごとの初期値を1個追加します。配列上限と参照中の変更を検査します。'),
    remove_at: callable('remove_at', 'void', [{ name: 'index', type: 'int_64' }], '指定した位置の要素を削除します。'),
    clear: callable('clear', 'void', [], '配列を空にします。')
};
const wide = name => ({ name, type: 'str', encoding: 'utf16' });
const windowType = dll => ({
    kind: 'type', name: 'HWND', path: dll + '.HWND', builtin: true,
    documentation: 'Windowsのウィンドウハンドル。初期値はnone。'
});
const windowTest = (name, documentation) =>
    callable('user32.' + name, 'bool', [{ name: 'window', type: 'HWND' }], documentation);
const messageConstants = (type, entries) => Object.entries(entries).map(([name, value]) => ({
    kind: 'constant', name, path: 'user32.' + name, type, rank: 0, builtin: true, readonly: true,
    documentation: type === 'uint' ? `MessageBoxWの表示指定（${value}）` : `MessageBoxWの戻り値（${value}）`
}));
const DLL_SIGNATURES = {
    'kernel32.dll': [
        windowType('kernel32'),
        callable('kernel32.GetConsoleWindow', 'HWND', [], '現在のコンソールのハンドルを返す。'),
        callable('kernel32.GetFileAttributesW', 'uint', [wide('path')], 'ファイル属性を取得する。失敗時は0xffffffffを返す。'),
        callable('kernel32.SetCurrentDirectoryW', 'int', [wide('path')], '作業ディレクトリを変更する。'),
        callable('kernel32.SetConsoleTitleW', 'int', [wide('title')], 'コンソールのタイトルを設定する。'),
        callable('kernel32.DeleteFileW', 'int', [wide('path')], 'ファイルを削除する。'),
        callable('kernel32.RemoveDirectoryW', 'int', [wide('path')], '空のディレクトリを削除する。'),
        callable('kernel32.CopyFileW', 'int', [wide('source'), wide('destination'), {name:'failIfExists', type:'int'}], 'ファイルをコピーする。'),
        callable('kernel32.MoveFileW', 'int', [wide('source'), wide('destination')], 'ファイルを移動する。'),
        callable('kernel32.OutputDebugStringW', 'void', [wide('text')], 'デバッガーに文字列を送る。'),
        callable('kernel32.lstrlenW', 'int', [wide('text')], 'UTF-16コード単位数を返す。')
    ],
    'user32.dll': [
        windowType('user32'),
        callable('user32.GetForegroundWindow', 'HWND', [], '前面のウィンドウを取得する。'),
        callable('user32.GetActiveWindow', 'HWND', [], '呼び出したスレッドのアクティブなウィンドウを取得する。'),
        callable('user32.GetDesktopWindow', 'HWND', [], 'デスクトップのウィンドウを取得する。'),
        windowTest('IsWindow', 'ウィンドウが存在するかを返す。'),
        windowTest('IsWindowVisible', 'ウィンドウに表示属性があるかを返す。'),
        windowTest('IsWindowEnabled', 'ウィンドウへの入力が有効かを返す。'),
        callable('user32.MessageBoxW', 'int', [
            { name: 'owner', type: 'HWND' }, wide('text'), wide('caption'), { name: 'type', type: 'uint' }
        ], 'メッセージを表示し、選択したボタンのIDを返す。所有者を指定しない場合はnoneを渡す。'),
        ...messageConstants('uint', { MB_OK: 0, MB_OKCANCEL: 1, MB_YESNOCANCEL: 3, MB_YESNO: 4,
            MB_ICONERROR: 16, MB_ICONWARNING: 48, MB_ICONINFORMATION: 64 }),
        ...messageConstants('int', { IDOK: 1, IDCANCEL: 2, IDYES: 6, IDNO: 7 }),
        callable('user32.GetDoubleClickTime', 'uint', [], 'ダブルクリックの判定間隔をミリ秒で返す。'),
        callable('user32.GetSystemMetrics', 'int', [{ name: 'index', type: 'int' }], '指定したシステム情報を返す。')
    ]
};
module.exports = { CONTROL_MEMBERS, IMAGE_MEMBERS, CANVAS_MEMBERS, WINDOW_MEMBERS, STANDARD, DLL_SIGNATURES, KEYWORD_COMPLETIONS, properties, TEXT_METHODS };
