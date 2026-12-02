# winq — Windows 向け宣言的シェル基盤 要件定義・設計書

- 版: 0.1 (2026-12-02)
- 対象OS: Windows 10 21H2+ / Windows 11
- 実装言語: C++20 (Qt 6 / Qt Quick, C++/WinRT)
- ライセンス方針: MIT (Qt は LGPLv3 として動的リンク)

## 1. 背景と目的

Windows で、バー・ランチャー・ウィジェットなどのデスクトップ部品を **QML で宣言的に書き下すだけで、
簡単かつ快適に作れる基盤** を提供する。

既存の試みは次の 3 つに分かれ、「宣言的 UI + ネイティブで軽量 + バーもランチャーも作れる基盤」は存在しない。

- WebView 系 (Zebar, Seelen UI): 表現力は高いが、ウィンドウごとに WebView を載せるため重く、即時表示が苦手
- 設定ファイル系 (YASB, komorebi-bar, Rainmeter): 手軽だが、用意されたウィジェットの組み合わせを超えにくい
- ランチャー専用 (Flow Launcher, PowerToys Command Palette): 検索モデルは優れるがバーは作れない

winq は Linux の Quickshell と同じく **ランタイム (基盤) とシェル (その上の作品) を分ける**。
winq 自身はバーやランチャーの概念を持たず、ウィンドウ型・サービス・ユーティリティを QML の型として提供する。
バーやランチャーは、それを使って書かれたシェル (別リポジトリまたは `examples/`) として実現する。

### 設計の参照元

| 参照元 | 取り入れるもの |
|---|---|
| Quickshell | ランタイム/シェルの分離、ホットリロード、`Variants`、`IpcHandler`、型としてのウィンドウ |
| Astal (AGS) | サービスを UI から独立した部品として提供する |
| Zebar | 変化し続けるデータ源 (プロバイダ) を宣言的に購読するモデル |
| Flow Launcher / CmdPal | 検索プロバイダのモデル (アプリ一覧・ウィンドウ一覧・計算などを並べる) |
| YASB | Windows 固有の実装知見 (全画面時の非表示、メディア、トレイ) |
| emakiWM | 名前付きパイプ IPC + CLI の形、設定の置き場所の慣習、フォアグラウンドロックの回避策 |

### ゴール

1. QML ファイルを置いて起動するだけで、画面端に張り付くバーや、ホットキーで開くオーバーレイを作れる
2. 保存するとすぐ反映される (ホットリロード)
3. アイドル時はほぼ CPU を使わない (イベント駆動)
4. emakiWM (Windows 向けスクロール型タイリング WM) と最初から連携できる
5. Windows のタスクバーを自動的に隠し、winq で作ったバーで置き換えた状態を作れる

### 非ゴール (Out of Scope)

- バー・ランチャーなどの完成品の同梱 (サンプルは `examples/` に置くが、基盤の一部ではない)
- ロック画面 (Secure Desktop は OS の管轄で、置換できない)
- Explorer シェルの完全な置換 (タスクバーは自動非表示にするだけで、終了や置換はしない)
- Windows 仮想デスクトップの操作 (公開 API が乏しい。ワークスペースは WM 連携で扱う)
- Linux / macOS 対応
- GUI の設定画面 (設定 GUI を作りたければシェル側で QML で書く)

## 2. 用語定義

| 用語 | 意味 |
|---|---|
| ランタイム | winq 本体 (`winq.exe`)。QML を読み込み、ウィンドウ型・サービスを提供する |
| シェル | ユーザーが QML で書いたデスクトップ部品の集まり。1 つのディレクトリ |
| シェルディレクトリ | エントリポイント `shell.qml` を含むディレクトリ。相対 import・アセットの基準になる |
| 世代 (generation) | ホットリロードのたびに作り直される QML オブジェクトツリー 1 つぶん |
| サービス | システムの状態 (音量・メディア・WM の状態など) を QML のシングルトンとして公開する部品 |
| IPC ターゲット | シェルが `IpcHandler` で公開する名前付きの関数群。CLI から呼べる |

## 3. 機能要件

### FR-1 起動とシェルの解決

- FR-1.1 シェルの探索順は次のとおり
  1. `winq -p <path>`: ディレクトリ (中の `shell.qml`) または `.qml` ファイルを直接指定
  2. `winq -c <name>`: `%USERPROFILE%\.config\winq\<name>\shell.qml`
  3. 引数なし: `%USERPROFILE%\.config\winq\default\shell.qml`
- FR-1.2 シェルごとに単一インスタンスとする。IPC の名前付きパイプの最初のインスタンスを `FILE_FLAG_FIRST_PIPE_INSTANCE` で
  作り、それをロックを兼ねる。同じシェルを二重起動したときは「already running」と表示して終了する。
  シェル ID は `<ディレクトリ名>-<正規化した絶対パスの FNV-1a ハッシュ>` (例: `launcher-1a2b3c4d`)。winq と winqc で共通の
  Qt に依存しないヘッダ (`src/common/ShellId.h`) で計算する
