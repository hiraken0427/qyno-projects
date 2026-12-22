# QYNO 0.39.9

著作権およびライセンスに関する情報は、本ファイルの末尾に記載している。

[概要](#概要)

[ビルド手順](#ビルド手順)

[ソース構成](#ソース構成)

[新機能](#新機能)

[使用方法](#使用方法)

[言語仕様](#言語仕様)

[標準モジュール](#標準モジュール)

[開発状況](#開発状況)

[ライセンス情報](#ライセンス情報)

## 概要

QYNOは、静的型付けのコンパイル言語である。UTF-8で記述したソースコードから、Linux x64およびWindows x64の実行ファイルを生成する。

コンパイラはC言語で実装している。拡張子は.qyである。数式に近い範囲指定や型推論を備え、整数、小数、複素数、配列を扱うことができる。

## ビルド手順

ビルドにはGCC、Make、Python 3が必要である。GCCの128bit数値拡張を使用している。既定ではコンパイラ本体に-O2を適用してビルドする。

Linux x64では、ソースコードを取得したディレクトリで次のコマンドを実行する。

```sh
make
```

生成されるコンパイラはbin/qycである。Windowsではbin/qyc.exeとなる。中間生成物はbuildに置く。タスク実行基盤や非同期ファイルのワーカーを変更した場合は、Linux x64でmake async-blobを実行してgenerated内の同梱ヘッダーを更新する。make async-file-blobでも同じヘッダーを更新できる。再生成にはGCC、binutils、Python 3を使用する。数値や文字の実行時処理を変更した場合は、make wide-blobで同梱ヘッダーを更新する。ウィンドウの実行時処理を変更した場合はmake gui-blobで更新する。グラフの描画処理を変更した場合はmake plot-blobで更新する。ビルド時の生成物は次のコマンドで削除できる。

```sh
make clean
```

Node.jsがある環境ではmake check-languageでコンパイラと拡張機能の登録内容を照合できる。

## ソース構成

コンパイラの実装はsrcに置いている。coreは起動処理、syntaxは字句解析と構文解析、analysisは型検査、optimizerは最適化、backendはコード生成を担当する。個別機能の型検査と実行時処理はfeatures内にまとめている。

同梱するQYNOのソースはlibに置き、ビルド時にコンパイラに組み込む。modulesはモジュールの登録と名前解決、i18nは英日表示、utilsは共通処理である。共有ヘッダーはinclude、生成済みのコードとデータはgenerated、Visual Studio Code拡張機能はvscodeに置く。binとbuildはビルド時に作成する。

## 新機能

### 0.39シリーズ：言語仕様・標準ライブラリ整理アップデート

0.39.9: コンパイラとVS Code拡張機能の語彙、補完、診断を整理した。

0.39.8: 同梱ライブラリの一部をQYNOのソースファイルに分離した。

0.39.7: withで開いたファイルはブロックを抜ける際に閉じる。

0.39.6: 要素数は.length、整数部の桁数はmath.digitsで取得する。変数の値は直接参照する。

0.39.5: 例外処理はtry、計算結果を確定する範囲はtransactionで指定する。

0.39.4: エラーの型をError、分類をErrorCodeに統一した。発生元はdomainで識別する。

0.39.3: 統計、線形代数、フーリエ変換、乱数、データ形式の各機能を独立したモジュールに移した。

0.39.2: io、math、lib以外の同梱モジュールは使用するファイルでimportする。

0.39.1: ファイルのハンドル型をio.Fileに変更した。ファイル操作はio.fileを使用する。

0.39.0: 基本型名を宣言名に使用できないようにした。型変換や修飾された関数名は従来通り使用できる。

### 0.38シリーズ：デスクトップアプリケーション開発アップデート

Windows向けのダイアログ、入力欄、ボタン、表、レイアウトとグラフ描画を追加した。ウィンドウの配色、アイコンや表示状態も指定できる。

## 使用方法

### Windows へのインストール

安定版のセットアップは現在のユーザーにインストールする。既定の場所は `%APPDATA%\qyc` である。PATH への追加は初めから選択されている。不要な場合はインストール時にチェックを外す。インストール後にターミナルを開き直すと `qyc` を使用できる。

Visual Studio Code がある場合は .qy の関連付けと拡張機能の導入も選択されている。既に別のアプリが設定されている場合はその設定を維持する。.qy を開いてもプログラムは実行されない。

### Linux へのインストール

Linux x64では、安定版の.runを一般ユーザーで実行する。Python 3とOpenSSL 3が必要である。

```sh
chmod u+x QYNO-0.39.9-linux-x64-setup.run
./QYNO-0.39.9-linux-x64-setup.run --jp
```

既定では `~/.local/share/qyc` にインストールし、`~/.local/bin` にqycへのリンクを作る。XDG_DATA_HOMEが設定されている場合はその下のqycを使用する。導入後はターミナルを開き直す。

自動更新は初期状態では無効である。インストール先の `qyc-setup auto-update on` でsystemdのユーザータイマーを有効にすると、毎日安定版を確認して更新する。停止には `auto-update off`、状態の確認には `status`、削除には `uninstall` を使用する。直前の版に戻すと自動更新は一時停止する。

### コンパイラの更新

ポータブル版はGitHub Releasesから使用するOSのZIPを取得し、専用のディレクトリに展開する。ZIPに含まれるmanifest.jsonとmanifest.sigはqycと同じ場所に置く。通常の make で生成した開発用ビルドは自己更新を行わない。

~~~sh
qyc --check-update
qyc --update
qyc --rollback
~~~

0.37.15から、安定版の実行ファイルと署名、マニフェストの単体配布を終了した。0.36.11からは `qyc --update` で更新できる。ZIPからの更新に対応していない版では、インストーラーかポータブル版を使用する。

更新先は安定版である。開発版を指定する場合は確認時と更新時に --dev を付ける。署名対応版は端末でのコンパイル成功後に安定版を確認する。確認は通常6時間ごとで、同じ版の通知は24時間に1回である。QYNO_NO_UPDATE_CHECK=1 を設定すると自動確認を停止する。更新対象は qyc 本体のみである。Windows では qyc の終了後に置換を行う。直前の版に戻す場合は --rollback を使用する。復旧用のファイルは .qyc-update に保存される。

### コンパイルと実行

次のコードをmain.qyとして保存する。この例の字下げにはタブを使用する。

```text
using io

int main(void);
	print("Hello, World!")
	return 0
```

コンパイルして実行する。

```sh
./bin/qyc main.qy -o main
./main
```

Windows向けの実行ファイルは、出力先を指定して生成する。

```sh
./bin/qyc main.qy --target windows -o main.exe
```

出力先は--targetで指定する。指定しない場合は、コンパイラを実行しているOSに合わせる。-Sはアセンブリの出力、-Iはモジュールの探索先の追加に使用する。--helpで使い方を確認できる。

`qyc main.qy --check --diagnostics=json --quiet` で診断を標準エラー出力に1件ずつ出力する。範囲はファイル先頭からのUTF-8バイト数で表し、終端を含まない。警告だけの場合は終了コードが0となる。

表示は英語を既定とする。--jpまたは--japaneseを付けると、ヘルプ、診断、完了メッセージを日本語で表示する。--JPなどの大文字も使用できる。実行時エラーの言語はコンパイル時の指定に従う。--versionの英語表示は従来と同じである。

```sh
./bin/qyc main.qy --japanese
./bin/qyc --help --jp
```

エラーにはファイルの絶対パス、行と列、該当するソースと下線を表示する。コンパイラの診断は端末で自動的に着色する。--color=neverまたは環境変数NO_COLORで色を無効にできる。--color=alwaysは出力先によらず着色する。--quietはコンパイル完了の表示を省く。ツールからの利用には、位置情報を1行で出力する--diagnostics=plainを用いる。

Visual Studio Code用の拡張機能は[vscode](vscode/README.md)に置いている。ソースコードと現行バージョンのVSIXを含む。

mainで実行時引数を受け取る場合は、str配列を宣言する。実行ファイル名は引数に含まれない。

```text
int main(str[] args);
	for(0 <= i < args.length, i++);
		io.print(args[i])
	return 0
```

## 言語仕様

関数や制御文の本体は、ヘッダー末尾のセミコロンと字下げで記述する。空行、コメントだけの行、角括弧や波括弧の中の継続行は字下げの判定に含めない。条件分岐にはif、繰り返しにはforとwhileを使用する。

```text
int main(void);
	int[] values = [0, 1, 2, 3]
	for(values.length > i >= 0, i--);
		io.print(values[i])
	return 0
```

整数は8bitから128bitまでを扱い、intは32bitである。符号なし整数にはuint、uint_8、uint_16、uint_64、uint_128を使用する。小数はhalf、float、double、quadrupleに対応する。複素数はcomplex_32、complex_64、complex_128、complex_256の4種類である。complexはcomplex_128と同じ型である。虚数単位には `math.i` を使う。

charはUnicodeの1書記素、strは書記素の列である。boolは真偽値、voidは()だけを値に持つ型である。これらの型は配列でも使用できる。

autoは初期値から型を推論し、宣言後の型は固定される。旧版で `count = 3` と宣言していた箇所は `auto count = 3` と書く。宣言済みの変数への代入は `count = 4` と書く。tryで新しい変数を宣言する場合も `try(auto value = 式);` のように書く。

関数の引数や戻り値の型は省略できる。constは定数、refは参照渡しに使用する。

modelではフィールドとメソッドを定義する。生成時の値は型名を繰り返さず、Point p = {x=3.0, y=4.0}のように記述できる。publicとprivateで公開範囲を指定し、constメソッドではフィールドを変更できない。共通の操作はinterfaceで定義できる。

enumはmodelから独立した列挙型である。列挙値による分岐にはmatchを使用する。

importでモジュールを読み込み、usingで名前の省略や別名を指定する。探索先はエントリファイルのディレクトリを起点とし、-Iで追加できる。

```text
import geometry.circle
using geometry.circle as circle
```

`import geometry.circle of area` と書くと、呼び出し元では公開関数 `geometry.circle.area` を参照できる。`using geometry.circle.area` を加えると `area` と呼べる。モジュール全体をusingする場合は、全体をimportする。

モジュールや関数、型に別名を指定できる。`using lib as l` と書くと、`l.size` などの関数と `l.Map`、`l.Set`、`l.Option`、`l.Result` を使用できる。

Windows x64では、DLLも同じ構文でインポートできる。`GetDoubleClickTime` と `GetSystemMetrics` の型情報はコンパイラに同梱している。

```text
import user32.dll of GetDoubleClickTime
using user32.GetDoubleClickTime

int main(void);
	io.print(GetDoubleClickTime())
	return 0
```

user32.dllのMessageBoxWは、選択したボタンのIDを返す。所有者を指定しない場合は第1引数にnoneを渡す。

```text
import user32.dll
using user32

int main(void);
	int result = MessageBoxW(
		none,
		"保存しますか？",
		"確認",
		MB_YESNO bor MB_ICONINFORMATION
	)
	if(result == IDYES);
		io.print("はい")
	elif(result == IDNO);
		io.print("いいえ")
	else;
		io.print("ダイアログを表示できませんでした")
	return 0
```

GetForegroundWindow、GetActiveWindow、GetDesktopWindowとkernel32.dllのGetConsoleWindowはHWNDを返す。初期値はnoneである。取得したハンドルの解放は不要である。IsWindow、IsWindowVisible、IsWindowEnabledはboolを返す。

自作DLLでは `import sample.dll of Add` と書き、`extern int sample.Add(int a, int b)` で型を宣言する。externにasyncは指定できない。DLLの引数と戻り値には8～64bitの整数、float、doubleを使用できる。戻り値にはvoidも使用できる。DLLは最初の呼び出し時に、Windowsのシステムディレクトリ、実行ファイルのディレクトリの順で探す。読み込み失敗と公開関数の未検出は `try`・`case` で捕捉できる。

文字列引数は `str` または `str(utf8)` でUTF-8、`str(utf16)` でUTF-16LEとして渡す。DLL側では呼び出し中に限り、終端にNULを付けた文字列を読み取れる。

```text
import sample.dll
extern int sample.ByteLength(str text)
extern int sample.WideLength(str(utf16) text)
```

kernel32.dllのGetFileAttributesW、SetCurrentDirectoryW、SetConsoleTitleW、DeleteFileW、RemoveDirectoryW、CopyFileW、MoveFileW、OutputDebugStringW、lstrlenWは型情報を同梱している。

```text
import kernel32.dll of lstrlenW
using kernel32.lstrlenW

int main(void);
	str text = "A🍎あ"
	io.print(text.length) // 3
	io.print(lstrlenW(text)) // 4
	return 0
```

文字列中にNULがあれば `ErrorCode.dll_invalid_string`、変換に失敗すれば `ErrorCode.dll_encoding_failed` が発生する。

boolの論理演算にはand、or、xor、notを使用する。整数のビット演算にはband、bor、bxor、bnotを使用する。ビット演算は比較より先に行う。シフトには<<と>>を使用する。整数は2進数、8進数、10進数、16進数で記述でき、接頭辞は0b、0o、0d、0xである。接頭辞を省略した場合は10進数となる。

配列の一要素を指定する添字には負の数も使用できる。`values[-1]` は末尾を指す。

### 配列の切り出し

`values[1 <= i < 4]` は添字1から3までをコピーする。降順では `values[6 >= i > 2]` のように書く。

```text
int main(void);
	int[] values = [10, 20, 30, 40, 50, 60, 70, 80]
	auto part = values[6 >= i > 2]
	io.print(part) // [70, 60, 50, 40]
	io.print(values[1 <= i < 4, i += 2]) // [20, 40]
	return 0
```

開始側を `<` または `>` にすると、開始値を刻み幅ぶん進めてから読む。刻みを省略すると1ずつ進む。`i += 2` と `i -= 2` は `for` と切り出しの両方で使える。範囲の中央には既存の変数と重ならない名前を付ける。添字を使わない場合は `values[0 <= _ < 8, _ += 2]` のように書く。境界と刻みは整数とし、`int_64` や `int_128` も使用できる。

切り出しの両端は一度ずつ評価する。結果は可変長配列であり、多次元配列では外側の要素を選ぶ。選ばれる添字が範囲外なら `ErrorCode.index_out_of_range` が発生する。

## 標準モジュール

### グラフ

標準モジュール `plot` は配列、関数、表の列を描画する。`plot.show` はWindows x64で使用する。`plot.save` はWindowsとLinuxで使用できる。LinuxでPNGを保存するにはPangoとCairoが必要である。

```qyno
import plot

int main(void);
	double[] x = lib.linspace(0 <= t <= math.tau, 500)
	plot.line(x, math.sin(x))
	plot.save("sin.svg")
	return 0
```

`plot.figure` で図を作り、`select` でパネルを指定する。`canvas.plot` で既存のウィンドウに表示できる。

```qyno
import plot

int main(void);
	auto g = plot.figure(rows=1, cols=2)
	g.line(func(x) = x^2, -2 <= x <= 2)
	g.select(0, 1)
	g.hist([1, 1, 2, 3, 4], bins=4)
	g.save("result.png", width=960, height=400)
	return 0
```

### SQLite

SQLiteを使用するプログラムには、実行先にSQLite 3.37.0以降が必要である。Linuxではlibsqlite3.so.0、Windowsではシステムのwinsqlite3.dllを使用する。

```qyno
import sqlite

int main(void);
	with sqlite.memory() as db;
		db.execute("CREATE TABLE readings(value REAL)")
		with db.transaction() as tx;
			tx.execute("INSERT INTO readings VALUES (?)", 15.5)
			tx.commit()
		auto result = db.query("SELECT value FROM readings")
		io.print(result.rows[0].get("value", type=double))
	return 0
```

ファイルに保存する場合は `sqlite.open("sample.db")` を使う。SQLに渡す値は `?` の順に指定する。`commit()` を呼ばずにトランザクションを抜けると、その中の変更は破棄される。

### 日時とデータの保存

`time.parse_datetime` で日時を読み取り、`time.add` で期間を加える。`time.between` は二つの日時の差を `time.Duration` で返す。

配列やmodelは `binary` で型の情報を含めて保存できる。圧縮して保存する場合は `gzip` を併用する。

```qyno
import gzip, binary

int main(void);
	int[] values = [10, 20, 30]
	gzip.write("values.qyb.gz", binary.encode(values))
	auto bytes = gzip.read("values.qyb.gz", max_bytes=1048576)
	io.print(binary.decode(bytes, type=int[]))
	return 0
```

### 通信とデータ変換

TCPで接続するには `auto stream = net.tcp.connect("127.0.0.1", 9000)` と書く。待ち受けには `auto server = net.tcp.listen(9000)`、接続の取得には `auto stream = server.accept()` を使う。既定では同じ端末からの接続だけを受け付ける。接続と待ち受けは変数を宣言したブロックを抜けると閉じる。途中で閉じる場合は `close()` を使う。

`stream.write_line("READ")` は末尾に改行を付ける。`stream.read_line()` は UTF-8 の1行を返す。空行は空文字列、行頭での正常な切断は空の Option になる。バイト列の読み書きには `read`、`read_exact`、`write` を使う。

`net.hostname()` はホスト名、`net.addresses()` はローカルアドレスの配列を返す。`net.resolve("localhost", family=net.Family.ipv4)` のようにアドレスの種類を指定できる。

`net.http` の呼び出しは同期処理である。タイムアウトは秒単位で指定する。HTTP のステータスは応答から取得し、接続失敗は `try` で処理する。リダイレクトの既定値は 0 回である。GET と HEAD で回数を指定した場合は同一オリジンへの転送に限り追従する。

```qyno
import net

model Summary;
	double mean
	int count

int main(str[] args);
	Summary data = {mean=22.5, count=4}
	try();
		auto response = net.http.post(args[0], json=data, timeout=5.0)
		io.print(response.status, response.body)
	case() as error;
		io.print(error.message)
	return 0
```

`response.bytes` は受信したバイト列である。`response.body` は UTF-8 として読み取る。文字コードを指定する場合は `io.decode(response.bytes, "utf-16le")` のように記述する。`json.parse(response.body, type=Summary)` は JSON から指定した型の値を作る。

ファイルを受信するには `net.http.download(url, path)` を使用する。ステータスが 200 の場合に限り、受信を終えた一時ファイルを指定先に移動する。既存のファイルを置き換えるには `overwrite=true` を指定する。`net.http.upload(url, path)` はファイル本体を POST で送信する。送信中はファイルを変更しないこと。通信が途切れた場合でも相手にデータが届いていることがある。

Linux x64 で名前解決や通信を含む実行ファイルは glibc を使用する。HTTP 通信には TLS と非同期 DNS に対応した libcurl.so.4 が必要である。Windows x64 では Winsock と WinHTTP を使用する。通信処理を変更した場合は Linux x64 で libcurl の開発用ヘッダーを用意し、`make net-blob` で通信と非同期処理の同梱ヘッダーを更新する。

io、math、libはimportなしで使用できる。その他のモジュールはファイルごとにimportする。名前を省略する場合はusingが必要である。using ioを記述した場合はprintとinputを使用でき、記述しない場合はio.printとio.inputを使用する。

統計は `stats`、線形代数は `linalg`、フーリエ変換は `fft`、乱数は `random` にまとめている。例えば `import stats of mean` と `using stats.mean as average` を記述すると `average(values)` で平均を求められる。

表の読み書きには `csv`、`tsv`、`dsv` を使用する。JSON、バイナリ、圧縮、SQLiteはそれぞれ `json`、`binary`、`gzip`、`sqlite` である。表の型は `io.Table` である。

UDP は `net.udp.bind()` で開く。`send_to` で送信し、`receive` で送信元とバイト列を取得する。WebSocket は `net.ws.connect(url)` で接続する。端末内で HTTP の要求を受けるには `net.http.listen()` を使用する。

非同期関数は呼び出した時点で実行を開始する。`await` で完了を待ち、結果を受け取る。`with task.group();` の範囲を抜けるときは子タスクの終了を待つ。子の失敗を受け取らなかった場合は `ErrorCode.group_failed` となる。

`task.all` は結果を指定順に並べる。`task.first` は最初に成功した結果を選び、残りのタスクにキャンセルを要求する。どちらも全件の終了処理が済んでから結果を返す。

```text
import task

async int work(int n);
	await task.yield()
	return n * 2

async int main(void);
	int result = await task.first(work(3), work(4))
	io.print(result)
	return 0
```

名前付き非同期関数は `func async int(int)` のように型を指定して渡せる。同期関数は引数で受け取ったタスクの状態確認とキャンセルができる。`const async` メソッドは呼び出した時点のインスタンスを読み取る。モデルで `value` フィールドを宣言した場合は `.value` がそのフィールドを指す。

通信の非同期処理には `net.http.get_async` や `net.resolve_async` を使う。ソケットの操作は `await stream.read_line_async()` のように直接待機する。`async main` では通信を待ちながらウィンドウを更新できる。

### gui

Windows x64ではimport guiでGUIを使用できる。

Windows x64で使用する。部品はイベントの受付を始める前に作成する。ボタンを押したときに呼び出す関数はon_clickに指定する。

```qyno
import gui

int main(void);
	auto window = gui.open("QYNO", 480, 240)
	auto button = window.button("挨拶")
	button.on_click = func() = gui.message("Hello, World!")
	window.run()
	return 0
```

入力欄の値を使う場合はイベントの発生元をidで判別する。ファイルの選択を取り消した場合、gui.open_fileの戻り値のhas_valueはfalseとなる。

```qyno
import csv

import gui

int main(void);
	auto window = gui.open("CSV", 800, 480)
	auto open_csv = window.button("開く")
	auto grid = window.table(grow=1)
	for(event in window);
		if(event.kind == gui.EventKind.close_requested);
			break
		if(event.kind == gui.EventKind.clicked and event.source_id == open_csv.id);
			auto path = gui.open_file(filter="*.csv")
			if(path.has_value);
				grid.data = csv.read(path.value)
	return 0
```

ウィンドウを表示して終了要求を待つ場合はwindow.run()を使用する。

```qyno
import gui

int main(void);
	auto window = gui.open("QYNO")
	window.run()
	return 0
```

ウィンドウと画像は宣言したブロックを抜けるときに、宣言と逆の順に解放する。returnやエラーで抜けた場合も同様である。withで使用範囲を指定することもできる。

終了前の確認やキー入力を個別に処理する場合はイベントを走査する。

```text
import gui

int main(void);
	with gui.open("QYNO", 800, 600) as window;
		for(event in window);
			match(event.kind);
				case(key_down);
					if(event.key == escape);
						break
				case(text_input);
					window.set_title(event.text)
				case(mouse_down);
					if(event.button == left);
						window.set_title("座標 ({event.x}, {event.y})")
				case(close_requested);
					break
				else;
					pass
	return 0
```

幅と高さは枠を除いた領域のサイズである。省略時は800×600となる。forはイベントが届くまで待機する。表示時にはopened、サイズ変更時にはresized、閉じる操作ではclose_requestedを受け取る。

キーの押下と解放はkey_downとkey_upで受け取る。長押しによる繰り返しではevent.repeatがtrueになる。text_inputのevent.textは確定した文字列である。

マウスの移動はmouse_move、ボタンの押下と解放はmouse_downとmouse_upで受け取る。座標の原点は描画領域の左上である。mouse_wheelではevent.wheel_xは右、event.wheel_yは上が正である。

window.is_key_down(gui.Key.w)とwindow.is_mouse_down(gui.MouseButton.left)で押下状態を取得できる。window.focusedはフォーカスの有無を返す。

matchで一部のイベントだけを扱う場合、末尾にelseを記述する。処理が不要な場合はpassを使う。

breakでforを抜け、withを抜けたときにウィンドウを破棄する。returnや実行時エラーでwithを抜けた場合も同様である。window.handleはMessageBoxWの第1引数に使用できる。

gui.openのscaleで表示方法を指定する。dynamicが既定である。ほかの3種類では、ウィンドウを開いたときに指定した幅と高さを描画に使う。

| scale | サイズ変更時の動作 |
| --- | --- |
| dynamic | 描画領域をウィンドウに合わせる。最後に描いた画像は左上を起点に等倍で表示する |
| fit | 縦横比を保ち、全体が収まる大きさで中央に表示する |
| stretch | 幅と高さをそれぞれウィンドウに合わせる |
| integer | 全体が収まる最大の整数倍で中央に表示する。等倍で収まらない場合はfitと同様に縮小する |

window.widthとwindow.heightは描画に使う幅と高さである。実際の表示領域の大きさはwindow.client_widthとwindow.client_height、表示倍率はwindow.scale_xとwindow.scale_yで取得する。

マウス座標は描画と同じ単位で取得する。fitとintegerで生じる黒い余白ではwindow.mouse_insideがfalseになる。余白でもマウスイベントは届く。

fullscreen=trueを指定すると全画面で開く。表示中はwindow.fullscreenに代入して切り替える。解除すると元の位置と大きさに戻る。以下の例ではF11で表示を切り替え、クリックした位置をタイトルに表示する。

```qyno
import gui

int main(void);
	auto window = gui.open("QYNO", 800, 420, scale=fit)
	for(event in window);
		if(event.kind == close_requested);
			break
		if(event.kind == key_down and event.key == f11 and !event.repeat);
			window.fullscreen = !window.fullscreen
		if(event.kind == mouse_down and window.mouse_inside);
			window.set_title("QYNO  {event.x}, {event.y}")
		if(event.kind == opened);
			with window.draw(0xF0F4FA) as canvas;
				canvas.circle(400, 210, 60, 0x3478BF, fill=true)
	return 0
```

同期関数とasync mainで使用できる。同時に開けるウィンドウは1つである。コンソールを表示しない場合は次のようにコンパイルする。

```sh
qyc main.qy --target windows --gui
```

#### 図形と文字の描画

window.drawで描画を開始する。ブロックの末尾まで実行すると画面が切り替わる。

```qyno
import gui

int main(void);
	with gui.open("QYNO", 480, 320) as window;
		with window.draw(0xF8FAFC) as canvas;
			canvas.line(40, 260, 440, 260, 0x334155)
			canvas.rect(80, 100, 120, 160, 0x2563EB, fill=true)
			canvas.circle(320, 180, 80, 0xEA580C, fill=true)
			canvas.text(40, 24, "QYNO", size=24)

		for(event in window);
			if(event.kind == close_requested);
				break
	return 0
```

背景色の既定値は白、描画色は黒である。色は赤、緑、青の順に各8bitで指定する。座標はマウスと同じく左上を原点とする。rectの位置は矩形の左上、circleの位置は円の中心である。

fill=trueで図形を塗りつぶす。線の太さはthickness、文字の高さはsizeで指定する。描画領域の幅と高さはcanvas.widthとcanvas.heightで取得できる。

画面を更新する場合はイベントに応じて再びwindow.drawを使用する。途中でブロックを抜けた場合は直前の画像が残る。

#### PNG画像

window.load_imageでPNG画像を読み込む。相対パスの起点は実行時の作業ディレクトリである。読み込んだ画像は繰り返し描画できる。

```qyno
import gui

int main(void);
	gui.Window window = gui.open("QYNO", 480, 320)
	gui.Image logo = window.load_image("QYNO.png")
	with window.draw() as canvas;
		canvas.image(16, 16, logo, width=64, height=64)
		canvas.text(96, 36, "QYNO")
	window.run()
	return 0
```

canvas.imageの座標は左上を示す。幅と高さを省略すると元の大きさで描画する。拡大と縮小には最近傍法を使用する。画像の透明度は描画に反映される。

embed=trueを指定すると、ビルド時にPNG画像を実行ファイルへ埋め込む。相対パスの起点はload_imageを記述したソースファイルのディレクトリである。画像の変更は再ビルドで反映される。

以下では256×256のQYNO.pngをソースファイルと同じ場所に置く。左から順に元の画像、左右反転した画像、中央の128×128を時計回りに90度回転した画像を描く。

```qyno
import gui

int main(void);
	auto window = gui.open("QYNO", 480, 200)
	auto logo = window.load_image("QYNO.png", embed=true)
	with window.draw() as canvas;
		canvas.image(16, 32, logo, 128, 128)
		canvas.image(176, 32, logo, 128, 128, flip_x=true)
		canvas.image(336, 32, logo.region(64, 64, 128, 128), rotate=90)
	window.run()
	return 0
```

regionはcanvas.imageの第3引数に直接記述する。左上の座標、幅、高さの順で指定する。flip_xで左右、flip_yで上下を反転し、rotateで90度単位の回転を行う。描画先の幅と高さは回転後の寸法である。

frameで画像を等分し、左上から横方向に0から番号を振る。次の例では左側に元画像を表示し、右側には4列2行に分けた画像を毎秒4コマずつ表示する。

```qyno
import gui

int main(void);
	auto window = gui.open("QYNO", 512, 256, fps=60)
	auto sheet = window.load_image("QYNO.png", embed=true)

	for(frame in window.frames());
		if(window.is_key_pressed(escape));
			break
		int i = int(frame.elapsed * 4.0) % 8

		with window.draw() as canvas;
			canvas.image(0, 0, sheet)
			canvas.image(320, 0, sheet.frame(i, columns=4, rows=2), 128, 256)

	return 0
```

#### フレーム更新

gui.openでfpsを指定すると、入力がない間もframeを受け取る。1から1000までの整数で1秒あたりの更新回数を指定する。0または省略時はframeを受け取らない。window.fpsは指定した値を返す。

event.deltaは前回のframeからの経過秒数である。最初のframeと、最小化から復帰した直後や終了を取り消した直後のframeでは0.0となる。frame以外のイベントでも0.0である。

frame.elapsedは最初のフレームからの経過秒数、frame.indexは0から始まるフレーム番号である。frame.fpsは実測値で、1秒以上の計測区間ごとに更新する。計測中の初期値は0.0である。

is_key_pressedはキーを押したとき、is_key_releasedは離したときにtrueを返す。マウスではis_mouse_pressedとis_mouse_releasedを使う。前回のフレームから今回までに押して離した場合は両方がtrueになる。キーの自動リピートは押下に含めない。

window.mouse_xとwindow.mouse_yは描画領域の左上を原点とする。window.mouse_insideはポインターが領域内にあるかを返す。window.wheel_xとwindow.wheel_yはフレーム内のホイール移動量である。

最小化中は更新を休止する。描画が遅れた場合は、遅れた分をまとめて1回のframeで受け取る。

フレームごとに処理する場合はwindow.frames()を使用する。正のfpsを指定しておく。終了要求を受け取るとループを抜ける。

```qyno
import gui

int main(void);
	auto window = gui.open("QYNO", fps=60)
	for(frame in window.frames());
		io.print(frame.delta)
	return 0
```

従来のイベントをすべてmatchに列挙していた場合は、case frameまたはelseを追加する。

### Map

`lib.Map(str, int) counts` で空のMapを作る。キーには文字列、文字、整数、真偽値、列挙型を使用できる。

```text
int main(void);
	str[] words = ["apple", "pear", "apple"]
	lib.Map(str, int) counts
	for(word in words);
		counts[word] = counts.get(word, 0) + 1
	for(word in counts.keys());
		io.print("{word}: {counts[word]}")
	return 0
```

`counts[key] = value` で追加または更新する。`counts[key]` で未登録のキーを読むと `ErrorCode.key_not_found` が発生する。`get(key, fallback)` は未登録の場合に第2引数を返す。どちらの引数も一度ずつ評価する。`contains(key)` はキーの有無、`remove(key)` は削除できたかどうかを返す。`counts.length` は登録件数を返す。

`keys()` は登録順のキーを配列として返す。値を更新しても順序は変わらない。削除したキーを登録し直すと末尾に入る。Mapの代入や値渡しではコピーを作り、`ref` ではMap全体を渡す。配列やmodelの値を読み出して変更した場合は、キーへ代入し直して反映する。fileやタスクなど、所有権の追跡が必要な値は格納できない。

`transaction(commit=false)` またはトランザクション内でエラーが発生したときは、キーの登録順と値が元に戻る。

### Option

文字列の `contains(value)` は見つかったかをboolで返す。`find(value)` は最初に一致した書記素番号を `lib.Option(int_64)` で返す。未検出の場合は `has_value` がfalseとなる。

`lib.find(values, predicate)` は、配列を先頭から調べて条件に合う最初の要素をOptionで返す。条件関数は要素を値渡しで受け取り、boolを返す。該当する要素がなければ空のOptionとなる。

`lib.Option(T)` は、型Tの値が入っているかどうかを表す。宣言時の初期値は空である。`lib.some(value)` は指定した値を保持する。`0`、`false`、空文字列、空配列も値として保持できる。

`has_value` で有無を調べ、`value` で値を取り出す。空のOptionから `value` を読むと `ErrorCode.empty_option` が発生する。`value_or(fallback)` は空の場合に既定値を返す。引数は値の有無にかかわらず1回評価する。

`map.get(key)` はキーを検索し、未登録なら空のOptionを返す。従来の `map[key]` と `map.get(key, fallback)` も使用できる。取得した配列やmodelを変更する場合は、変数に受け取ってから変更する。

~~~text
int main(void);
	lib.Map(str, int) stock
	stock["A01"] = 0
	for(code in ["A01", "B02"]);
		auto quantity = stock.get(code)
		if(quantity.has_value);
			io.print("{code}: 在庫 {quantity.value} 個")
		else;
			io.print("{code}: 未登録")
	return 0
~~~

### Result

`lib.Result(T, E)` は成功時の値Tと失敗理由Eを扱う型である。`lib.ok(value)` で成功、`lib.err(reason)` で失敗を作る。両方の型は、戻り値型、初期化する変数の型、呼び出し先の引数型などから決まる。Resultを返す関数の呼び出しは `auto` で受け取れる。

`result.ok` がtrueなら `result.value`、falseなら `result.error` を読む。反対側の値を読んだ場合は `ErrorCode.invalid_result_access` が発生する。`result.value_or(fallback)` は失敗時に既定値を返す。引数は常に一度評価する。

### Set

`lib.Set(str) seen` で空の集合を宣言する。要素型にはMapのキーと同じ型を使用できる。

```text
int main(void);
	str[] codes = ["A01", "B02", "A01", "C03"]
	lib.Set(str) seen
	for(code in codes);
		if(seen.append(code));
			io.print(code)
	return 0
```

`append(value)` は新規登録できたときに `true` を返す。登録済みの値はその位置に残る。`contains(value)` は登録の有無、`remove(value)` は削除できたかどうかを返す。削除した値を登録し直すと末尾に入る。

`values()` は登録順のコピーを配列として返す。`seen.length` は登録件数である。代入と通常の引数渡しでは集合をコピーし、`ref` では元の集合を渡す。トランザクションで変更を破棄すると、登録順と内容が元に戻る。

#### 集合演算

同じ要素型のSet同士で `a.union(b)` は和集合、`a.intersection(b)` は積集合、`a.difference(b)` は差集合、`a.symmetric_difference(b)` は片方にだけ含まれる要素の集合を返す。

```text
int main(void);
	lib.Set(str) incoming
	lib.Set(str) processed
	for(code in ["A01", "B02", "C03"]);
		incoming.append(code)
	processed.append("B02")
	auto pending = incoming.difference(processed)
	io.print(pending.values()) // ["A01", "C03"]
	return 0
```

和集合は左の登録順を保ち、右にしかない要素を末尾に足す。積集合と差集合は左の順序を保つ。対称差は左にしかない要素、右にしかない要素の順に並べる。左右はそれぞれ一度だけ左から評価し、結果は独立したSetとなる。

`==` と `!=` は、登録順にかかわらず要素の一致で判定する。

ioはコンソールとファイルの入出力を扱う。io.pathはパスの操作、io.dirはディレクトリの取得、移動、作成、一覧取得、削除に使用する。パスはstrで扱う。

ファイルはio.file.openで開き、io.file.closeで明示的に閉じる。closeを確認できない経路はコンパイルエラーとなる。呼び出した関数でエラーが発生し、呼び出し元のcaseに移る経路も検査する。成功時と失敗時の両方で閉じる場合は、finallyにcloseを書く。テキストとバイナリの読み書きに対応し、位置、サイズ、更新日時を取得できる。I/Oエラーはtry、case、finallyで処理する。パス指定の一括読み書きでは、ファイルの開閉をライブラリが行う。

io.file.removeは通常ファイルの削除、copyはコピー、moveは移動と名前変更を行う。コピーと移動は既存の出力先を上書きせず、親ディレクトリを作成しない。コピーは一定量ずつ処理するが、失敗時に途中の出力が残る場合がある。別のファイルシステムへの移動はunsupported_operationとなる。

io.file.read_textとread_linesは、UTF-8のファイルを文字列または行の配列として読み込む。既定の上限は64MiBであり、read_linesの行数上限は1048576である。write_textは上書き、append_textは追記、write_linesは行の配列の書き込みを行う。

io.dir.existsは存在確認、createは1階層の作成、listは直下の名前一覧、removeは空のディレクトリの削除を行う。listはUTF-8のバイト順で名前を返す。上限は既定で1048576件、名前全体で64MiBである。ディレクトリへのリンクはexistsとlistで参照できるが、removeでは削除できない。空でない場合はdirectory_not_emptyとなる。

caseにasを付けると、そのcase内で発生元や位置を含むErrorを参照できる。

```text
using io

int main(void);
	try();
		print(file.read_text("sample.txt"))
	case(ErrorCode.not_found) as error;
		print(error.path)
	case() as error;
		print("{error.domain}: {error.code}")
	return 0
```

ErrorCodeは整数に変換できない。キャンセルはcase(ErrorCode.cancelled)で明示的に捕捉する。

math.clampは値が下限より小さければ下限を、上限より大きければ上限を返す。範囲内の値はそのまま返す。math.clamp(x, 0, 100)で0から100の範囲に収める。整数と小数に使用でき、戻り値の型はxと同じである。

lib.sizeは値のビットサイズ、math.digitsは数値の整数部分の桁数を返す。

lib.randomは型名と不等式で乱数を生成する。random.intは整数、random.doubleは小数、random.boolは真偽値を返す。シードを指定した生成と、独立した生成器にも対応する。

timeは時刻の取得、経過時間の計測、待機に使用する。Stopwatchによる計測と、日時の変換にも対応する。

io.path.infoは、パスから種別、通常ファイルのサイズ、更新日時を取得する。戻り値はio.path.PathInfoである。

```text
import time

using io.path as path

int main(void);
	try();
		auto entry = path.info("data.txt")
		io.print(entry.kind)
		if(entry.has_size);
			io.print("{entry.size_bytes} bytes")
		io.print(time.iso_format(entry.modified_at))
	case(ErrorCode.not_found);
		io.print("ファイルが見つかりません")
	return 0
```

kindはio.path.PathKindであり、other、regular_file、directory、linkの順に0から3の値を持つ。通常ファイルだけがhas_size=trueとなり、size_bytesにバイト数を返す。空ファイルのサイズは0である。通常ファイル以外ではhas_size=false、size_bytes=0となる。

modified_atはquadrupleのUNIX時刻である。io.file.modified_atと同じ秒単位で扱い、負の時刻も許可する。0は1970年1月1日を表す。

既定では最後のリンク自体を調べる。第2引数をtrueにするとリンク先を調べる。切れたリンクは既定ではlinkとして取得できるが、リンク先を指定した場合はnot_foundとなる。Windowsではシンボリックリンクとジャンクションをlinkとし、分類できないreparse pointはotherとする。

相対パスは実行時の作業ディレクトリを基準とする。ルート、.、..も取得できる。末尾の区切りはルート以外で取り除くため、file/はfileと同じ対象を調べる。途中の階層にあるリンクは通常のパス解決に従う。

結果は取得時点の値である。フィールドを書き換えてもファイルには反映されない。必要な情報を取得できない場合はErrorとなり、途中の結果は返さない。内部の開閉はライブラリが行う。

### 配列の数値計算

lib.arangeは刻み幅を、lib.linspaceは標本の個数を指定する。配列同士の四則演算と累乗は対応する要素ごとに行う。行列積にはmath.matmulを使用する。

次の例では1秒間に1024点を取り、振幅が最大となる周波数を求める。時刻1秒は次の周期の始点と重なるため含めていない。結果は64 Hzとなる。

```qyno
import fft

int main(void);
	int n = 1024
	double[] t = lib.linspace(0 <= i < 1, n)
	double[] signal = math.sin(math.tau * 64 * t)
	complex_128[] spectrum = fft.rfft(signal)
	double[] hz = fft.rfftfreq(n, d=1.0 / n)
	int peak = lib.argmax(|spectrum|)
	io.print("{hz[peak]} Hz")
	return 0
```

math.fftは全周波数成分を、math.rfftは実数信号の非負周波数成分を返す。逆変換にはそれぞれmath.ifftとmath.irfftを使用する。元の信号が奇数長の場合、math.irfftにはnで元の点数を指定する。

lib.varとlib.stdは既定で標本数を分母に取る。標本数から1を引く場合はddof=1を指定する。測定間隔が一定でないデータの微分にはlib.gradient、積分にはlib.trapezoidを使用する。

math.solveは正方行列の連立一次方程式を解く。math.lstsqは最小二乗解を求める。math.polyfitとmath.polyvalは定数項から昇順に係数を扱う。

定義域外はmath_domain、配列の形状が合わない場合はshape_mismatchとなる。math.solveの特異行列はsingular_matrix、最小二乗法で列が一次従属となる場合はrank_deficientとなる。実行時に発生した場合はErrorCodeで判定できる。

### 数式の表示

io.printに直接渡す文字列リテラルでは、[]で囲んだ部分を端末向けの数式に整形する。using ioで呼ぶprintも同じである。数式内の{}はグループを表し、数式の外では従来どおり文字列補間に使う。

~~~text
int main(void);
	int count = 3
	io.print("[\sqrt{x+1} + x_1]")
	io.print("測定 {count} 件、式は [x_{n+1}^2]")
	io.print("[\frac{a+b}{c}]")
	io.print("\[ \sqrt{x+1} + x_1 \]")
	io.print("\\[ \sqrt{x+1} + x_1 \\]")
	return 0
~~~

最初の二行は「√(x+1) + x₁」と「測定 3 件、式は x₍ₙ₊₁₎²」を出力する。数式だけを出力する場合は分子と分母を罫線の上下に置く。文章中の分数は (a+b)/c と表示する。ギリシャ文字は \alpha や \pi、演算記号は \times や \leq などで記述できる。

添字には _ と ^ を用いる。複数の文字を添字にする場合は x_{n+1} のように{}で囲む。上下それぞれ6文字、合計8文字までを小さい文字で表示する。付加する括弧も文字数に含む。対応するUnicode文字がない場合や、添字の中に分数、根号、別の添字がある場合は、同じ基底の上下をともに通常の大きさで表示する。たとえば x_{n+100} は x_(n+100) となる。

角括弧と内側の文字をそのまま出すときは \[ と \] で囲む。バックスラッシュも出すときは \\[ と \\] で囲む。従来の "[INFO]" は数式として扱うため、括弧も表示する場合は "\[INFO\]" と書く。角括弧の間に変数の値を表示するときは io.print("[" + name + "]") のように文字列を連結する。

### CSVとTSV

`csv` と `tsv` は、ファイルを読み書きする `read` と `write`、文字列を読み書きする `parse` と `format` を持つ。いずれも `io.Table` を用いる。`header` は列名の配列、`rows` はセルを文字列で持つ二次元配列である。

```text
import csv, tsv

int main(void);
	io.Table table = tsv.read("measurements.tsv")
	for(row in table.rows);
		io.print(row)
	csv.write("measurements.csv", table, newline="\r\n", bom=true)
	return 0
```

先頭レコードを見出しとして読み、`header=false` で全レコードをデータとして扱う。入力はUTF-8とし、先頭のBOMとLF、CRLF、CRに対応する。引用符の中では区切り文字や改行をセルの値として扱い、引用符は二つ重ねて記述する。行末の空欄や空白も保持する。

`read` と `parse` の上限は既定で64 MiBであり、`max_bytes` で指定できる。表の上限は見出しを含めて1048576レコード、4194304セルである。`write` は出力先を上書きし、書き込んだバイト数を返す。`write` と `format` は既定でLF・BOMなしとし、`newline` と `bom` で指定できる。

引用符の誤り、列数の不一致、不正なUTF-8は `ErrorCode.invalid_data` となる。`Error` の `data_line` と `data_column` は入力位置、`record` と `field` は表の位置を表す。値は1から数え、位置のない項目は0となる。

`dsv` では区切り文字を指定する。`dsv.read("measurements.txt", ";")` はセミコロン区切りを読み、`dsv.write("output.txt", table, "|")` はパイプ区切りで書き出す。文字列を扱う `parse` と `format` にも区切り文字を指定する。使える区切りはタブか、二重引用符を除く印字可能なASCII 1文字である。読み書きのオプションはCSV・TSVと同じである。

### 列の型変換と集計

`table.column` には列名か0始まりの添字を指定する。同名の列がある場合は添字で指定する。`type` の既定値は `str` であり、整数、小数、真偽値、一書記素にも変換できる。整数は10進表記とし、数値と真偽値は前後の空白を除いて変換する。

```text
import tsv, stats

int main(void);
	auto table = tsv.read("measurements.tsv")
	auto values = table.column("temperature", type=double, missing="skip")
	io.print("有効 {values.length} 件、欠損 {table.rows.length - values.length} 件")
	if(values.length > 0);
		io.print("最小 {lib.min(values):.2}、最大 {lib.max(values):.2}、平均 {stats.mean(values):.2}")
	return 0
```

空欄は既定でエラーである。`missing="skip"` を指定すると空欄を除外し、残った値を元の順序で返す。数値と真偽値では空白だけのセルも欠損として扱う。変換エラーは `try` と `case` で捕捉できる。エラーの `record` は見出しを含むレコード番号、`field` は列番号である。

`lib.sum` は整数の符号を保ち、32bit以下は64bit、64bit以上は128bitで結果を返す。小数は `double` または `quadruple` で返す。`lib.min` と `lib.max` は要素型と同じ型を返す。`stats.mean` は通常 `double`、64bit以上の整数と `quadruple` の配列では `quadruple` を返す。

空配列の合計は0である。最小値、最大値、平均に空配列を渡すと `ErrorCode.empty_collection` となる。非有限値を含む配列は `non_finite_value`、結果が戻り値の型に収まらない場合は `arithmetic_overflow` となる。いずれも `try` と `case` で捕捉できる。

### tryの成功分岐と変更の取り消し

try()では、本文が末尾まで実行されるとcase(success)に進む。case(ErrorCode.index_out_of_range)は添字の範囲外、case()はその他の回復可能なエラーを扱う。エラーの節に `as error` を付けると発生位置やメッセージを参照できる。finallyはブロックを抜ける際に実行する。

~~~text
int main(void);
	int[] values = [10, 20, 30]
	try();
		transaction(commit=false);
			values[0]++
	case(success);
		io.print(values)  // [10, 20, 30]
	case() as error;
		io.print(error.message)
	return 0
~~~

transactionでは本文を一度実行する。commitの既定値はtrueである。正常終了時はtrueで変更を反映し、falseで試行前の値に戻す。エラーやreturnなどで途中終了した場合は、どちらも変更を戻す。変更の反映または取り消しはcaseやfinallyの前に行う。

ローカル変数とその配列、Map、Setの変更を取り消せる。refで受け取ったMapは要素の登録、更新、削除、Setは追加と削除が対象である。ref引数全体への代入やrefで受け取った配列の変更、入出力、非同期処理には通常のtryを使う。

### ファイルの自動解放

withで開いたファイルはブロックを抜ける際に閉じる。手動で閉じる場合はwithを使わず、全ての経路でcloseを呼ぶ。

~~~text
int main();
	with io.file.open("sample.txt") as source;
		io.print(io.file.read(source))
	return 0
~~~

### 数値と入力のエラー

整数を0で割るか、0で割った余りを求めた場合は ErrorCode.division_by_zero となる。実行時の型変換で形式や範囲に問題がある場合は conversion_failed となる。

io.inputで指定した形式に合わない入力を読んだ場合は invalid_input、入力が終わった場合は end_of_input となる。条件で使う入力パターンは、どちらの場合もfalseを返す。複数の入力先への代入は全項目の読み取りが成功した時点で行う。

~~~text
int main(void);
	try();
		int divisor = io.input("整数 > ")
		io.print(100 / divisor)
	case(ErrorCode.division_by_zero);
		io.print("0では割れません")
	case(ErrorCode.invalid_input) as error;
		io.print(error.message)
	case(ErrorCode.end_of_input);
		io.print("入力終了")
	return 0
~~~

### 列の選択と行の並べ替え

`table.select(["station", "temperature"])` は指定した順に列を選び、新しい表を返す。列番号は0から数える。見出しのない表は `table.select([2, 0])` のように指定する。行順と空欄は保たれる。同じ列の複数回の指定も可能である。列を一つ以上指定する。

`table.sort_by("temperature", type=double, descending=true)` は列の値で行を並べ替える。既定では文字列をUTF-8のバイト順で比較する。数値などへの変換は `table.column` と同じ規則で行う。同じ値を持つ行の順序と元のセルの表記は保たれる。

`table.filter_rows(predicate)` は、条件に合う行を元の順序で選ぶ。条件には文字列配列を受け取って真偽値を返す関数を指定する。結果の表には見出しが残る。

~~~text
import csv, tsv

int main(void);
	auto table = csv.read("measurements.csv")
	auto valid = table.filter_rows(func(str[] row) = row[1] != "")
	auto projected = valid.select(["station", "temperature"])
	tsv.write("measurements.tsv", projected.sort_by("temperature", type=double))
	return 0
~~~

### 表の結合

`table.join(other, on="station_id")` は両方の表でキーが一致した行を新しい表にまとめる。`on=` には両方の表にある列名を指定する。キーは文字列として比較し、空欄は照合から外す。

~~~text
import csv, tsv

int main(void);
	auto measurements = csv.read("measurements.csv")
	auto stations = tsv.read("stations.tsv")
	auto report = measurements.join(stations, on="station_id")
	csv.write("report.csv", report.select(["station_name", "temperature"]))
	return 0
~~~

結果は左の表の行順を保つ。右の表に一致する行が複数あれば、右の表の順にすべて結合する。列は左の表の全列、右の表のキー以外の列の順となる。一致する行がない場合は、見出しを持つ空の表を返す。

キー列が見つからない場合は `ErrorCode.not_found`、見出しがない場合や列名が重複する場合、行の列数が合わない場合は `invalid_data` となる。表の上限を超える場合は `out_of_range` となる。

### 行のグループ化

`table.group_by` に列名か0始まりの列番号を指定すると、`io.TableGroup[]` が返る。各要素の `key` は列の値、`table` は同じ値を持つ行を集めた表である。

~~~text
import tsv, stats

int main(void);
	auto table = tsv.read("measurements.tsv")
	for(group in table.group_by("station"));
		auto values = group.table.column("temperature", type=double, missing="skip")
		if(values.length > 0);
			io.print("{group.key}: {stats.mean(values):.2} °C（{values.length}件）")
	return 0
~~~

グループはキーが最初に現れた順に並び、グループ内も元の行順を保つ。キーはセルの文字列をそのまま比較し、空欄は空文字列のグループにまとめる。返した表には元の見出しと全列が含まれる。行や見出しを変更しても元の表には反映されない。

見出しのない表は列番号で指定する。見出しだけの表で有効な列を指定すると空配列が返る。指定された列名がない場合は `ErrorCode.not_found`、列番号が範囲外の場合は `out_of_range`、同名の列が複数ある場合や行の列数が異なる場合は `invalid_data` となる。エラーのレコード番号は元の表を基準とする。

## 開発状況

現在のQYNOは開発中のプロトタイプである。仕様は予告なく変更される場合がある。

動作、互換性および特定の用途への適合性を保証しない。仕様、実装および本ソフトウェアの利用により生じた損害について、法令で認められる範囲で作者は責任を負わない。

開発はdevブランチで行い、確認した変更をmainブランチへ反映する。

## ライセンス情報

QYNO本体はBSD 2-Clause Licenseで公開する。著作権はhiraken0427に帰属する。

以下はQYNO本体のライセンス全文である。

```text
BSD 2-Clause License

Copyright (c) 2026, hiraken0427
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

UnicodeのデータにはUnicode License V3が適用される。著作権表記とライセンス全文は[grapheme_data.h](generated/grapheme_data.h)に収録している。

GCC実行時コードにはGPLv3以降とGCC Runtime Library Exception 3.1が適用される。著作権表記、ライセンス全文および配布元は[wide_blob.h](generated/wide_blob.h)に収録している。
