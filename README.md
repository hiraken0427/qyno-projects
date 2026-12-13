# QYNO 0.34.2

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

ビルドにはGCCとMakeが必要である。GCCの128bit数値拡張を使用している。既定ではコンパイラ本体に-O2を適用してビルドする。

Linux x64では、ソースコードを取得したディレクトリで次のコマンドを実行する。

```sh
make
```

生成されるコンパイラはbin/qycである。Windowsではbin/qyc.exeとなる。中間生成物はbuildに置く。タスク実行基盤や非同期ファイルのワーカーを変更した場合は、Linux x64でmake async-blobを実行してgenerated内の同梱ヘッダーを更新する。make async-file-blobでも同じヘッダーを更新できる。再生成にはGCC、binutils、Python 3を使用する。数値や文字の実行時処理を変更した場合は、make wide-blobで同梱ヘッダーを更新する。ウィンドウの実行時処理を変更した場合はmake gui-blobで更新する。ビルド時の生成物は次のコマンドで削除できる。

```sh
make clean
```

## ソース構成

コンパイラの実装はsrcに置いている。coreは起動処理、syntaxは字句解析と構文解析、analysisは型検査、optimizerは最適化、backendはコード生成を担当する。個別機能の型検査と実行時処理はfeatures内にまとめている。

modulesはモジュールの登録と名前解決、i18nは英日表示、utilsは共通処理である。共有ヘッダーはinclude、生成済みのコードとデータはgenerated、Visual Studio Code拡張機能はvscodeに置く。binとbuildはビルド時に作成する。

## 新機能

0.34.2では、net.url で HTTP と HTTPS の URL を分解、結合できる。encode と decode は URL の各要素に対して使用する。

0.34.1では、io.encode と io.decode で UTF-8、UTF-16LE、UTF-16BE、ASCII を相互に変換できる。io.base64 でバイト列を符号化、復号できる。

0.34.0では、標準モジュール net を追加した。ホスト名の取得、ローカルアドレスの列挙、IPv4 と IPv6 の名前解決に対応した。

### 0.33シリーズ　数学・数値解析アップデート

0.33.11では、一次元の高速フーリエ変換と逆変換を追加した。実数信号にはmath.rfftとmath.irfft、周波数の計算にはmath.rfftfreqを使う。

0.33.10では、lib.randomとRandomに正規乱数のnormal、配列から抽出するchoice、順序を入れ替えるshuffleを追加した。

0.33.9では、連立一次方程式を解くmath.solveと最小二乗法のmath.lstsqを追加した。多項式の係数は定数項から順に並べる。

0.33.8では、内積、共役内積、ノルム、行列積、転置を追加した。行列積にはmath.matmulを使う。

0.33.7では、差分、数値微分、台形積分、線形補間を追加した。測定点の間隔が一定でない場合も計算できる。

0.33.6では、総積、累積和、累積積、極値の添字、範囲、中央値、分散、標準偏差、分位点をlibに追加した。

0.33.5では、数値配列の四則演算と累乗、数学関数の要素ごとの計算に対応した。lib.allcloseは同じ形の配列を許容誤差の範囲で比較する。

0.33.4では、不等式で整数列を作るlib.arangeと等間隔の標本点を作るlib.linspaceを追加した。

0.33.3では、複素数の共役と偏角をconjとargで求められる。exp、log、sin、cos、tanは複素数にも対応した。誤差関数とガンマ関数を追加した。

0.33.2では、exp、exp2、expm1、log、log2、log10、log1pを追加した。累乗の指数に小数を指定できる。整数の指数では従来の型を保つ。

0.33.1では、mathに数学定数、三角関数、双曲線関数、角度変換を追加した。finfoとiinfoで型ごとの精度や表現範囲を取得できる。

0.33.0では、数学・数値解析アップデートの最初の機能として、mathに17関数を追加した。距離と線形補間、範囲変換、整数の最大公約数と最小公倍数、近似比較、融合積和演算などを扱える。

### 0.32シリーズ以前

0.32.8では、ウィンドウの拡大縮小と全画面表示に対応した。数値を指定した範囲に収めるmath.clampを追加した。

0.32.7では、画像のコマ指定、キーとマウスボタンの押下と解放の検出、マウス座標とホイール移動量の取得に対応した。経過時間とフレーム番号、実測FPSを追加した。

0.32.6では、PNG画像の埋め込み、部分描画、反転、回転に対応した。

0.32.5では、ウィンドウと画像の自動解放、PNG画像の描画に対応した。window.runとwindow.framesを追加した。

0.32.4では、Windowsのウィンドウでフレームごとの更新と経過時間の取得に対応した。VS Codeの補完候補を入力位置に応じて絞り込むようにした。

0.32.3では、Windowsのウィンドウに線分、矩形、円、文字列を描画できるようにした。

0.32.2では、Windowsのウィンドウでキーボードとマウスの入力を取得できるようにした。キーの操作と確定した文字は別々に受け取る。

0.32.1では、Windows x64向けの標準モジュールguiを追加した。ウィンドウの生成、タイトルの変更、サイズ変更や終了要求の取得に対応した。

0.32.0では、Windows x64でウィンドウハンドルの取得とメッセージボックスの表示に対応した。関数の引数は複数行に分けて記述できる。

0.31.11では、関数呼び出しや配列要素の複合代入、DLLの文字列変換でエラーが発生した場合のclose検査を修正した。ファイルを扱わない再帰関数でcloseのエラーが出る問題も修正した。

libの別名を型名にも使用できるようにした。DLL関数の宣言は同期関数に限定した。

0.31.10では、DLLの引数にUTF-8とUTF-16の文字列を渡せるようにした。

0.31.9では、公開関数の選択インポートとWindows x64でのDLL呼び出しに対応した。

0.31.8では、配列の負の添字と、文字列の検索位置を返すOptionを追加した。

0.31.7では、成功した値または失敗理由を返す `lib.Result` を追加した。

0.31.6では、配列から条件に合う最初の値を探す `lib.find` を追加した。

0.31.5では、値の有無を扱う `lib.Option` と、Optionを返す `Map.get(key)` を追加した。

0.31.4では、`lib.Set` の和集合、積集合、差集合、対称差と等値比較を追加した。

0.31.3では、重複しない値を登録順に保持する `lib.Set` を追加した。

0.31.2では、キーから値を引ける `lib.Map` を追加した。

0.31.1では、不等式で添字の範囲を指定して配列を切り出せる。降順と刻みを指定でき、選んだ要素を走査順にコピーする。

0.31.0から、変数の宣言には型名または `auto` を使う。未宣言の名前に代入するとエラーになり、似た名前の変数が見える場合は宣言位置も表示する。

字下げには1段につきタブ1つか空白4つを使用できる。ファイルごとにどちらかに統一する。引数の型を省略した関数で型エラーが出た場合は、具体的な引数型と呼び出し位置を表示する。

0.30.22では、`io.Table.join` でキーの値が一致する行を結合できる。

0.30.21では、表の列選択、並べ替え、行の絞り込みを追加した。区切り文字を指定して表を読み書きできる。数値集計のエラーを個別に捕捉できる。

0.30.20では、整数のゼロ除算、実行時の型変換、コンソール入力のエラーを個別に捕捉できる。VS Codeでは型名の補完と保存時のタブ変換に対応した。

0.30.19では、tryの成功時の分岐と、ローカル変数の変更を反映または破棄するtryを追加した。配列と文字列の範囲外アクセスはcaseで処理できる。

0.30.18では、io.Table.group_byでCSVやTSVの行を列の値ごとにまとめられる。

0.30.17では、io.printの文字列リテラル内に [] で数式を書ける。根号、分数、上下の添字を標準出力に表示する。

0.30.16では、`io.Table.column` で列を型付き配列として取り出せる。配列の合計、最小値、最大値、平均を求める関数を `lib` に追加した。

0.30.15では、標準モジュールの `io.csv` と `io.tsv` を追加した。CSVとTSVを共通の表として読み書きできる。

0.30.14では、要素を追跡できるファイル配列をループで閉じられる。要素を直接走査する `for ref` と、添字で先頭または末尾から走査する `for` に対応した。途中で処理を抜ける場合も、開いたままのファイルがあればコンパイルエラーになる。