- FR-1.3 シェルごとに状態ディレクトリ `%LOCALAPPDATA%\winq\<シェル ID>\` を用意し、QML へ `Paths.state` として渡す。
  シェルディレクトリ (git 管理を想定) には書き込まない
- FR-1.4 ログは `%LOCALAPPDATA%\winq\<シェル ID>\winq.log` (UTF-8、時刻・レベル付き) と標準エラーへ出す。
  QML の `console.log` も含める。起動のたびに前回のログを `winq.log.1` に回す
- FR-1.5 自動起動の登録・解除 (`winq --autostart on|off [-c <name> | -p <path>]`)。`HKCU\...\Run` に
  `winq-<シェル ID>` = `"<winq.exe>" -p "<シェルのディレクトリ>"` を書く。emakiWM の `startup` から起動してもよい。
  winq.exe が Qt の DLL を見つけられる配置 (windeployqt 済み) であること

### FR-2 QML ランタイムとホットリロード

- FR-2.1 シェルディレクトリ以下の `.qml` / `.js` / `.mjs` / `qmldir` の変更を `QFileSystemWatcher` で検知し、
  デバウンス (既定 100ms) してから再読み込みする。それ以外のファイル (ログ・キャッシュなど) は監視しない。
  シェルが自分のディレクトリに書いたファイルで再読み込みが起き、それがまた書き込む、というループになるため。
  ディレクトリの変化 (追加・削除・名前変更) は、対象ファイルの一覧が変わったときだけ再読み込みにつなげる
- FR-2.2 再読み込みは「新しい世代を作り、成功したら古い世代を破棄する」。
  新しい世代の読み込みが失敗したら古い世代を残したまま、エラーをオーバーレイ表示 + ログ出力する
  (主モニタの右上に表示し、クリックで閉じる。次の読み込みが成功すると消える)。監視中は最初の読み込みに失敗しても終了せず、
  エラーを表示したまま修正を待つ。世代ごとに `QQmlEngine` を作り直す。`clearComponentCache()` は生きているオブジェクトの
  バインディングまで壊すため、古い世代を残したまま新しい世代を読み込むにはエンジンを分けるしかない (Quickshell と同じ方式)
- FR-2.3 再読み込みをまたいで値を保持する `PersistentProperties { reloadableId: "..."; property ... }` を提供する
  (ポップアップの開閉状態など)。新しい世代の作成時は前の世代がまだ生きているので、その時点の値を直接読み取る。
  オブジェクト参照は引き継がない (前の世代のオブジェクトを指すため)
- FR-2.4 ウィンドウは世代をまたいで可能な限り再利用し、再読み込みのたびに AppBar の登録・解除でちらつかないようにする
  新しい世代のウィンドウは `componentComplete` で、前の世代の同じ C++ クラス・同じモニタ (パネルは同じ辺) のウィンドウから
  ネイティブウィンドウ (HWND) と AppBar の登録を中身ごと入れ替えて引き継ぐ。新しい世代の作成が途中で失敗したら返す
- FR-2.5 `winqc reload` で手動の再読み込み、`winq --no-watch` で監視の無効化

### FR-3 ウィンドウ型

すべてのウィンドウ型に共通する要件:

- タスクバー・Alt+Tab に出さない (`WS_EX_TOOLWINDOW`)
- 透過背景 (`color: "transparent"`) と、DWM の背景効果 `backdrop: Backdrop.None | Mica | Acrylic` (`DWMWA_SYSTEMBACKDROP_TYPE`)
- 角丸 (`DWMWA_WINDOW_CORNER_PREFERENCE`)
- Per-Monitor DPI v2。QML の座標は論理ピクセルで扱い、Win32 へ渡すときに物理ピクセルへ変換する
- `mask` (クリックを受ける領域) の指定。それ以外の領域のクリックは下のウィンドウへ通す

#### FR-3.1 PanelWindow (画面端に張り付くウィンドウ)

- `screen` / `anchors { top; bottom; left; right }` / `margins` / `implicitWidth|Height` で配置する
- `exclusiveZone` が正の値なら AppBar (`SHAppBarMessage`) として登録し、作業領域からその分を確保する。
  0 なら確保しない (重ねて表示する)
  - `ABM_NEW` → `ABM_QUERYPOS` → `ABM_SETPOS` の順で登録する。同じ辺に複数の AppBar があるときは Windows の調停結果に従う
  - `ABN_POSCHANGED` で位置を取り直す
  - `ABN_FULLSCREENAPP` を受けたら `hideOnFullscreen: true` (既定) のとき非表示にする
  - 登録中のウィンドウが終了・破棄されるときは必ず `ABM_REMOVE` する
- emakiWM は `rcWork` (作業領域) を基準に配置するため、AppBar を登録すれば emakiWM の `margin` 設定は不要になる
- `layer: Layer.Bottom | Normal | Top` で Z 順を指定する (既定は `Top`。デスクトップウィジェットには `Bottom`)

#### FR-3.2 PopupWindow (別のアイテムに紐づくウィンドウ)

- `anchor.item` (紐づける QML アイテム) と `anchor.edges` / `anchor.gravity` で位置を決める。
  画面からはみ出す場合は反対側へ反転する
- `anchor.edges` は紐づけるアイテムのどこを起点にするか、`anchor.gravity` はそこからどちらへ広がるか
  (`Edges.Top|Bottom|Left|Right` の組み合わせ。指定しない軸は中央)。`anchor.margin` は起点からの距離
- 作業領域からはみ出す軸は反転し、それでも収まらなければ作業領域内に押し込む
- `grabFocus: true` のときはキーボードフォーカスを取り、フォーカスが外れたら `dismissed()` シグナルを出す
  (閉じるかどうかはシェルが決める)。バーのクリックから開く想定なので、前面化の回避策は使わない

#### FR-3.3 OverlayWindow (ホットキー等で前面に出すウィンドウ)

- 起動時に作っておき、`visible` の切替だけで表示する (表示の遅延を抑える)
- `activate()` で前面化してキーボードフォーカスを取る。フォアグラウンドロックで `SetForegroundWindow` が失敗したら、
  emakiWM と同じ回避策 (移動量 0 の `SendInput` → 再試行 → `AttachThreadInput`) を順に試す
- IME を使える (日本語入力)。IME を切りたい用途のために `imeEnabled: false` を用意する
- `clickThrough: true` で入力をすべて透過する (OSD など)

### FR-4 マルチモニタ

- FR-4.1 `Screens.all` (モニタのモデル) を提供する。各要素は名前・位置・大きさ・作業領域・DPI 倍率・主モニタかどうかを持つ
- FR-4.2 `Variants { model: ...; delegate }` でモデルの要素ごとにオブジェクトを生成・破棄する。
  モニタの抜き差し (`WM_DISPLAYCHANGE`) に追従する
- FR-4.3 Explorer の再起動 (`TaskbarCreated` メッセージ) を検知したら、AppBar を再登録し、タスクバーの自動非表示も設定し直す

### FR-5 タスクバーの制御

- FR-5.1 `Taskbar { autoHide: true }` で、起動時に Explorer のタスクバーを自動非表示にする (`ABM_SETSTATE` + `ABS_AUTOHIDE`)。
  ベストエフォートとする: Windows 11 ではタスクバーが画面下部にあるときしか自動非表示を使えない
  (設定画面にも「この設定は、タスクバーが下部にある場合にのみ使用できます」と出る)。タスクバーが左などにあると
  `ABM_SETSTATE` は無視され、`ABM_GETSTATE` も常に 0 を返す。反映されなかった場合は何も変更せず、
  その旨を警告する
- FR-5.2 変更前の状態を `%LOCALAPPDATA%\winq\taskbar-state.json` へ保存し、終了時に元へ戻す。強制終了に備え、
  `winq --restore-taskbar` で保存した状態へ戻せるようにする。`ABM_SETSTATE` はユーザー設定として永続化されるため、戻さないと残る
- FR-5.3 自動非表示でも、画面下端にマウスを置くとタスクバーは出てくる。
  これを完全に封じる `Taskbar.hidden` (`Shell_TrayWnd` を非表示にする) は副作用があるため、明示的に指定したときだけ使う

### FR-6 IPC と CLI

- FR-6.1 シェルごとに名前付きパイプ `\\.\pipe\winq-<シェル ID>` で IPC サーバーを持つ。
  1 接続 1 リクエスト。リクエストは JSON 1 行 (`{"cmd":"call","target":...,"function":...,"args":[...]}` / `list` / `reload` / `quit`)、
  応答は `OK\n<結果>` または `ERR\n<メッセージ>`。リクエストは GUI スレッドで処理し、5 秒で打ち切る。`PIPE_REJECT_REMOTE_CLIENTS`
- FR-6.2 シェルは `IpcHandler { target: "<名前>"; function f(arg: string) {...} }` で関数を公開する。
  引数は文字列で届く。型付きの引数は、`bool` なら `true`/`false`/`1`/`0`、数値なら数として解釈して渡す
  (そのまま渡すと JavaScript では `"false"` も真になるため)。型のない引数は文字列のまま。
  戻り値は文字列ならそのまま、オブジェクトや配列は JSON で返す
- FR-6.3 CLI `winqc`:
  ```
  winqc ipc list                       # 公開中のターゲットと関数の一覧
  winqc ipc call <target> <fn> [args]  # 関数の呼び出し (戻り値を標準出力へ)
  winqc reload                         # 再読み込み
  winqc quit                           # 終了
  winqc shells                         # 起動中のシェル ID の一覧
  winqc -c <name> ... / -p <path> ...  # 対象シェルの指定 (省略時は起動中のものが 1 つならそれ)
  ```
  winqc は Qt を使わない Win32 だけの小さなプログラムにする (キーを押すたびに起動されるため)。
  キーバインドなどから起動するときは、コンソールを作らない `winqcw` を使う (中身は同じで出力しない)。
  コンソールアプリを ShellExecute で起動するとコンソールのウィンドウが作られ、それが閉じるときに Windows が
  直前のウィンドウをアクティブに戻すため、winq が前面に出したランチャーからフォーカスが奪われる
- FR-6.4 呼び出し元 (例: emakiWM の `spawn winqcw ipc call launcher toggle`) は前面化の権利を持たないことが多い。
  このため前面化は `OverlayWindow.activate()` 側で回避策を使って行う (FR-3.3)

### FR-7 ユーティリティ

- FR-7.1 `Process`: コマンドを起動し、標準出力を行ごと (`onLine`) または JSON 行ごと (`onJson`) に受け取る。
  `running` で起動・停止し、終了コードを受け取れる。サービスで足りない機能を外部スクリプトで補うための仕組み。
  出力の文字コードは `encoding: Process.Utf8` (既定) または `Process.System` (Shift_JIS などの ANSI コードページ)
- FR-7.2 `Timer` (Qt 標準)、`SystemClock` (秒・分の境界に合わせて更新し、無駄に起きない)
- FR-7.3 `FileView`: ファイルを読み書きし、変更を監視する (JSON ならパース済みで受け取れる)。相対パスは `Paths.state` を基準にする。書き込みは置き換え (`QSaveFile`) で行う
- FR-7.4 `Paths`: `config` (シェルディレクトリ) / `state` / `cache` / ユーザーのホームなど
- FR-7.5 `Launch`: `ShellExecuteEx` によるファイル・URL・アプリの起動。AUMID を指定したストアアプリの起動
- FR-7.6 `Clipboard`: テキストの読み書き
- FR-7.7 `GlobalShortcut`: `RegisterHotKey` によるホットキー。emakiWM を使わない人向けで、emakiWM 利用時は使わなくてよい

### FR-8 サービス

各サービスは独立した QML モジュール (`import Winq.Services.Audio` など) とする。
使っていないサービスは初期化しない (購読されたときに初めて OS の通知を登録する)。

| サービス | 主な内容 | 実装 | Phase |
|---|---|---|---|
| `EmakiWM` | モニタ・ワークスペース・フォーカス窓の状態、コマンド送信。モニタごとの表示は `EmakiWMMonitor { screen: ... }` で宣言的に書く (関数呼び出しはバインディングで再評価されないため) | `\\.\pipe\emakiwm` の `subscribe` + コマンドごとの接続。切断時は自動で再接続 | 2 |
| `ActiveWindow` | 前面ウィンドウのタイトル・exe・クラス名。タイトル変更 (ブラウザのタブ切替など) にも追従する | `SetWinEventHook` (`EVENT_SYSTEM_FOREGROUND` / `EVENT_OBJECT_NAMECHANGE`)。WM に依存しない | 2 |
| `Audio` | 既定の出力 (`sink`)・入力 (`source`) の音量・ミュート (読み書き)、デバイス一覧。既定デバイスの切替は非公開 API (`IPolicyConfig`) が必要なため提供しない。アプリごとの音量 (`IAudioSessionManager2`) は後回し | Core Audio (`IMMDeviceEnumerator`, `IAudioEndpointVolume`) | 2 |
| `Media` | 現在のセッションのメディア情報・サムネイル (`artUrl` は data: URL)・再生操作・再生位置 | WinRT `GlobalSystemMediaTransportControlsSessionManager` | 2 |
| `Power` | バッテリー残量・充電状態・電源接続・省電力モード、`keepAwake` (オンの間は画面オフとスリープを防ぐ。電源要求 `PowerCreateRequest` を使い、プロセス全体で一つ持つので再読み込みをまたいで保たれる) | `GetSystemPowerStatus` + `RegisterPowerSettingNotification` | 2 |
| `Network` | 接続状態・種類・SSID・信号強度。Windows 11 24H2 以降は位置情報へのアクセスがオフだと SSID が取れない | `Windows.Networking.Connectivity`。信号強度は変化通知がないため Wi-Fi 接続中だけ 30 秒ごとに取得 | 2 |
| `SystemTheme` | アクセントカラー (7 段階)、ダーク/ライト (アプリ・システム別)、透明効果、壁紙のパス | WinRT `UISettings`、レジストリ、`SystemParametersInfo`。`WM_SETTINGCHANGE` で更新 | 2 |
| `Apps` | インストール済みアプリ一覧 (Win32 + ストアアプリ)、アイコン、起動 | `FOLDERID_AppsFolder` の列挙 (AUMID 付き) | 3 |
| `SystemStats` | CPU・メモリの使用率 | `GetSystemTimes` / `GlobalMemoryStatusEx` を一定間隔で取得 (変化の通知がないため) | 5 |
| `Notifications` | 通知の一覧・消去 | WinRT `UserNotificationListener` (package identity が必要) | 5 |
| `SystemTray` | 他のアプリのトレイアイコン (アイコン・ツールチップ・exe) とクリック (左・右・中・ダブル。通知バージョン 4 にも対応) | 自前の `Shell_TrayWnd` を Explorer のものより手前に置いて `Shell_NotifyIcon` を受け、すべての `WM_COPYDATA` を Explorer へ転送する (YASB 方式)。起動時に `TaskbarCreated` を送って既存のアイコンを取り込む。プロセス全体で一つ | 5 |
| `Bluetooth` | 無線のオン/オフ (読み書き)、ペアリング済みデバイスの一覧と接続状態、設定画面を開く。デバイスの接続・切断は公開 API がないため提供しない | WinRT `Windows.Devices.Radios` + `DeviceWatcher` (Aep、Classic と LE) | 5 |

- WinRT / COM のコールバックはワーカースレッドで受け、`QMetaObject::invokeMethod` で GUI スレッドへ渡してからプロパティを更新する
- ポーリングを避ける。OS の通知がないもの (CPU 使用率など) は、購読されている間だけ指定間隔で取得する

### FR-9 検索ユーティリティ

ランチャーそのものは提供せず、ランチャーを作るための部品だけを提供する。

- FR-9.1 `Fuzzy.match(query, text)` / `Fuzzy.filter(query, model, roles)`: fzf 風のあいまい一致とスコア付け、一致位置の取得
- FR-9.2 日本語対応: IME をオフにしたローマ字入力でかな・カナに一致させる (`memo` → 「メモ帳」)。
  漢字の読みへの一致は当面見送る (§11)。かな経由の一致は、かな 1 文字がローマ字 2 文字前後に当たるため、
  入力した文字数に合わせて点数を補正する。入力途中の末尾のローマ字 (`mem` の `m`) は外して照合する
- FR-9.3 `Frecency { store: "<名前>" }`: 選ばれた項目の利用頻度と最近の利用を記録し、スコアを返す。状態ディレクトリへ保存する
- FR-9.4 検索は大量の項目 (数千件) でも 1 打鍵 16ms 以内に返す。必要ならワーカースレッドで行う

### FR-10 画像プロバイダ

- FR-10.1 `image://icon/app/<AppsFolder の解析名>` / `image://icon/file/<パス>`: アプリ・ファイル・exe・ショートカットのアイコン
  (`IShellItemImageFactory`)。大きさは `sourceSize` で指定する
- FR-10.2 `image://icon/hwnd/<0x...>`: ウィンドウのアイコン (`WM_GETICON`)
- FR-10.3 取得したアイコンはメモリ上にキャッシュする

## 4. 非機能要件

- NFR-1 アイドル時の CPU 使用率 ≈ 0% (完全なイベント駆動。ポーリングは購読中のサービスだけ)
- NFR-2 メモリ: 標準的なバー 1 本 + オーバーレイ 1 つで 150MB 以下を目標とする
- NFR-3 `winqc ipc call` から `OverlayWindow` が表示されるまで 50ms 以内 (プロセス起動の時間を除く)
- NFR-4 ホットリロードは一般的なシェルで 500ms 以内に完了する
- NFR-5 管理者権限を必要としない
- NFR-6 強制終了しても、AppBar の領域とタスクバーの状態を `winq --restore-taskbar` で元に戻せる
- NFR-7 QML のエラーでランタイムを落とさない (エラー表示に留め、古い世代で動き続ける)

## 5. アーキテクチャ

```
┌─────────────────────────────────────────────────────────────┐
│ シェル (ユーザーの QML: 別リポジトリ / examples/)            │
│   shell.qml, Bar.qml, Launcher.qml, ...                     │
├─────────────────────────────────────────────────────────────┤
│ winq.exe (ランタイム)                                        │
│  [GUI スレッド] QGuiApplication + QQmlEngine                 │
│    core     : シェル解決・世代管理・ホットリロード・Variants   │
│    window   : PanelWindow / PopupWindow / OverlayWindow      │
│               (QQuickWindow + HWND の拡張スタイル・AppBar)    │
│    services : 各サービス (QML シングルトン)                    │
│    search   : Fuzzy / ローマ字かな変換 / Frecency             │
│  [IPC スレッド] \\.\pipe\winq-<id> (接続ごとに 1 本)           │
│  [ワーカー]   WinRT / COM のコールバック → GUI スレッドへ転送   │
└─────────────────────────────────────────────────────────────┘
        ▲ 名前付きパイプ                    │ 名前付きパイプ (subscribe)
        │                                   ▼
   winqc.exe (CLI) ◀── spawn ── emakiWM (キーバインド)
```