0.30.13では、型の診断にモジュール名を表示する。int配列を返す関数型はfunc int[]()、intを返す関数の配列は(func int())[]と表示し、型の違いが分かるようにした。

VSCodeでは、配列リテラルから推論した型を通常の宣言、for in、try autoの補完に使用する。io.inputのシグネチャでは、入力先を指定する形、プロンプトを指定して入力値を返す形、引数なしの形を表示する。

0.30.12では、tryのヘッダーで変数を一つ宣言できる。型を明示するかautoを用い、初期値を指定する。

```text
int main();
	try str text = io.file.read_text("settings.txt");
		io.print(text)
	case io.ErrorCode.not_found;
		io.print("設定ファイルがありません")
	return 0
```

初期化は一度だけ行い、変数は成功した場合の本文で使用できる。caseやfinallyと共有する変数はtryの前で宣言し、try text = 式で代入する。非同期関数では初期値にawaitを使用できる。

fileを宣言した場合も明示的なcloseが必要である。ファイルを使用する処理は本文内のtryで囲み、そのfinallyで閉じることができる。

0.30.11では、整数のforで刻みを省略できる。不等号が昇順なら1ずつ増やし、降順なら1ずつ減らす。小数や1以外の刻みは従来どおり指定する。

配列の要素はfor value in valuesで先頭から順に走査できる。要素型は推論し、添字が必要なときは要素の前にint_64の添字名を記述する。二次元配列では外側の要素を一行ずつ読む。

```text
int main();
	int[] values = [3, 5, 8]
	for i, value in values;
		io.print("{i} {value}")
	for ref value in values;
		value *= 2
	for values.length > i >= 0;
		io.print(values[i])
	return 0
```

配列とその長さは開始時に一度だけ取得する。要素は順番が来た時点で読み取る。通常の変数は読み取り専用であり、元の要素を変更する場合は同期関数内でrefを指定する。走査中の配列を追加、削除、再代入で変更すると実行時エラーになる。

0.30.10では、標準関数の省略可能な引数を名前で指定できるようにした。必須引数と位置で渡す引数を先に書き、その後に名前=値を記述する。途中のオプションを省略すると既定値が入る。

```text
using io.file as fs

int main();
	str[] lines = fs.read_lines("input.txt", max_lines=100)
	fs.write_lines("output.txt", lines, final_newline=false)
	io.print(math.round(3.14159, digits=2))
	return 0
```

名前で指定するオプションの順序は自由である。引数の式は書いた順に一度ずつ評価する。同じ引数を位置と名前の両方で指定した場合や、同じ名前を繰り返した場合はコンパイルエラーとなる。

| 関数 | 名前で指定できる引数 |
| --- | --- |
| io.file.read_text、read_text_async、read_bytes_async | max_bytes |
| io.file.read_lines、read_lines_async | max_bytes、max_lines |
| io.file.write_lines、write_lines_async | newline、final_newline |
| io.file.open、try_open、seek | openとtry_openはmode、seekはorigin |
| io.dir.list | max_entries、max_name_bytes |
| io.path.info | follow_links |
| math.round、ceil、floor、time.format_duration | digits |
| time.to_datetime、iso_format、format | offset_minutes |
| lib.random.char、strとRandomの対応メソッド | candidates |

0.30.9では、符号なし整数の乱数APIを型名にそろえた。lib.randomの関数とRandomのメソッドにuint、uint_8、uint_16、uint_32、uint_64、uint_128を使用できる。従来のunsigned_int系も同じ乱数を生成する。診断と補完ではuint系を使用する。

```text
using io

int main(void);
	uint_16 sample = lib.random.uint_16(0 <= i < 10)
	print(sample)
	nothing()
	return 0

void nothing();
	pass
```

passは実行時に何もしない文である。関数や条件分岐など、処理を記述しないブロックの本文に使用できる。

0.30.8では、同期関数の直接再帰の検査で、値が確定するローカル変数を追跡する。int num = 0の直後のif num < 10が常に真であり、その分岐で正常終了より先に自分自身を呼ぶ場合はコンパイルエラーとなる。引数やmodelのフィールドを用いた終了条件がある再帰は使用できる。

modelとinterfaceの読み取り専用メソッドにconstを使用できる。const int size()とreadonly int size()は同じ指定である。constの制約はthisに対するものであり、ローカル変数の代入やI/Oは通常どおり使用できる。

```text
interface Sized;
	const int size();

model Buffer implements Sized;
	int[] values
	const int size() = int(this.values.length)
```

async task.group()はasync with task.group()と同じスコープを作る。asによる名前の指定は任意である。どちらの記述でも、スコープを抜ける前に子タスクの終了と後始末を待つ。

printとinputをユーザーが定義する名前にも使用できる。標準の出力と入力にはio.printとio.inputを使用する。using ioで名前を導入すれば省略形を、using io.print as showで別名を使用できる。usingで導入した名前と同じ範囲の宣言は、従来どおり衝突として扱う。

intやstrなどの標準型名は、型の位置で組み込み型を表し、変数や関数の名前にも使用できる。int(x)では同じ名前の値があれば先にその値を解決し、なければ組み込みの型変換を行う。int intのように標準型名を引数名に使う場合は型を指定する。model、enum、interfaceの名前には標準型名を使用できない。

0.30.7では、配列のサイズを型の直後にも記述できるようにした。int[3] valuesはint values[3]と同じであり、初期値を省くと0が3個入る。int[2][3] matrixは2行3列の配列である。サイズには非負の整数定数式を使用する。

```text
model Main;
	int[] data1
	int[3] data2

	int main(void);
		io.print(this.data1)
		io.print(this.data2)
		return 0
```

型と名前の両側に次元を書く場合は次元数をそろえる。int[3] values[]やint[2][] matrix[][3]と記述できる。同じ次元のサイズを両側に指定するとコンパイルエラーとなる。

0.30.6では、タスク型の完了値の次元を型名の後ろに記述する。async int jobはintを、async int[] jobはint配列を返すタスクである。名前の後ろに次元を書くとタスクを格納する配列になる。async int jobs[3]はintを返すタスク3件の配列であり、async int[] jobs[3]はint配列を返すタスク3件の配列である。引数にも同じ表記を使う。

```text
async int[] load(int start) = [start, start + 1]

async int main();
	async int[] jobs[2] = [load(10), load(20)]
	int[] values = await jobs[0]
	int[][] all_values = await task.all(jobs)
	io.print(values[1], all_values[1][0])
	return 0
```

タスク配列には初期値が必要である。空の配列はasync int jobs[] = []で作成できる。サイズを指定したときに要素が不足しても、既定値でタスクを補うことはない。

旧版のasync int job[]を配列を返す1件のタスクとして使っている場合は、変数と引数をasync int[] jobへ書き換える。移行中はqyc --legacy-task-typesで旧版の解釈を選べる。指定はimport先にも適用し、旧表記を使った箇所に警告を表示する。型の直後に[]を書いた宣言は両モードで同じ意味になる。関数の定義はasync int[] load()と従来のasync int load()[]を使用できる。

0.30.5では、配列の次元を型名の後ろに記述できるようにした。一次元配列はint[] values、二次元配列はint[][] matrixを推奨する。要素はvalues[i]やmatrix[i][j]で参照する。

```text
int[] make_values() = [10, 20, 30]

int main();
	int[] values = make_values()
	int[][] matrix = [[1, 2], [3, 4]]
	io.print(values[0], matrix[1][0])
	return 0
```

従来のint values[]も使用できる。両側に[]を書く場合は次元数をそろえる。int[] values[]は一次元配列であり、int[][] values[]はコンパイルエラーとなる。この版では、各次元の上限をint[] values[3]のように名前側へ記述する。引数、戻り値、modelのフィールドにも型側の[]を使用できる。

0.30.4では、終了経路のない直接再帰を検出するようにした。自分自身の呼び出しより前に正常に戻る経路がない場合は、コンパイルエラーとする。mainだけを対象とする制限ではなく、通常の同期関数とメソッドにも適用する。

```text
model MyApp;
	int count

	int main();
		if this.count >= 3;
			return 0
		this.count++
		return this.main()
```

終了経路のある再帰は使用できる。model外のmainも通常の関数として呼び出せるようにした。無条件の再帰呼び出しの後にreturnを記述しても、そのreturnは終了経路にならない。