### 5.1 ディレクトリ構成 (予定)

```
winq/
├ CMakeLists.txt, CMakePresets.json
├ src/
│ ├ app/        winq.exe のエントリポイント
│ ├ cli/        winqc.exe
│ ├ core/       シェル解決・世代管理・IPC サーバー
│ ├ window/     ウィンドウ型
│ ├ services/   サービスごとのサブディレクトリ
│ └ search/
├ qml/          QML で書く補助部品 (Winq モジュールの一部)
├ examples/     サンプルシェル (bar, launcher, ...)
├ scripts/      build.ps1 など
└ docs/
```

QML モジュールは `qt_add_qml_module` で静的に登録する (`Winq`, `Winq.Services.<名前>`)。

### 5.2 ビルドと開発の流れ

- ソースは Windows 側のファイルシステムに置く。WSL から編集する場合は `/mnt/c/...` 経由で開く (WSL 側に置いたまま MSVC でビルドすると遅く不安定なため)
- ツールチェーン: Visual Studio 2022 Build Tools (MSVC) + Windows SDK (C++/WinRT を含む) + CMake + Ninja
- Qt: 6.12 LTS (2026-09 リリース。現時点の最新版で、かつ LTS)。aqtinstall 3.3.0 は 6.12 のリポジトリ構成に対応していないため、公式インストーラか公式リポジトリのアーカイブから導入する (README 参照)。CMake では `find_package(Qt6 6.12 REQUIRED)` とする。追加の依存は最小限にする
- `scripts/build.ps1` で configure・ビルド・実行をまとめ、WSL からは `powershell.exe -File scripts/build.ps1` で呼ぶ
- 開発中は `winq -p examples\bar` のように examples を直接起動し、ホットリロードで確認する
- 配置: `scripts/install.ps1` が release ビルドを `%LOCALAPPDATA%\Programs\winq` に置き、`windeployqt` で Qt の DLL と
  QML モジュール (examples と `scripts/deploy/imports.qml` が import するもの)、MSVC のランタイム DLL を同じ場所に集め、
  ユーザーの PATH に追加する。release の winq.exe は GUI アプリなので、一度きりの出力 (`--version`、エラー) のときだけ
  起動元のコンソールにつなぐ (出力がパイプやファイルに向いているときはそのまま使う)

### 5.3 QML API のイメージ

```qml
import QtQuick
import Winq
import Winq.Services.EmakiWM

ShellRoot {
    Taskbar { autoHide: true }

    Variants {
        model: Screens.all

        PanelWindow {
            required property var modelData
            screen: modelData
            anchors { top: true; left: true; right: true }
            implicitHeight: 32
            exclusiveZone: implicitHeight      // AppBar として 32px 確保
            color: "transparent"
            backdrop: Backdrop.Acrylic

            Row {
                Repeater {
                    model: EmakiWM.monitorFor(modelData).workspaces
                    Text { text: index + 1; font.bold: modelData.active }
                }
            }
        }
    }

    OverlayWindow {
        id: launcher
        visible: false
        // 中身はシェルが自由に書く (Apps / Fuzzy / Frecency を組み合わせる)
    }

    IpcHandler {
        target: "launcher"
        function toggle() { launcher.visible ? launcher.hide() : launcher.activate() }
    }
}
```

emakiWM 側:

```toml
[keybinds]
"$mod+d" = "spawn winqcw ipc call launcher toggle"
```

## 6. 既知の罠・エッジケース (実装時必読)

1. **Qt がウィンドウスタイルを上書きする**: `QWindow` の表示や flags の変更時に拡張スタイルが付け直されることがある。
   HWND が作られた後 (`QPlatformWindow` 生成後) に設定し、flags 変更のたびに再適用する