この検査は終了を保証するものではない。複数の関数を経由する再帰、ループや例外処理を含む経路、非同期処理の終了判定は対象外である。条件付きの再帰でも、条件や引数の更新によっては実行が終わらない場合がある。

0.30.3では、整数に対するnotを追加した。boolは従来どおり論理否定、int系とuint系は各型のビット幅で全ビットを反転する。結果の型は変わらない。小数、複素数、enum、配列全体には使用できない。代入先の型から反転する幅を決めることはしない。

```text
int sum(view int values[]);
	int total = 0
	for 0 <= i < values.length, i++;
		total += values[i]
	return total

int main();
	uint_8 flags = 0b00001010
	uint_8 inverted = not flags
	io.print("{inverted:0b}")
	int values[] = [1, 2, 3]
	io.print(sum(view values))
	return 0
```

notの優先順位は従来どおりであり、比較や算術演算を先に評価する。not flags == 0はnot (flags == 0)と同じである。反転後に比較する場合は(not flags) == 0と記述する。bnotは従来の高い優先順位のまま維持する。!はbool専用とし、整数からboolへの暗黙変換は追加しない。

viewを予約語に追加した。view int values[]は読み取り専用の参照引数であり、従来のref readonly int values[]と同じ型である。呼び出し側はview valuesと記述する。従来のref valuesによる呼び出しも使用できる。viewを付けた引数を、値渡しや書き込み可能なref引数へ渡すことはできない。

viewからは代入、要素の変更、配列の追加・削除、変更するメソッドの呼び出し、変更可能な参照の取り出しを禁止する。通常の変数、配列、modelやその要素・フィールドを参照できる。constも既存の読み取り専用参照の規則で渡せる。計算結果や関数の戻り値を直接参照せず、必要なら一度変数へ保存する。参照する型と配列の制約は既存の規則に従う。

viewは元の値を固定したり、生成時点のコピーを保持したりする機能ではない。通常の値としてコピーした配列やmodelは独立した値として変更できる。fileなどの資源には既存の移譲・close制限を適用する。viewを渡しても所有権は移らない。

viewは通常の関数、メソッド、匿名関数の引数と関数型に使用できる。既存の型や引数の制限は維持する。ローカルのview変数、viewを返す関数、参照の保存、クロージャへの保持は追加しない。async関数自身のview引数は許可せず、async関数から同期関数へ一時的にviewを渡すことは許可する。readonlyメソッドやref readonly、valは引き続き使用できる。

複数引数や書式付きの出力、一部のファイル出力で、保存した値の表示時に式が再評価される場合がある不具合を修正した。

0.30.2では、if、elif、while、for、match、case、tryのヘッダーを囲む括弧を省略できるようにした。従来の括弧付きの記述も使用できる。ヘッダー末尾のセミコロンと、関数定義・呼び出しの括弧は引き続き必要である。

```text
model MyApp;
	int total, count = 4

	int main();
		int a = 1, b = a + 1, values[2] = [a, b]
		for 0 <= i < this.count, i++;
			this.total += int(i)
		if this.total > 0;
			io.print(values, this.total)
		elif this.total == 0;
			io.print("zero")
		else;
			io.print("negative")
		return 0
```

カンマで複数の変数やmodelのフィールドを宣言できる。型と修飾は共有し、初期値と配列の次元は各変数に指定する。int a, b = 5ではaが0、bが5となる。int a[2], b[2][3], cではcは配列にならない。ローカル変数は左から順に初期化し、前の変数を次の初期値で使用できる。各初期化式の評価は一度だけ行う。

auto a = 3, b = "text"の型はそれぞれ独立して推論する。autoとconstでは全変数に初期値が必要である。refの初期化や寿命、modelの初期化、fileのcloseは既存の規則に従う。関数引数の型指定は従来どおりであり、int f(int a, b)のbにaの型を引き継がせない。複数代入やカンマ演算子、末尾カンマによる行継続は追加していない。

try source = io.file.open("data.txt", "r");は事前に宣言したsourceへ代入する。エラー処理ではcase io.ErrorCode.not_found as error;と記述できる。その他のエラーにはcase;または従来のcase();を使用する。matchのその他の分岐にはelse;を使用し、列挙値の網羅性やエラーの捕捉規則は従来どおりとする。

0.30.1では、符号なし整数型にuint、uint_8、uint_16、uint_32、uint_64、uint_128の表記を追加した。uintとuint_32は32bitである。それぞれ従来のunsigned int系と同じ型であり、配列、ref引数、関数型、型変換にも使用できる。従来の表記も引き続き使用できる。

```text
int main();
	uint score = 75
	if(score >= 90);
		io.print("A")
	elif(score >= 70);
		io.print("B")
	else;
		io.print("C")
	uint_8 flags = uint_8("ff", base=16)
	io.print(flags)
	return 0
```

elifを追加した。else ifと同じ条件分岐であり、同じ分岐列で混在させることもできる。この版では条件を囲む括弧が必要である。未使用だった予約語structとofを解除し、変数名や関数名などに使用できるようにした。

0.30.0では、model内のmainを実行の入り口として使用できるようにした。model名は自由であり、起動時にそのmodelを一つ生成してmainを呼び出す。生成するインスタンスにソース上の名前は付けない。main内ではthisで参照する。

```text
model MyApp;
	str message = "Hello, World!"

	int main(str args[]);
		io.print(this.message)
		for(0 <= i < args.length, i++);
			io.print(args[i])
		return 0
```

model外のmainは従来どおり直接実行する。デフォルトのmodel名や予約されたmodel名は設けない。エントリファイル内にあるmainを対象とし、model内と外を合わせて複数ある場合はコンパイルエラーとする。import先のmodelメソッドは起動対象にしない。model内のmainも通常のメソッドとして呼び出せる。

戻り値はintとし、引数なし、void指定、可変長str配列のいずれかを使用する。mainはprivateにできない。returnを省略した場合の終了コードは0となる。modelは通常の初期化規則に従う。initの引数に既定値があれば使用し、引数なしでは初期化できない場合はコンパイルエラーとする。初期化はmainの実行前に一度行う。初期化時のエラーやファイルのcloseも既存の規則に従う。asyncメソッドは従来どおり未対応であり、非同期mainはmodel外に定義する。

0.29.10では、匿名関数と値を保持するクロージャを追加した。func(引数) = 式と記述し、本体は一つの式とする。引数型は受け取り先のfunc型から決める。型の文脈がない場合は引数型を明示する。

```text
func int(int) make_adder(int amount);
	return func(value) = value + amount

int main();
	int minimum = 10
	int values[] = [1, 5, 10, 15]
	auto selected = lib.filter(values, func(value) = value >= minimum)
	auto add = make_adder(3)
	io.print(selected, add(7))
	int value = 12
	value *= 3
	value /= 2
	value %= 5
	io.print(value)
	return 0
```

外側の変数は匿名関数を生成した時点の値を保持する。後から元の変数を書き換えても保持した値は変わらない。配列とmodelも独立したコピーとなる。保持した値は読み取り専用であり、変更するメソッドや書き込み可能なref引数へ渡せない。保持した値を返す場合も、通常の値コピーの規則に従う。

クロージャは関数から返した後も使用できる。文字列、配列、model、他の関数値を含む保持領域はGCで管理する。参照、file、アドレス、interface、タスク、グループと、それらを含む値は保持できない。メソッドのthisも参照のため、直接は保持できない。

func(int value) = value^2のように引数型を明示すればautoで受け取れる。auto f = func(value) = value^2のように引数型も文脈もない記述は許可しない。引数なしにはfunc()とfunc(void)を使用できる。保持する変数のない匿名関数はconstの関数値にもできる。ブロック形式の本体、書き換え可能なキャプチャ、非同期の匿名関数は未対応である。

関数値の型、ref引数、配列やmodelへの格納、I/Oエラーの伝播は既存の規則を使う。同じ関数値をコピーした場合は同じクロージャを参照する。保持領域を持つクロージャを別々に生成した場合は、保持した値が同じでも等価とはならない。lib.sizeは関数値一つにつき64を返す。