2. **AppBar の座標は物理ピクセル**: モニタごとに DPI が違うと、論理ピクセルとの変換を取り違えやすい。`WM_DPICHANGED` で再登録する
3. **AppBar の取り残し**: 強制終了で `ABM_REMOVE` されないと、作業領域が確保されたままになることがある。
   次回起動時と `--restore-taskbar` で、自分が登録した辺の状態を正す
4. **フォアグラウンドロック**: IPC 経由の前面化はほぼ必ず失敗する。FR-3.3 の回避策を使い、成功したかを確認してからフォーカス状態を更新する
5. **全画面判定**: `ABN_FULLSCREENAPP` は来ないことがある (ボーダーレス全画面のゲームなど)。
   必要ならフォアグラウンド窓のサイズとモニタの大きさを比べて補う
6. **Explorer の再起動**: タスクバーの自動非表示の設定と AppBar の登録が失われる。`TaskbarCreated` で設定し直す
7. **WinRT のアパートメント**: GUI スレッドは Qt が STA で初期化する。WinRT の非同期処理を GUI スレッドでブロックして待たない
8. **UIPI**: 管理者権限のウィンドウが前面のとき、前面化や `SendInput` は効かない (emakiWM と同じ制約)
9. **ホットリロード時の AppBar**: 世代を作り直すたびに AppBar を解除・登録すると、emakiWM が 2 回レイアウトし直してちらつく (FR-2.4)。
   Phase 1 では新しい世代のバーがいったん古いバーの下に積まれ、古い世代が破棄されると `ABN_POSCHANGED` で元の位置へ戻る
10. **`ABM_SETPOS` の通知ループ**: `ABM_SETPOS` は自分を含むすべての AppBar に `ABN_POSCHANGED` を送る。
    通知のたびに位置を設定し直すと無限に続くため、前回と同じ矩形なら `ABM_SETPOS` を呼ばない
11. **タスクバーが下部にないと自動非表示にできない**: FR-5.1 参照
12. **Qt の "invalid geometry" 警告**: AppBar として自分の領域を確保したパネルは作業領域の外に出るため、
    Qt のレンダーループが表示のたびに警告を出す。無害なのでメッセージハンドラで捨てている
13. **Explorer を待つ呼び出し**: `ABM_SETSTATE` などは Explorer の応答を同期的に待ち、Explorer や他のウィンドウが
    忙しいと数秒かかる (実測で 0.4〜6 秒)。起動時のタスクバーの自動非表示はワーカースレッドで行う
14. **`Process.h` というファイル名は使えない**: Windows はファイル名の大文字小文字を区別しないため、インクルードパスに
    `Process.h` があると C ランタイムの `<process.h>` を隠し、`<thread>` がコンパイルできなくなる
15. **WinRT のヘッダは Qt より先にインクルードする**: Qt のキーワードマクロ (`signals` / `slots` / `emit`) が
    WinRT のヘッダに入り込まないようにするため
16. **埋め込みの QML には file: の URL を付ける**: `QQmlComponent::setData` に独自スキームの URL を渡すと import の解決が
    非同期になり、すぐに `create()` できない。存在しなくてよいのでローカルファイルの URL を付ける
17. **QML の型ごとにメタオブジェクトが違う**: `Bar.qml` のように PanelWindow を元にした QML 型は、エンジン (世代) ごとに
    別のメタオブジェクトを持つ。ウィンドウの再利用で「同じ種類か」を比べるときは、`_QML` を含まない最初の祖先 (C++ クラス) で比べる
18. **自分の全画面オーバーレイで AppBar が隠れる**: 画面全体を覆う最前面のウィンドウ (ランチャー) を出すと、Explorer はそれを
    全画面アプリとみなして AppBar に `ABN_FULLSCREENAPP` を送る。前面ウィンドウが自分のプロセスのものなら無視する
19. **キーバインドからコンソールアプリを起動しない**: FR-6.3 の `winqcw` を参照
20. **トレイの中継では AppBar の共有メモリを作り直す**: `SHAppBarMessage` は `APPBARDATA` を、見つけたウィンドウのプロセス向けの共有
    メモリで渡す。自前の `Shell_TrayWnd` が見つかると winq 向けのハンドルになり、そのまま Explorer へ転送しても読めない
    (成功は返るが位置が反映されない)。Explorer 向けに `SHAllocShared` で作り直して転送し、返答を元の共有メモリへ書き戻す
21. **`FindWindow("Shell_TrayWnd")` は自前のトレイウィンドウを返しうる**: Explorer のタスクバーが必要な箇所は、winq のトレイ
    ウィンドウ (どのプロセスのものでも。目印のプロパティで判別) を除いて探す。除かないと二つの winq の間で転送がループする
. **`TaskbarCreated` に対するアプリの反応はまちまち**: Explorer は実際には再起動していないので、アプリの「追加」は重複として
    拒否される。それを受けて続きの手順をやめるアプリ (WireGuard) があるため、拒否された「追加」は「変更」として送り直して成功を返す。
    「変更」しか送らないアプリ (Windows セキュリティ) もあるため、知らないアイコンの「変更」も、アイコンが付いていれば追加として扱う。
    ただし「変更」にはクリック用のメッセージ番号がないので、その「変更」は Explorer へ転送したうえでアプリには一度だけ失敗を返し、
    「追加」し直してもらう (Windows セキュリティはこれで送り直す。Explorer 自身のシステムアイコンは送り直さないのでクリックできない)。
. **Explorer はタスクバーの Z 順を取り返す**: タスクバーの表示・自動非表示のたびに Explorer の `Shell_TrayWnd` が手前に来て、
    その間のアプリのメッセージは winq に届かない。`EVENT_OBJECT_REORDER` を見張ってすぐに手前を取り返す (1 秒ごとの確認も残す)。
    起動時の `TaskbarCreated` は、タスクバーの自動非表示の切替と重ならないよう 1.5 秒遅らせて送る

## 7. 実装フェーズ計画

### Phase 0: 骨組み
- CMake + MSVC + Qt のビルドが通り、`winq -p <dir>` で `shell.qml` の普通のウィンドウが出る
- `scripts/build.ps1` を WSL から呼べる

### Phase 1: ランタイムの最小構成
- `PanelWindow` (AppBar・DPI・スタイル)、`Screens` / `Variants`、ホットリロード (作り直し方式)、`Taskbar.autoHide`
- 完了条件: 時計だけのバーがモニタごとに出て、emakiWM のタイルがその下に収まる
- 状況 (2026-12-02): 実装済み。単一モニタ (100%) で、AppBar による作業領域の確保と解放 (上端の横バー・左端の縦バー)、
  タスクバーが下部にあるときの自動非表示と終了時の復元、emakiWM の追従、ホットリロード
  (失敗時は古い世代を維持)、終了時の後片付けを確認済み。複数モニタ・DPI 倍率の違うモニタ・全画面時の非表示・
  Explorer の再起動・`backdrop` は未確認

### Phase 2: バーとして使える段階
- サービス: `EmakiWM` / `Audio` / `Media` / `Power` / `Network` / `SystemTheme`、`SystemClock`、`Process`
- `examples/bar` を日常的に使い始める
- 状況 (2026-12-02): 実装済み。`ActiveWindow` を追加 (前面ウィンドウのタイトル表示用)。全サービスで実際の値が取れること、
  `examples/bar` が横 (上端) と縦 (左端、`vertical: true`) の両方で表示できることを確認済み。`Media` は Firefox の再生で
  状態・操作可否・長さ・サムネイル (PNG) の取得を確認。音量の書き込みは「現在値を書き戻す」形でのみ確認

### Phase 3: ランチャーを作れる段階
- `OverlayWindow` (前面化の回避策・IME)、`IpcHandler` + `winqc`、`Apps`、`Fuzzy` / ローマ字かな変換 / `Frecency`、画像プロバイダ
- `examples/launcher` を作り、emakiWM のキーバインドから開く
- 状況 (2026-12-02): 実装済み。winqc からの関数呼び出し・一覧・再読み込み・終了、二重起動の防止、ターミナルが前面にある
  状態から `winqc` で開いたランチャーがキーボードフォーカスを取れること (呼び出しから前面化まで約 150ms)、
  IME オフでのローマ字入力、`memo` でメモ帳が 1 位に来ること、Esc でフォーカスが元に戻ることを確認済み。
  `Apps` の一覧取得は debug ビルドで約 3 秒 (バックグラウンドで実行)