複合代入に*=、/=、%=を追加した。変数、ref変数、配列要素、modelのフィールドで使用できる。対象の場所と元の値を一度だけ求め、その後に右辺を評価する。演算と代入時の型、範囲、ゼロ除算の規則は、通常の*、/、%と同じである。%は整数を対象とする。forの更新は従来の++、--、+=、-=を使用する。二乗は^2、行コメントは//のままである。

0.29.9では、出力の書式指定を追加した。文字列リテラル内で{式:書式}と記述する。02は二桁の0埋め、.2は小数点以下二桁の表示となる。値そのものは変更しない。

```text
int main();
	int hour=9
	int minute=5
	double second=3.25
	io.print("{hour:02}:{minute:02}:{int(second):02}")
	io.print("{second:08.2}")
	str name="Ken"
	io.print("{name:<12}|{name:>12}|{name:-^12}")
	io.print(name,hour,"{second:.2}",sep="\t")
	return 0
```

幅は最低幅であり、長い値は切り捨てない。<は左寄せ、>は右寄せ、^は中央ぞろえとなる。埋め文字は寄せ方向の直前に記述し、省略時は空白を使う。中央ぞろえの余白が奇数の場合は右側を一文字多くする。方向の省略時は数値が右寄せ、それ以外は左寄せである。

0埋めは符号と基数接頭辞の後ろへ入る。-7の04は-007、0>4は00-7となる。+は正数にも符号を付ける指定である。0フラグと明示的な寄せ方向は併用しない。

小数の精度指定はhalf、float、double、quadrupleに使用できる。最近接偶数丸めを行い、quadrupleの精度も維持する。整数の小数表示には明示的な型変換が必要である。fは通常の小数表記、eとEは指数表記で、精度省略時は小数点以下六桁とする。秒を切り捨てて表示する場合は、例のようにintへ変換する。

整数にはd、b、o、x、Xを指定できる。#で基数接頭辞を付ける。42の08bは00101010、#06xは0x002aとなる。既存の0b、0o、0d、0xによる書式は従来の動作を維持する。

幅は1〜4096、精度は0〜128である。文字の幅は書記素クラスタ数を用いるため、端末上の表示幅とは異なる場合がある。幅指定時は改行やタブを含む値を使用できない。配列、model、複素数への新しい書式指定は未対応である。これらの通常表示は変更しない。

printは複数の値を受け取り、既定では空白一つで区切る。sep="\t"でタブ区切り、sep=""で区切りなしにできる。endの既定は改行である。複数引数またはsepを用いる場合は、値を左から順に評価して表示用の文字列を保持し、その後sepとendを記述順に評価して出力する。単一引数とendのみの従来の評価順は維持する。

補間付きのio.file.writeでも同じ書式を使用できる。inputの読み込み先には新しい出力書式を指定できない。

0.29.8では、配列の条件処理をlibに追加した。filterは条件に合う要素の配列、countは条件に合う要素数をint_64で返す。anyは1つでも条件に合えばtrue、allはすべての要素が条件に合えばtrueとなる。入力配列は変更しない。

```text
using io
bool positive(x)=x>0
int main();
	int values[]=[-2,0,3,1]
	auto selected=lib.filter(values,positive)
	print(selected)
	print(lib.count(values,positive))
	print(lib.any(values,positive))
	print(lib.all(values,positive))
	print(values)
	return 0
```

述語は要素を1つ値渡しで受け取り、boolを返す同期関数値である。要素型から関数型を決めるため、上のpositiveのように引数型を省略した関数も渡せる。多次元配列では最上位の要素を対象とする。

filterは入力順を維持した独立の配列を返す。filterとcountは全要素を評価する。anyは最初のtrue、allは最初のfalseで処理を止める。空配列ではfilterが空配列、countが0、anyがfalse、allがtrueとなり、述語を呼び出さない。

述語のI/Oエラーはtryとcaseへ伝播する。filterの途中結果は返さない。これらは同期処理であり、自動的にはイベントループへ制御を譲らない。型を推論した配列引数の関数型も整備し、非公開のmodelを用いる条件処理にも対応した。

0.29.7では、名前付きの同期関数を値として扱えるようにした。関数名を代入し、変数から呼び出すことができる。引数、戻り値、配列、modelのフィールドにも使用できる。型を明示する場合はfuncを用いる。

```text
using io
int square(int value) = value ^ 2
int cube(int value) = value ^ 3
int apply(int value, func int(int) operation);
	return operation(value)
func int(int) select(bool use_cube);
	if(use_cube);
		return cube
	return square
int main();
	auto operation = select(true)
	print(apply(3, operation))
	operation = square
	print(operation(3))
	return 0
```

func int(int)はintを1つ受け取り、intを返す関数型である。引数名は省略できる。refとref readonly、配列の条件も型に含まれる。関数値の型は宣言後に固定される。型未確定の引数を持つ関数は、期待するfuncの型から特殊化する。

関数型の初期値はnoneである。未設定のまま呼び出すとエラーとなる。型が同じ関数値とnoneには等価比較を使用できる。lib.sizeは関数値1つにつき64を返す。関数値の表示や数値への変換は行えない。

関数値を経由したI/Oエラーにもtryとcaseを使用できる。同期の関数値はasync関数へ渡せるが、呼び出し自体は同期処理となる。async関数やmodelメソッドの取り出しは未対応である。組み込み関数を値として使う場合は通常の関数でラップする。関数型にfile、addr、interface、タスク、グループを含めることはできない。funcを予約語に追加した。

0.29.6では、バイナリファイルの非同期読み書きを追加した。read_bytes_asyncはファイル全体をuint_8の配列として読み込む。write_bytes_asyncは上書き、append_bytes_asyncは追記を行い、書き込んだバイト数をint_64で返す。パス指定で開閉まで行うため、利用者によるcloseは不要である。

```text
using io

async int main();
	uint_8[] data = await io.file.read_bytes_async("input.bin")
	int_64 written = await io.file.write_bytes_async("copy.bin", data)
	int_64 appended = await io.file.append_bytes_async("copy.bin", [0x00, 0xff])
	print("{written + appended} bytes")
	return 0
```

read_bytes_asyncの第2引数は読み取り上限であり、既定値は67108864である。上限を超えた場合はout_of_rangeとなり、途中までの配列は返さない。空ファイルは空配列となる。UTF-8の検査やBOMの除去、改行の変換は行わない。

write_bytes_asyncとappend_bytes_asyncはuint_8の1次元配列を受け取り、呼び出し時に内容をコピーする。空配列でもファイルを開閉する。相対パスの基準、キャンセル、タイムアウト、エラーの扱いは既存の非同期ファイルAPIに従う。書き込み済みの内容は巻き戻さない。既存のfileハンドルを用いるread_bytesとwrite_bytesの動作は維持する。

現行の配列は内部で1要素に8バイトを使用する。読み取り上限はファイル内容のバイト数であり、メモリ使用量の上限ではない。

0.29.5では、非同期の追記と行単位の読み書きを追加した。いずれもasync関数内で呼び出し、awaitで結果を取得する。

```text
async int main();
	str lines[] = await io.file.read_lines_async("input.txt")
	int_64 written = await io.file.write_lines_async("output.txt", lines)
	int_64 appended = await io.file.append_text_async("output.txt", "追記\n")
	io.print("{written + appended} bytes")
	return 0
```

read_lines_asyncはstr配列を返す。第2引数のmax_bytesは既定で67108864、第3引数のmax_linesは1048576である。LF、CR、CRLFを改行として読み取り、末尾の改行による余分な空行は作らない。

write_lines_asyncはパスとstr配列を受け取る。第3引数のnewlineは既定でLF、第4引数のfinal_newlineはtrueである。改行にはLF、CR、CRLFを指定できる。各要素に改行を含めることはできない。配列は呼び出し時にコピーする。append_text_asyncとともに、書き込んだバイト数をint_64で返す。並行した追記のまとまりや順序は保証しない。

qyc --checkを追加した。mainのないモジュールも構文と型を検査でき、実行ファイルやアセンブリは出力しない。通常のコンパイルと-Sでは引き続きmainが必要である。Visual Studio Code拡張機能もこの検査を使用する。編集中のmain未定義は警告せず、構文や型の誤り、未宣言の名前は従来どおり表示する。

```sh
qyc modules/geometry.qy --check
```

0.29.4では、io.file.read_text_asyncとio.file.write_text_asyncを追加した。async関数内で呼び出し、awaitで文字列または書き込みバイト数を取得する。引数とUTF-8の扱いは同期版に合わせる。read_text_asyncのmax_bytesは省略でき、既定は64MiBである。

```text
using io

async int main();
	auto first = io.file.read_text_async("first.txt")
	auto second = io.file.read_text_async("second.txt")
	auto texts = await task.with_timeout(task.all(first, second), 2.0)
	int_64 written = await io.file.write_text_async("merged.txt", texts[0] + texts[1])
	print("{written} bytes")
	return 0
```

ファイル操作は4本の専用ワーカーで行う。実行待ち列は64件とし、超過分は受付待ちのタスクとなる。ワーカーは最初の非同期ファイル要求で作成する。通常の同期処理やタイマーだけのプログラムでは作成しない。

相対パスの基準と書き込む文字列は呼び出し時に確定する。その後のio.dir.changeや変数への代入は開始済みの要求へ影響しない。ファイル内容やメタデータのスナップショットは保証しない。

キャンセルと期限切れでは、実行中のOS処理の復帰とcloseの結果を待つ。OS処理が戻らない場合は期限を超えて待つことがある。書き込み済みの内容は巻き戻さない。原子的な置換やディスクへの永続化は保証しない。同じパスの処理順が必要な場合は、前の処理をawaitしてから次を開始する。

通常のI/O失敗はio.Errorで通知する。task.allと所有スコープでの集約は既存の規則に従う。不正なUTF-8、パス内のNUL、不正な上限値は同期版と同じ契約違反である。fileハンドルは返さず、API内部で開閉する。

0.29.3では、ソースコードを機能ごとのフォルダへ整理した。コンパイラの出力先はbin、拡張機能の配置先はvscodeへ変更した。言語の構文と動作は0.29.2を維持する。

0.29.2では、タスクグループ、キャンセル、複数タスクの待機、タイムアウトを追加した。withを予約語に追加する。既存のasync 型名とautoによる宣言、呼び出した時点で開始する方式は維持する。

```text
using io

async int work(int value);
	await time.sleep_async(0.1)
	return value * 2

async int main();
	try;
		async with task.group();
			auto first = work(3)
			auto second = work(4)
			auto results = await task.with_timeout(task.all(first, second), 1.0)
			print(results)
	case(task.ErrorCode.timed_out);
		print("時間切れ")
	case(task.ErrorCode.group_failed) as error;
		print(error.message)
	return 0
```

async with task.group()は、その中で作成したタスクを管理する。名前が必要ならas groupを付ける。ブロック末尾、return、外側へ出るbreakやcontinueでは、全員の終了と後始末を待つ。エラー時は残りへキャンセルを要求する。内側で作ったタスクを外側の変数や配列へ保存することはできない。

job.cancel()とgroup.cancel()は停止を要求し、最初の有効な要求でtrueを返す。終了の確認にはawaitを用いる。グループへの要求は子を対象とし、本文を実行する親自身をキャンセルしない。自分へのキャンセル要求は、caseで捕捉しても次の確認点で再通知する。

task.allは同じ完了型のタスクをまとめ、入力順の配列を返すタスクを作る。引数を並べる形とタスク配列を渡す形を使用できる。失敗すると残りへキャンセルを要求し、回収後にgroup_failedを通知する。原因はerror.errorsに格納する。同じタスクを複数回指定した場合、結果は各位置へコピーし、原因の収集は1回とする。

task.with_timeoutは秒数を指定し、元の完了型を維持したタスクを返す。期限切れでは対象をキャンセルし、後始末を待ってtimed_outを通知する。後始末の時間も復帰までの時間に含まれる。対象が完了済みなら0秒でもその結果を採用する。期限はAPIを呼び出した時点から数え、引数のタスクが最初の中断まで実行する同期部分は含めない。

子を明示的にawaitした場合は、従来どおり元のio.Errorなどを受け取る。awaitせずに所有スコープの終了へ持ち越した通常の失敗は、1件でもgroup_failedへ集約する。0.29.1で元のI/Oエラーとして終了していた場合、未処理の終了コードは74から70へ変わる。

async mainは引数なし、void指定、str配列の引数に対応する。async voidも待機でき、結果は()である。task.yield()とtime.sleep_async(0)は少なくとも一度イベントループへ制御を譲る。job.doneとjob.stateで状態を確認できる。同じタスクを複数回awaitでき、配列とmodelの結果は取得ごとにコピーする。

タスクの配列にはautoを使用できる。タスクを式文で捨てられるのは、明示的なグループの本文内に限る。

実行は1本のイベントループで行い、キャンセルはawaitなどの確認点で通知する。同期の計算ループやtime.sleepはイベントループを待たせる。長い計算で制御を譲る場合はawait task.yield()を記述する。case()はキャンセルを捕捉せず、case(task.ErrorCode.cancelled)を明示する。

asyncメソッド、finally内の非同期処理、永続的な参照ローカル変数は未対応である。ref、addr、file、interfaceを別タスクへ渡すことは許可しない。fileはasync関数内のローカルとして使用でき、明示的なcloseが必要である。finallyはキャンセル時も実行し、同期のcloseとcancelを使用できる。

各ユーザータスクは1MiBのスタック領域を使用し、中断中の変数、結果、エラー、グループと待機情報をGCが保持する。all、期限付きタスク、非同期ファイル要求にはユーザー関数用のスタックを追加確保しない。CPU並列処理は今後追加する。

## 使用方法

次のコードをmain.qyとして保存する。この例の字下げにはタブを使用する。

```text
using io

int main();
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

表示は英語を既定とする。--jpまたは--japaneseを付けると、ヘルプ、診断、完了メッセージを日本語で表示する。--JPなどの大文字も使用できる。実行時エラーの言語はコンパイル時の指定に従う。--versionの英語表示は従来と同じである。

```sh
./bin/qyc main.qy --japanese
./bin/qyc --help --jp
```

エラーにはファイルの絶対パス、行と列、該当するソースと下線を表示する。コンパイラの診断は端末で自動的に着色する。--color=neverまたは環境変数NO_COLORで色を無効にできる。--color=alwaysは出力先によらず着色する。--quietはコンパイル完了の表示を省く。ツールからの利用には、位置情報を1行で出力する--diagnostics=plainを用いる。

Visual Studio Code用の拡張機能は[vscode](vscode/README.md)に置いている。ソースコードと現行バージョンのVSIXを含む。

mainで実行時引数を受け取る場合は、str配列を宣言する。実行ファイル名は引数に含まれない。

```text
int main(str args[]);
	for(0 <= i < args.length, i++);
		io.print(args[i])
	return 0
```

## 言語仕様

関数や制御文の本体は、ヘッダー末尾のセミコロンと字下げで記述する。空行、コメントだけの行、角括弧や波括弧の中の継続行は字下げの判定に含めない。条件分岐にはif、繰り返しにはforとwhileを使用する。

```text
int main();
	int values[] = [0, 1, 2, 3]
	for(values.length > i >= 0, i--);
		io.print(values[i])
	return 0
```

整数は8bitから128bitまでを扱い、intは32bitである。unsignedで符号なしを指定できる。小数はhalf、float、double、quadrupleに対応する。複素数はcomplex、complex_64、complex_128で扱う。

charはUnicodeの1書記素、strは書記素の列である。boolは真偽値、voidは()だけを値に持つ型である。これらの型は配列でも使用できる。

autoは初期値から型を推論し、宣言後の型は固定される。旧版で `count = 3` と宣言していた箇所は `auto count = 3` と書く。宣言済みの変数への代入は `count = 4` と書く。tryで新しい変数を宣言する場合も `try auto value = 式;` のように書く。

関数の引数や戻り値の型は省略できる。constは定数、refは参照渡しに使用する。

modelではフィールドとメソッドを定義する。生成時の値は型名を繰り返さず、Point p = {x=3.0, y=4.0}のように記述できる。publicとprivateで公開範囲を指定し、readonlyで変更を制限する。共通の操作はinterfaceで定義できる。

enumはmodelから独立した列挙型である。列挙値による分岐にはmatchを使用する。

importでモジュールを読み込み、usingで名前の省略や別名を指定する。探索先はエントリファイルのディレクトリを起点とし、-Iで追加できる。

```text
import geometry.circle
using geometry.circle as circle
```

`import geometry.circle of area` と書くと、呼び出し元では公開関数 `geometry.circle.area` を参照できる。`using geometry.circle.area` を加えると `area` と呼べる。モジュール全体をusingする場合は、全体をimportする。

モジュールに加え、`io.print` と `io.input` にも別名を指定できる。`using lib as l` と書くと、`l.length` などの関数と `l.Map`、`l.Set`、`l.Option`、`l.Result` を使用できる。

Windows x64では、DLLも同じ構文でインポートできる。`GetDoubleClickTime` と `GetSystemMetrics` の型情報はコンパイラに同梱している。

```text
import user32.dll of GetDoubleClickTime
using user32.GetDoubleClickTime