### Phase 4: ポップアップと仕上げ
- `PopupWindow`、`PersistentProperties`、世代をまたいだウィンドウの再利用、エラーのオーバーレイ表示、自動起動
- 状況 (2026-12-02): 実装済み。再読み込みの前後でバーの HWND が変わらず、作業領域も揺れないこと (中身だけの変更では
  32 のまま、高さの変更では 32 → 40 に直接変わる)、壊れたファイルの保存でバーが残ること、ポップアップが上端のバーでは下へ、
  下端のバーでは上へ開くこと、`PersistentProperties` の値が再読み込みをまたいで残ること、最初の読み込みに失敗したときの
  エラー表示と修正後の自動読み込み、ログファイル、自動起動の登録と解除を確認済み

### Phase 5: 難しい部分
- `Notifications` (スパースパッケージ)、`SystemTray`、`Bluetooth`、壁紙から配色を作る機能
- 状況 (2026-12-02): `Bluetooth` と `SystemTray` を実装済み。トレイは 12 個のアイコンの取り込み、テスト用アイコンへの左右クリックの
  伝達、トレイの中継を通した AppBar の動作を確認済み。通知は package identity が必要なため保留。壁紙からの配色は優先度を下げた

## 8. テスト戦略

- OS に依存しない部分 (シェル解決、Fuzzy、ローマ字かな変換、Frecency、IPC のプロトコル) は Qt Test で単体テストする
- ウィンドウ型・サービスは examples のシェルを使って手動で確認する。確認手順を `docs/` にチェックリストとして残す
- CI (GitHub Actions の windows-latest) でビルドと単体テストを回す

## 9. 参考プロジェクト

- Quickshell: https://quickshell.outfoxxed.me/
- Noctalia (Quickshell 製のシェル。完成品の UX の目標)
- Astal / AGS: https://aylur.github.io/astal/
- Zebar: https://github.com/glzr-io/zebar
- YASB Reborn: https://github.com/amnweb/yasb
- Seelen UI: https://github.com/eythaann/Seelen-UI
- Flow Launcher: https://github.com/Flow-Launcher/Flow.Launcher
- PowerToys Command Palette: https://learn.microsoft.com/windows/powertoys/command-palette/extensibility-overview
- emakiWM: Windows 向けスクロール型タイリング WM (連携先)

## 10. 用語の対応 (Quickshell 経験者向け)

| Quickshell | winq | 備考 |
|---|---|---|
| `PanelWindow` (layer-shell) | `PanelWindow` (AppBar) | `exclusiveZone` の意味は同じ |
| `PopupWindow` | `PopupWindow` | |
| `FloatingWindow` | `OverlayWindow` | 前面化の回避策と IME 制御を持つ |
| `Quickshell.screens` | `Screens.all` | |
| `IpcHandler` / `qs ipc call` | `IpcHandler` / `winqc ipc call` | |
| `DesktopEntries` | `Apps` | AppsFolder を列挙 |
| `Mpris` | `Media` | GSMTC |
| `Pipewire` | `Audio` | Core Audio |
| `Hyprland` | `EmakiWM` | |

## 11. 決定事項と未決事項

### 決定済み (2026-12-02)

- 漢字の読みへの一致 (migemo) は当面見送る。よく使われる SKK 辞書は GPL のため、MIT の本体には同梱できない。必要になったら、辞書を別途ダウンロードさせる方法などを検討する
- Qt は 6.12 LTS を使う。次の LTS が出るまでは 6.12 のパッチ版を追う

### 未決

1. **emakiWM へのコマンド追加**: `spawn winqcw ...` はプロセス起動のぶん遅れる。
   気になる場合は、emakiWM に「名前付きパイプへ直接メッセージを送る」コマンドを足すか
2. **シェルのマニフェスト** (`shell.toml`: 名前・必要な winq のバージョン・権限): 配布を考える段階で導入する
3. **縦バーでの文字表示**: 左右の縦バーでは、ウィンドウタイトルのような長い横書きの文字が幅 (48px 程度) に収まらず、
   はみ出した部分はウィンドウの端で切れる。Qt には縦書きのレイアウトがないため、次のような部品を標準 QML ライブラリ
   (Phase 4 頃) で用意するか検討する。どれもシェル側の QML だけで書けるので、ランタイムの変更は不要
   - 90° 回転した文字 (`rotation` + 幅と高さの入れ替え)。英数字向き
   - 1 文字ずつ縦に積む縦書き風の表示。日本語向き (英数字は回転させる)。Qt 6.12 にも縦書きのレイアウト
     (`writing-mode` 相当) はないが、`font.features: { "vert": 1 }` で縦書き用の字形 (「ー」の縦棒、句読点・括弧の位置) に
     切り替えられるので組み合わせる (フォントが `vert` に対応している必要がある。Yu Gothic・Meiryo は対応)
   - 省略 (`elide`) やスクロール表示。縦バーではタイトルの代わりにアイコンを出し、全文はポップアップで見せる、という使い分けも含める