int main();
	io.print(GetDoubleClickTime())
	return 0
```

user32.dllのMessageBoxWは、選択したボタンのIDを返す。所有者を指定しない場合は第1引数にnoneを渡す。

```text
import user32.dll
using user32

int main();
	int result = MessageBoxW(
		none,
		"保存しますか？",
		"確認",
		MB_YESNO or MB_ICONINFORMATION
	)
	if result == IDYES;
		io.print("はい")
	else if result == IDNO;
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

int main();
	str text = "A🍎あ"
	io.print(text.length) // 3
	io.print(lstrlenW(text)) // 4
	return 0
```

文字列中にNULがあれば `lib.ErrorCode.dll_invalid_string`、変換に失敗すれば `lib.ErrorCode.dll_encoding_failed` が発生する。

and、or、xorは、boolでは論理演算、整数ではビット演算として動作する。シフトには<<と>>を使用する。整数は2進数、8進数、10進数、16進数で記述でき、接頭辞は0b、0o、0d、0xである。接頭辞を省略した場合は10進数となる。

配列の一要素を指定する添字には負の数も使用できる。`values[-1]` は末尾を指す。

### 配列の切り出し

`values[1 <= i < 4]` は添字1から3までをコピーする。降順では `values[6 >= i > 2]` のように書く。

```text
int main();
	int[] values = [10, 20, 30, 40, 50, 60, 70, 80]
	auto part = values[6 >= i > 2]
	io.print(part) // [70, 60, 50, 40]
	io.print(values[1 <= i < 4, i += 2]) // [20, 40]
	return 0
```

開始側を `<` または `>` にすると、開始値を刻み幅ぶん進めてから読む。刻みを省略すると1ずつ進む。`i = i + 2` と `i = i - 2` は `for` と切り出しの両方で使える。境界と刻みは整数とし、`int_64` や `int_128` も使用できる。

切り出しの両端は一度ずつ評価する。結果は可変長配列であり、多次元配列では外側の要素を選ぶ。選ばれる添字が範囲外なら `lib.ErrorCode.index_out_of_range` が発生する。

## 標準モジュール

io、math、lib、time、taskはimportなしで使用できる。名前を省略する場合はusingが必要である。using ioを記述した場合はprintとinputを使用でき、記述しない場合はio.printとio.inputを使用する。

### gui

Windows x64ではguiをimportなしで使用できる。

ウィンドウを表示して終了要求を待つ場合はwindow.run()を使用する。

```qyno
int main();
	auto window = gui.open("QYNO")
	window.run()
	return 0
```

ウィンドウと画像は宣言したブロックを抜けるときに、宣言と逆の順に解放する。returnやエラーで抜けた場合も同様である。withで使用範囲を指定することもできる。

終了前の確認やキー入力を個別に処理する場合はイベントを走査する。

```text
int main();
	with gui.open("QYNO", 800, 600) as window;
		for event in window;
			match event.kind;
				case key_down;
					if event.key == escape;
						break
				case text_input;
					window.set_title(event.text)
				case mouse_down;
					if event.button == left;
						window.set_title("座標 ({event.x}, {event.y})")
				case close_requested;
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
int main();
	auto window = gui.open("QYNO", 800, 420, scale=fit)
	for event in window;
		if event.kind == close_requested;
			break
		if event.kind == key_down and event.key == f11 and !event.repeat;
			window.fullscreen = !window.fullscreen
		if event.kind == mouse_down and window.mouse_inside;
			window.set_title("QYNO  {event.x}, {event.y}")
		if event.kind == opened;
			with window.draw(0xF0F4FA) as canvas;
				canvas.circle(400, 210, 60, 0x3478BF, fill=true)
	return 0
```

同期処理で使用し、同時に開けるウィンドウは1つである。コンソールを表示しない場合は次のようにコンパイルする。

```sh
qyc main.qy --target windows --gui
```

#### 図形と文字の描画

window.drawで描画を開始する。ブロックの末尾まで実行すると画面が切り替わる。

```qyno
int main();
	with gui.open("QYNO", 480, 320) as window;
		with window.draw(0xF8FAFC) as canvas;
			canvas.line(40, 260, 440, 260, 0x334155)
			canvas.rect(80, 100, 120, 160, 0x2563EB, fill=true)
			canvas.circle(320, 180, 80, 0xEA580C, fill=true)
			canvas.text(40, 24, "QYNO", size=24)

		for event in window;
			if event.kind == close_requested;
				break
	return 0
```

背景色の既定値は白、描画色は黒である。色は赤、緑、青の順に各8bitで指定する。座標はマウスと同じく左上を原点とする。rectの位置は矩形の左上、circleの位置は円の中心である。

fill=trueで図形を塗りつぶす。線の太さはthickness、文字の高さはsizeで指定する。描画領域の幅と高さはcanvas.widthとcanvas.heightで取得できる。

画面を更新する場合はイベントに応じて再びwindow.drawを使用する。途中でブロックを抜けた場合は直前の画像が残る。

#### PNG画像

window.load_imageでPNG画像を読み込む。相対パスの起点は実行時の作業ディレクトリである。読み込んだ画像は繰り返し描画できる。

```qyno
int main();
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
int main();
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
int main();
	auto window = gui.open("QYNO", 512, 256, fps=60)
	auto sheet = window.load_image("QYNO.png", embed=true)

	for frame in window.frames();
		if window.is_key_pressed(escape);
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
int main();
	auto window = gui.open("QYNO", fps=60)
	for frame in window.frames();
		io.print(frame.delta)
	return 0
```

従来のイベントをすべてmatchに列挙していた場合は、case frameまたはelseを追加する。

### Map

`lib.Map(str, int) counts` で空のMapを作る。キーには文字列、文字、整数、真偽値、列挙型を使用できる。

```text
int main();
	str[] words = ["apple", "pear", "apple"]
	lib.Map(str, int) counts
	for word in words;
		counts[word] = counts.get(word, 0) + 1
	for word in counts.keys();
		io.print("{word}: {counts[word]}")
	return 0
```

`counts[key] = value` で追加または更新する。`counts[key]` で未登録のキーを読むと `lib.ErrorCode.key_not_found` が発生する。`get(key, fallback)` は未登録の場合に第2引数を返す。どちらの引数も一度ずつ評価する。`contains(key)` はキーの有無、`remove(key)` は削除できたかどうかを返す。`counts.length` と `lib.length(counts)` は登録件数を返す。

`keys()` は登録順のキーを配列として返す。値を更新しても順序は変わらない。削除したキーを登録し直すと末尾に入る。Mapの代入や値渡しではコピーを作り、`ref` ではMap全体を渡す。配列やmodelの値を読み出して変更した場合は、キーへ代入し直して反映する。fileやタスクなど、所有権の追跡が必要な値は格納できない。

`try(false)` またはトランザクション内でエラーが発生したときは、キーの登録順と値が元に戻る。

### Option

文字列の `contains(value)` は見つかったかをboolで返す。`find(value)` は最初に一致した書記素番号を `lib.Option(int_64)` で返す。未検出の場合は `has_value` がfalseとなる。

`lib.find(values, predicate)` は、配列を先頭から調べて条件に合う最初の要素をOptionで返す。条件関数は要素を値渡しで受け取り、boolを返す。該当する要素がなければ空のOptionとなる。

`lib.Option(T)` は、型Tの値が入っているかどうかを表す。宣言時の初期値は空である。`lib.some(value)` は指定した値を保持する。`0`、`false`、空文字列、空配列も値として保持できる。

`has_value` で有無を調べ、`value` で値を取り出す。空のOptionから `value` を読むと `lib.ErrorCode.empty_option` が発生する。`value_or(fallback)` は空の場合に既定値を返す。引数は値の有無にかかわらず1回評価する。

`map.get(key)` はキーを検索し、未登録なら空のOptionを返す。従来の `map[key]` と `map.get(key, fallback)` も使用できる。取得した配列やmodelを変更する場合は、変数に受け取ってから変更する。

~~~text
int main();
	lib.Map(str, int) stock
	stock["A01"] = 0
	for code in ["A01", "B02"];
		auto quantity = stock.get(code)
		if quantity.has_value;
			io.print("{code}: 在庫 {quantity.value} 個")
		else;
			io.print("{code}: 未登録")
	return 0
~~~

### Result

`lib.Result(T, E)` は成功時の値Tと失敗理由Eを扱う型である。`lib.ok(value)` で成功、`lib.err(reason)` で失敗を作る。両方の型は、戻り値型、初期化する変数の型、呼び出し先の引数型などから決まる。Resultを返す関数の呼び出しは `auto` で受け取れる。

`result.ok` がtrueなら `result.value`、falseなら `result.error` を読む。反対側の値を読んだ場合は `lib.ErrorCode.invalid_result_access` が発生する。`result.value_or(fallback)` は失敗時に既定値を返す。引数は常に一度評価する。

### Set

`lib.Set(str) seen` で空の集合を宣言する。要素型にはMapのキーと同じ型を使用できる。

```text
int main();
	str[] codes = ["A01", "B02", "A01", "C03"]
	lib.Set(str) seen
	for code in codes;
		if seen.append(code);
			io.print(code)
	return 0
```

`append(value)` は新規登録できたときに `true` を返す。登録済みの値はその位置に残る。`contains(value)` は登録の有無、`remove(value)` は削除できたかどうかを返す。削除した値を登録し直すと末尾に入る。

`values()` は登録順のコピーを配列として返す。`seen.length` と `lib.length(seen)` は登録件数である。代入と通常の引数渡しでは集合をコピーし、`ref` では元の集合を渡す。トランザクションで変更を破棄すると、登録順と内容が元に戻る。

#### 集合演算

同じ要素型のSet同士で `a or b` は和集合、`a and b` は積集合、`a - b` は差集合、`a xor b` は片方にだけ含まれる要素の集合を返す。

```text
int main();
	lib.Set(str) incoming
	lib.Set(str) processed
	for code in ["A01", "B02", "C03"];
		incoming.append(code)
	processed.append("B02")
	auto pending = incoming - processed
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

caseにasを付けると、そのcase内でエラーを参照できる。io.ErrorCodeのcaseではio.Error、task.ErrorCodeのcaseではtask.Error、複数の種類を扱うcaseやcase()ではlib.Errorとなる。従来のtryに付けるasも使用できる。

```text
using io

int main();
	try;
		print(file.read_text("sample.txt"))
	case(ErrorCode.not_found) as error;
		print(error.path)
	case() as error;
		print("{error.domain}: {error.code}")
	return 0
```

lib.ErrorCodeは名前空間付きのエラーコードから作成し、整数への変換や入力先への指定は許可しない。task.ErrorCodeにはcancelled、timed_out、group_failed、invalid_stateを用意する。cancelledの捕捉にはcaseでの明示が必要であり、case()には含めない。

libとtaskのError、ErrorCodeは、名前空間を付けるか、対象の型をusingで個別に指定して使用する。using libやusing taskではこれらの型を展開しない。

math.clampは値が下限より小さければ下限を、上限より大きければ上限を返す。範囲内の値はそのまま返す。math.clamp(0 <= x <= 100)、math.clamp(100 >= x >= 0)、math.clamp(x, 0, 100)は同じ範囲を指定する。整数と小数に使用でき、戻り値の型はxと同じである。

lib.sizeは値のビットサイズ、lib.lengthは文字列や配列の長さ、数値の整数部分の桁数を返す。

lib.randomは型名と不等式で乱数を生成する。lib.random.intは整数、lib.random.doubleは小数、lib.random.boolは真偽値を返す。シードを指定した生成と、独立した生成器にも対応する。

timeは時刻の取得、経過時間の計測、待機に使用する。Stopwatchによる計測と、日時の変換にも対応する。

io.path.infoは、パスから種別、通常ファイルのサイズ、更新日時を取得する。戻り値はio.path.PathInfoである。

```text
using io.path as path

int main();
	try;
		auto entry = path.info("data.txt")
		io.print(entry.kind)
		if(entry.has_size);
			io.print("{entry.size_bytes} bytes")
		io.print(time.iso_format(entry.modified_at))
	case(io.ErrorCode.not_found);
		io.print("ファイルが見つかりません")
	return 0
```

kindはio.path.PathKindであり、other、regular_file、directory、linkの順に0から3の値を持つ。通常ファイルだけがhas_size=trueとなり、size_bytesにバイト数を返す。空ファイルのサイズは0である。通常ファイル以外ではhas_size=false、size_bytes=0となる。

modified_atはquadrupleのUNIX時刻である。io.file.modified_atと同じ秒単位で扱い、負の時刻も許可する。0は1970年1月1日を表す。

既定では最後のリンク自体を調べる。第2引数をtrueにするとリンク先を調べる。切れたリンクは既定ではlinkとして取得できるが、リンク先を指定した場合はnot_foundとなる。Windowsではシンボリックリンクとジャンクションをlinkとし、分類できないreparse pointはotherとする。

相対パスは実行時の作業ディレクトリを基準とする。ルート、.、..も取得できる。末尾の区切りはルート以外で取り除くため、file/はfileと同じ対象を調べる。途中の階層にあるリンクは通常のパス解決に従う。

結果は取得時点の値である。フィールドを書き換えてもファイルには反映されない。必要な情報を取得できない場合はio.Errorとなり、途中の結果は返さない。内部の開閉はライブラリが行う。

### 配列の数値計算

lib.arangeは刻み幅を、lib.linspaceは標本の個数を指定する。配列同士の四則演算と累乗は対応する要素ごとに行う。行列積にはmath.matmulを使用する。

次の例では1秒間に1024点を取り、振幅が最大となる周波数を求める。時刻1秒は次の周期の始点と重なるため含めていない。結果は64 Hzとなる。

```qyno
int main();
	int n = 1024
	double[] t = lib.linspace(0 <= i < 1, n)
	double[] signal = math.sin(math.tau * 64 * t)
	complex_128[] spectrum = math.rfft(signal)
	double[] hz = math.rfftfreq(n, d=1.0 / n)
	int peak = lib.argmax(math.abs(spectrum))
	io.print("{hz[peak]} Hz")
	return 0
```

math.fftは全周波数成分を、math.rfftは実数信号の非負周波数成分を返す。逆変換にはそれぞれmath.ifftとmath.irfftを使用する。元の信号が奇数長の場合、math.irfftにはnで元の点数を指定する。

lib.varとlib.stdは既定で標本数を分母に取る。標本数から1を引く場合はddof=1を指定する。測定間隔が一定でないデータの微分にはlib.gradient、積分にはlib.trapezoidを使用する。

math.solveは正方行列の連立一次方程式を解く。math.lstsqは最小二乗解を求める。math.polyfitとmath.polyvalは定数項から昇順に係数を扱う。

定義域外はmath_domain、配列の形状が合わない場合はshape_mismatchとなる。math.solveの特異行列はsingular_matrix、最小二乗法で列が一次従属となる場合はrank_deficientとなる。実行時に発生した場合はlib.ErrorCodeで判定できる。

### 数式の表示

io.printに直接渡す文字列リテラルでは、[]で囲んだ部分を端末向けの数式に整形する。using ioで呼ぶprintも同じである。数式内の{}はグループを表し、数式の外では従来どおり文字列補間に使う。

~~~text
int main();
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

`io.csv` と `io.tsv` は、ファイルを読み書きする `read` と `write`、文字列を読み書きする `parse` と `format` を持つ。いずれも `io.Table` を用いる。`header` は列名の配列、`rows` はセルを文字列で持つ二次元配列である。

```text
int main();
	io.Table table = io.tsv.read("measurements.tsv")
	for row in table.rows;
		io.print(row)
	io.csv.write("measurements.csv", table, newline="\r\n", bom=true)
	return 0
```

先頭レコードを見出しとして読み、`header=false` で全レコードをデータとして扱う。入力はUTF-8とし、先頭のBOMとLF、CRLF、CRに対応する。引用符の中では区切り文字や改行をセルの値として扱い、引用符は二つ重ねて記述する。行末の空欄や空白も保持する。

`read` と `parse` の上限は既定で64 MiBであり、`max_bytes` で指定できる。表の上限は見出しを含めて1048576レコード、4194304セルである。`write` は出力先を上書きし、書き込んだバイト数を返す。`write` と `format` は既定でLF・BOMなしとし、`newline` と `bom` で指定できる。

引用符の誤り、列数の不一致、不正なUTF-8は `io.ErrorCode.invalid_data` となる。`io.Error` の `data_line` と `data_column` は入力位置、`record` と `field` は表の位置を表す。値は1から数え、位置のない項目は0となる。

`io.dsv` では区切り文字を指定する。`io.dsv.read("measurements.txt", ";")` はセミコロン区切りを読み、`io.dsv.write("output.txt", table, "|")` はパイプ区切りで書き出す。文字列を扱う `parse` と `format` にも区切り文字を指定する。使える区切りはタブか、二重引用符を除く印字可能なASCII 1文字である。読み書きのオプションはCSV・TSVと同じである。

### 列の型変換と集計

`table.column` には列名か0始まりの添字を指定する。同名の列がある場合は添字で指定する。`type` の既定値は `str` であり、整数、小数、真偽値、一書記素にも変換できる。整数は10進表記とし、数値と真偽値は前後の空白を除いて変換する。

```text
int main();
	auto table = io.tsv.read("measurements.tsv")
	auto values = table.column("temperature", type=double, missing="skip")
	io.print("有効 {values.length} 件、欠損 {table.rows.length - values.length} 件")
	if values.length > 0;
		io.print("最小 {lib.min(values):.2}、最大 {lib.max(values):.2}、平均 {lib.mean(values):.2}")
	return 0
```

空欄は既定でエラーである。`missing="skip"` を指定すると空欄を除外し、残った値を元の順序で返す。数値と真偽値では空白だけのセルも欠損として扱う。変換エラーは `try` と `case` で捕捉できる。エラーの `record` は見出しを含むレコード番号、`field` は列番号である。

`lib.sum` は整数の符号を保ち、32bit以下は64bit、64bit以上は128bitで結果を返す。小数は `double` または `quadruple` で返す。`lib.min` と `lib.max` は要素型と同じ型を返す。`lib.mean` は通常 `double`、64bit以上の整数と `quadruple` の配列では `quadruple` を返す。

空配列の合計は0である。最小値、最大値、平均に空配列を渡すと `lib.ErrorCode.empty_collection` となる。非有限値を含む配列は `non_finite_value`、結果が戻り値の型に収まらない場合は `arithmetic_overflow` となる。いずれも `try` と `case` で捕捉できる。

### tryの成功分岐と変更の取り消し

try()では、本文が末尾まで実行されるとcase(success)に進む。case(error.code == lib.ErrorCode.index_out_of_range)は添字の範囲外、case(error)はその他の回復可能なエラーを扱う。エラーの節ではerrorで発生位置やメッセージを参照できる。finallyはブロックを抜ける際に実行する。

~~~text
int main();
	int[] values = [10, 20, 30]
	try(false);
		values[0]++
	case(success);
		io.print(values)  // [10, 20, 30]
	case(error);
		io.print(error.message)
	return 0
~~~

真偽値付きのtryでは、本文を一度実行する。正常終了時はtrueで変更を反映し、falseで試行前の値に戻す。エラーやreturnなどで途中終了した場合は、どちらも変更を戻す。変更の反映または取り消しはcaseやfinallyの前に行う。

ローカル変数とその配列、Map、Setの変更を取り消せる。refで受け取ったMapは要素の登録、更新、削除、Setは追加と削除が対象である。ref引数全体への代入やrefで受け取った配列の変更、入出力、非同期処理には通常のtryを使う。従来のtry;、case(エラーコード)、case()も使用できる。従来の真偽値リテラルを捨てるためにtry(false)と書いていた箇所はtry()に変更する。

### 数値と入力のエラー

整数を0で割るか、0で割った余りを求めた場合は lib.ErrorCode.division_by_zero となる。実行時の型変換で形式や範囲に問題がある場合は conversion_failed となる。

io.inputで指定した形式に合わない入力を読んだ場合は invalid_input、入力が終わった場合は end_of_input となる。条件で使う入力パターンは、どちらの場合もfalseを返す。複数の入力先への代入は全項目の読み取りが成功した時点で行う。

~~~text
int main();
	try();
		int divisor = io.input("整数 > ")
		io.print(100 / divisor)
	case(error.code == lib.ErrorCode.division_by_zero);
		io.print("0では割れません")
	case(error.code == lib.ErrorCode.invalid_input);
		io.print(error.message)
	case(error.code == lib.ErrorCode.end_of_input);
		io.print("入力終了")
	return 0
~~~

### 列の選択と行の並べ替え

`table.select(["station", "temperature"])` は指定した順に列を選び、新しい表を返す。列番号は0から数える。見出しのない表は `table.select([2, 0])` のように指定する。行順と空欄は保たれる。同じ列の複数回の指定も可能である。列を一つ以上指定する。

`table.sort_by("temperature", type=double, descending=true)` は列の値で行を並べ替える。既定では文字列をUTF-8のバイト順で比較する。数値などへの変換は `table.column` と同じ規則で行う。同じ値を持つ行の順序と元のセルの表記は保たれる。

`table.filter_rows(predicate)` は、条件に合う行を元の順序で選ぶ。条件には文字列配列を受け取って真偽値を返す関数を指定する。結果の表には見出しが残る。

~~~text
int main();
	auto table = io.csv.read("measurements.csv")
	auto valid = table.filter_rows(func(str[] row) = row[1] != "")
	auto projected = valid.select(["station", "temperature"])
	io.tsv.write("measurements.tsv", projected.sort_by("temperature", type=double))
	return 0
~~~

### 表の結合

`table.join(other, on="station_id")` は両方の表でキーが一致した行を新しい表にまとめる。`on=` には両方の表にある列名を指定する。キーは文字列として比較し、空欄は照合から外す。

~~~text
int main();
	auto measurements = io.csv.read("measurements.csv")
	auto stations = io.tsv.read("stations.tsv")
	auto report = measurements.join(stations, on="station_id")
	io.csv.write("report.csv", report.select(["station_name", "temperature"]))
	return 0
~~~

結果は左の表の行順を保つ。右の表に一致する行が複数あれば、右の表の順にすべて結合する。列は左の表の全列、右の表のキー以外の列の順となる。一致する行がない場合は、見出しを持つ空の表を返す。

キー列が見つからない場合は `io.ErrorCode.not_found`、見出しがない場合や列名が重複する場合、行の列数が合わない場合は `invalid_data` となる。表の上限を超える場合は `out_of_range` となる。

### 行のグループ化

`table.group_by` に列名か0始まりの列番号を指定すると、`io.TableGroup[]` が返る。各要素の `key` は列の値、`table` は同じ値を持つ行を集めた表である。

~~~text
int main();
	auto table = io.tsv.read("measurements.tsv")
	for group in table.group_by("station");
		auto values = group.table.column("temperature", type=double, missing="skip")
		if values.length > 0;
			io.print("{group.key}: {lib.mean(values):.2} °C（{values.length}件）")
	return 0
~~~

グループはキーが最初に現れた順に並び、グループ内も元の行順を保つ。キーはセルの文字列をそのまま比較し、空欄は空文字列のグループにまとめる。返した表には元の見出しと全列が含まれる。行や見出しを変更しても元の表には反映されない。

見出しのない表は列番号で指定する。見出しだけの表で有効な列を指定すると空配列が返る。指定された列名がない場合は `io.ErrorCode.not_found`、列番号が範囲外の場合は `out_of_range`、同名の列が複数ある場合や行の列数が異なる場合は `invalid_data` となる。エラーのレコード番号は元の表を基準とする。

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
