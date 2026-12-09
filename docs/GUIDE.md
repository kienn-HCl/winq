# winq でシェルを書く

winq は、QML で書いたファイルを実行して、バー・ランチャー・ウィジェットなどの「シェル」を Windows のデスクトップに出す基盤です。
このガイドは、シェルを書く人が手元に置いて参照するためのものです。設計の背景は [REQUIREMENTS.md](REQUIREMENTS.md) を参照してください。

- [1. 始め方](#1-始め方)
- [2. シェルの基本](#2-シェルの基本)
- [3. ウィンドウ](#3-ウィンドウ)
- [4. ユーティリティ](#4-ユーティリティ)
- [5. サービス](#5-サービス)
- [6. レシピ](#6-レシピ)
- [7. つまずきやすい点](#7-つまずきやすい点)

---

## 1. 始め方

### シェルのディレクトリ

シェルは 1 つのディレクトリで、エントリポイントは `shell.qml` です。同じディレクトリの `Bar.qml` などは、そのまま型として使えます (`Bar {}`)。

```
%USERPROFILE%\.config\winq\default\
├ shell.qml        ← エントリポイント
├ Bar.qml          ← Bar {} として使える
└ Launcher.qml
```

### 起動と終了

```powershell
winq                      # %USERPROFILE%\.config\winq\default\ を起動
winq -c mybar             # %USERPROFILE%\.config\winq\mybar\ を起動
winq -p C:\path\to\shell  # ディレクトリ (または .qml) を直接指定
winqc quit                # 終了 (複数起動していれば winqc -c <名前> quit)
winqc shells              # 起動中のシェルの一覧
winq -p <dir> --autostart on   # サインイン時に起動 (off で解除)
```

同じシェルは 1 つしか起動しません (2 つ目はすぐ終了します)。別のシェルなら同時に起動できます。

### ホットリロード

`.qml` / `.js` / `.mjs` / `qmldir` を保存すると、すぐに読み込み直します。

- 読み込みに失敗したときは、前の状態のまま動き続け、画面右上にエラーを表示します (クリックで消える)
- 読み込み直すと QML のオブジェクトは作り直されるため、プロパティの値は初期値に戻ります。残したい値は [`PersistentProperties`](#persistentproperties) に置きます
- バーなどのウィンドウは作り直さずに引き継ぐので、ちらつきません
- `winqc reload` で手動でも読み込み直せます

### ログ

`%LOCALAPPDATA%\winq\<シェル ID>\winq.log` に出ます (前回分は `winq.log.1`)。`console.log()` の出力もここに入ります。
シェル ID は `winqc shells` で確認できます。

### 最小のシェル

```qml
// shell.qml
import QtQuick
import Winq

ShellRoot {
    PanelWindow {
        anchors { top: true; left: true; right: true }
        implicitHeight: 28
        exclusiveZone: implicitHeight   // この分だけ他のウィンドウが避ける
        color: "#1e1e2e"

        Text {
            anchors.centerIn: parent
            color: "white"
            text: "hello winq"
        }
    }
}
```

---

## 2. シェルの基本

### QML と JavaScript

QML は「何を置くか」を宣言的に書く部分と、式・関数・シグナルハンドラを書く部分からできています。後者は JavaScript です。

```qml
Text {
    text: Media.title + " — " + Media.artist      // 式 (バインディング): 値が変わると自動で再計算
    MouseArea {
        anchors.fill: parent
        onClicked: Media.playPause()               // シグナルハンドラ
    }
}
```

`Text`・`Rectangle`・`Row`・`Column`・`Grid`・`Repeater`・`Image`・`MouseArea`・`Timer` などは Qt Quick の標準の型です。
`import QtQuick.Layouts` / `QtQuick.Controls` / `QtQuick.Effects` / `QtQuick.Shapes` も使えます。

### import

```qml
import QtQuick                       // Qt Quick の標準
import Winq                          // winq の基本 (ウィンドウ、ユーティリティ)
import Winq.Services.Audio           // サービスは 1 つずつ import する
```

### ShellRoot

シェルのルートに置く入れ物です。中にはウィンドウ・`Variants`・ユーティリティなど何でも置けます。
`Bar.qml` のように別ファイルに分けた部品のルートにも使えます。

### モニタごとに作る: Screens と Variants

`Variants` は、`model` の要素ごとに中身を 1 つずつ作ります。モニタの抜き差しにも追従します。
作られた中身は、`modelData` という名前のプロパティを宣言しておくと、その要素を受け取れます。

```qml
Variants {
    model: Screens.all

    PanelWindow {
        required property ShellScreen modelData
        screen: modelData
        anchors { top: true; left: true; right: true }
        implicitHeight: 28
        exclusiveZone: 28
    }
}
```

| `Screens` | |
|---|---|
| `all` | モニタの一覧 (`ShellScreen` のリスト) |
| `primary` | 主モニタ |

| `ShellScreen` | |
|---|---|
| `name` | デバイス名 (`\\.\DISPLAY1` など) |
| `model` | モニタの名前 |
| `geometry` / `x` / `y` / `width` / `height` | モニタ全体 (論理ピクセル) |
| `workArea` | 作業領域 (タスクバーやバーを除いた範囲) |
| `devicePixelRatio` | 拡大率 (1.0 = 100%) |
| `primary` | 主モニタか |

`model` には数値 (その数だけ作る) や配列も渡せます。

---

## 3. ウィンドウ

3 種類あります。共通のプロパティは次のとおりです。

| 共通 | |
|---|---|
| `visible` | 表示するか |
| `color` | 背景色。`"transparent"` で透過 |
| `implicitWidth` / `implicitHeight` | 大きさの指定 |
| `width` / `height` | 実際の大きさ (読み取り専用) |
| `screen` | 出すモニタ (`ShellScreen`)。省略時は主モニタ |
| `backdrop` | `ShellWindow.None` / `Mica` / `Acrylic` (Windows 11 の背景効果) |
| `contentItem` | 中身のルートのアイテム |

中に置いたアイテムは、ウィンドウいっぱいの `contentItem` の子になります (`anchors.fill: parent` が使えます)。
どのウィンドウもタスクバーや Alt+Tab には出ません。

### PanelWindow — 画面端に張り付くウィンドウ

バーやドックに使います。

| | |
|---|---|
| `anchors { top; bottom; left; right }` | 張り付く辺。向かい合う 2 辺を指定するとその方向に伸びる |
| `margins { top; bottom; left; right }` | 辺からの余白 |
| `exclusiveZone` | 正の値なら、その分だけ作業領域を確保する (最大化したウィンドウや emakiWM のタイルが避ける) |
| `layer` | `PanelWindow.Top` (既定、最前面) / `Normal` / `Bottom` (デスクトップウィジェット向け) |
| `hideOnFullscreen` | 全画面のアプリが出たら隠れる (既定 `true`) |
| `fullscreenIgnore` | 全画面でも隠れないプログラムの一覧 (既定 `["SnippingTool.exe", "ScreenClippingHost.exe"]`。画面キャプチャの切り取り画面など) |

```qml
// 上端の横バー
anchors { top: true; left: true; right: true }
implicitHeight: 32
exclusiveZone: 32

// 左端の縦バー
anchors { left: true; top: true; bottom: true }
implicitWidth: 48
exclusiveZone: 48

// 右下に浮かぶウィジェット (作業領域は確保しない)
anchors { right: true; bottom: true }
margins { right: 16; bottom: 16 }
implicitWidth: 200; implicitHeight: 120
layer: PanelWindow.Bottom
```

全画面のアプリが終わったことを Explorer が知らせないことがあるため、隠れている間は winq 自身も前面のウィンドウを確かめ、全画面のものがなくなれば表示し直します。

`exclusiveZone` は、1 つの辺に張り付いているとき (上端なら `top` だけ、または `top` + `left` + `right`) に働きます。

### PopupWindow — 別のアイテムに紐づくウィンドウ

バーのボタンから開くメニューやパネルに使います。既定では非表示で、`visible: true` で開きます。

| | |
|---|---|
| `anchor.item` | 紐づけるアイテム (例: バーのボタン) |
| `anchor.edges` | そのアイテムのどこを起点にするか (`Edges.Top` / `Bottom` / `Left` / `Right` の組み合わせ。指定しない軸は中央) |
| `anchor.gravity` | 起点からどちらへ広がるか (同上) |
| `anchor.margin` | 起点からの距離 (既定 4) |
| `anchor.bounds` | このアイテムの範囲内に収める (画面に加えて)。バーから生えるパネルを、バーのまっすぐな辺の範囲に留めるときなどに使う |
| `grabFocus` | キーボードフォーカスを取る。外をクリックすると `dismissed()` が来る |

画面からはみ出す向きは自動で反転し、それでも収まらなければ画面内に押し込みます。

```qml
Rectangle { id: button; /* バーの中のボタン */ }

PopupWindow {
    id: menu
    anchor.item: button
    anchor.edges: Edges.Bottom | Edges.Left     // ボタンの左下から
    anchor.gravity: Edges.Bottom | Edges.Right  // 右下へ広がる
    implicitWidth: 240
    implicitHeight: 160
    grabFocus: true
    onDismissed: visible = false
    color: "#f0313244"
}
```

縦バーのボタンから右へ開くなら `anchor.edges: Edges.Right` / `anchor.gravity: Edges.Right` です。

### OverlayWindow — 呼び出して前面に出すウィンドウ

ランチャーや OSD に使います。起動時に作っておき、呼ばれたらすぐ出ます。

| | |
|---|---|
| `activate()` | 表示してキーボードフォーカスを取る (他のアプリが前面でも取れる) |
| `hide()` / `toggle()` | 隠す / 切り替える |
| `fill` | `true` (既定): 画面全体を覆う。`false`: `implicitWidth` × `implicitHeight` で中央に出す |
| `screenFromCursor` | マウスカーソルのあるモニタに出す |
| `imeEnabled` | `false` で IME をオフにする (ローマ字で検索させたいとき) |
| `clickThrough` | 入力をすべて下のウィンドウへ通す (OSD 向け) |
| `active` | フォーカスを持っているか |
| `deactivated()` | 表示中にフォーカスを失った (外をクリックした) |

```qml
OverlayWindow {
    id: launcher
    screenFromCursor: true
    color: "#66000000"            // 画面を暗くする
    onDeactivated: hide()

    Rectangle {
        anchors.centerIn: parent
        width: 600; height: 400; radius: 12
        TextInput { id: input; focus: true; /* ... */ }
    }
}
```

開くときは `launcher.activate()` のあとに `input.forceActiveFocus()` を呼ぶと、入力欄にすぐ打てます。
外から開くには [`IpcHandler`](#ipchandler) を使います。

---

## 4. ユーティリティ

すべて `import Winq` で使えます。

### IpcHandler

中に書いた関数を、`winqc ipc call <target> <関数> [引数...]` で外から呼べるようにします。キーバインドから呼ぶのが主な使い道です。

```qml
IpcHandler {
    target: "launcher"
    function toggle() { launcher.visible ? launcher.hide() : root.openLauncher() }
    function setVolume(percent: int) { Audio.sink.volume = percent / 100 }
    function status(): string { return Media.title }
}
```

```powershell
winqc ipc list                              # 公開している関数の一覧
winqc ipc call launcher toggle
winqc ipc call launcher setVolume 30
winqcw ipc call launcher toggle             # コンソールを作らない版 (キーバインドからはこちら)
```

- 引数は文字列で届きます。`bool` (`true`/`false`/`1`/`0`)・`int`・`real` の型を付けた引数は変換して渡されます
- 戻り値は、文字列ならそのまま、オブジェクトや配列なら JSON で `winqc` に表示されます
- **キーバインドやショートカットからは `winqcw` を使ってください**。`winqc` はコンソールアプリなので、起動したときにできるコンソールが閉じると、前面に出したウィンドウからフォーカスが奪われます

emakiWM のキーバインドの例:

```toml
"$mod+d" = "spawn winqcw ipc call launcher toggle"
```

### Process

外部コマンドを実行し、出力を受け取ります。サービスにない情報を外部コマンドで補うときに使います。

| | |
|---|---|
| `command` | `["program", "arg1", ...]` |
| `running` | `true` で起動、`false` で停止 |
| `workingDirectory` | 作業ディレクトリ |
| `jsonLines` | `true` なら、JSON として読める行ごとに `json` が来る |
| `encoding` | `Process.Utf8` (既定) / `Process.System` (Shift_JIS などで出力するコマンド向け) |
| `write(text)` / `closeStdin()` | 標準入力へ書く / 閉じる |
| シグナル | `line(text)`・`errorLine(text)`・`json(value)`・`started()`・`exited(exitCode, crashed)` |

```qml
Process {
    id: cpuQuery
    command: ["powershell", "-NoProfile", "-Command", "(Get-CimInstance Win32_Processor).LoadPercentage"]
    onLine: text => cpu.text = text + "%"
}
Timer { interval: 5000; running: true; repeat: true; triggeredOnStart: true; onTriggered: cpuQuery.running = true }
```

### SystemClock

時刻。`precision` の境界 (時・分・秒) でだけ更新されるので、無駄に動きません。

```qml
SystemClock { id: clock; precision: SystemClock.Minutes }
Text { text: Qt.formatDateTime(clock.date, "MM/dd (ddd) hh:mm") }
```

`date`・`hours`・`minutes`・`seconds` が読めます。

### PersistentProperties

ホットリロードをまたいで値を残します。`reloadableId` が同じものに引き継がれます。

```qml
PersistentProperties {
    id: ui
    reloadableId: "ui"
    property bool trayExpanded: false
}
```

オブジェクトへの参照は引き継がれません (読み込み直すと別のオブジェクトになるため)。

### Taskbar

```qml
Taskbar { autoHide: true }
```

起動中だけ Windows のタスクバーを自動的に隠し、終了すると元に戻します。
Windows 11 ではタスクバーが画面下部にあるときしか自動的に隠せません (左などにあると何も起きず、ログに警告が出ます)。
強制終了などで戻らなかったときは `winq --restore-taskbar` で戻せます。

### FileView

テキストや JSON のファイルを読み書きします。外からの変更 (手で書き換えたときなど) にも追従します。
相対パスは `Paths.state` (シェルごとのデータ置き場) を基準にします。

| | |
|---|---|
| `path` | ファイルのパス |
| `text` / `json` | 中身 (`json` は JSON として読めなければ undefined) |
| `exists` | ファイルがあるか |
| `write(text)` / `writeJson(value)` | 書き込む (途中で失敗しても壊れたファイルが残らないよう、置き換えで書く) |
| `reload()` | 読み直す |
| `watch` | 外からの変更に追従するか (既定 `true`) |

```qml
FileView { id: settings; path: "settings.json" }

readonly property string theme: settings.json ? settings.json.theme : "dark"
function setTheme(name) { settings.writeJson({ theme: name }) }
```

### Paths

| | |
|---|---|
| `config` / `configUrl` | シェルのディレクトリ |
| `state` | シェルごとのデータ置き場 (`%LOCALAPPDATA%\winq\<シェル ID>`)。履歴やキャッシュはここへ |
| `home` | ユーザーのホーム |
| `shellId` | シェル ID |

シェルのディレクトリ (git で管理する想定) には書き込まず、`state` を使ってください。

### Fuzzy と Frecency — 検索と並べ替え

ランチャー向けの部品です。

```qml
// 文字列の配列、またはオブジェクトの配列 (keys で調べるフィールドを指定) を検索・並べ替え
const results = Fuzzy.filter(query, Apps.apps, ["name"])
// → [{ item, score, key, positions }, ...]  score の高い順。positions は一致した文字の位置
```

- あいまい一致 (`vsc` → Visual Studio Code)。空白で区切った語はすべて一致する必要がある
- 大文字・小文字、全角・半角、カタカナ・ひらがなを区別しない
- IME をオフにしたローマ字でかなに一致する (`memo` → メモ帳、`peinto` → ペイント)
- `Fuzzy.score(query, text)`・`Fuzzy.match(query, text)`・`Fuzzy.toKana("memo")` もある

```qml
Frecency { id: history; store: "launcher" }   // Paths.state に保存される
history.record(app.id)                        // 選ばれたら記録
history.score(app.id)                         // よく・最近使ったものほど大きい (未使用は 0)
```

並べ替えの例: `score + 25 * Math.log(1 + history.score(key))`

### アイコン

`Image` の `source` に次の URL を指定すると、Windows のアイコンを表示できます。`sourceSize` で大きさを指定し、`asynchronous: true` を付けてください。

| URL | |
|---|---|
| `image://icon/app/<id>` | アプリ (`Apps.apps` の `icon` にそのまま入っている) |
| `image://icon/file/<パス>` | ファイル・exe・ショートカット |
| `image://icon/hwnd/<0x...>` | ウィンドウ |

```qml
Image { source: app.icon; sourceSize: Qt.size(32, 32); asynchronous: true }
```

---

## 5. サービス

システムの状態を読むためのシングルトンです。`import Winq.Services.<名前>` で使います。
**最初に参照されたときに動き始める** ので、使わないサービスは何もしません。

### EmakiWM

emakiWM (Windows 向けのスクロール型タイリング WM) の状態とコマンド。emakiWM が起動・再起動しても自動で再接続します。

| `EmakiWM` | |
|---|---|
| `connected` | emakiWM につながっているか |
| `monitors` | モニタごとの状態のリスト |
| `activeMonitor` / `focusedWindow` / `overview` / `version` | |
| `state` | emakiWM の状態 JSON そのもの |
| `send(command)` | コマンドを送る (`emakiwmc` と同じ書き方)。返答は `commandFinished(command, reply)` |
| `focusWindow(hwnd)` | ウィンドウをフォーカスする |

モニタごとの表示には `EmakiWMMonitor` を使います (状態が変わると自動で更新されます)。

```qml
EmakiWMMonitor { id: wm; screen: modelData }     // modelData: ShellScreen

Repeater {
    model: wm.workspaces                           // [{ index, active, empty, windows: [{ hwnd, title }] }]
    Rectangle {
        required property var modelData
        color: modelData.active ? "white" : "gray"
        MouseArea {
            anchors.fill: parent
            // workspace <番号> <モニタ> は 1 始まり (emakiWM 0.5.0 以降)
            onClicked: EmakiWM.send("workspace " + (modelData.index + 1) + " " + (wm.index + 1))
        }
    }
}
```

`EmakiWMMonitor` には `valid`・`index`・`active`・`activeWorkspace`・`workspaces` があります。
管理中のウィンドウ一覧は `EmakiWM.send("windows")` の返答 (`reply.windows`) で取れます。

### ActiveWindow

前面のウィンドウ。タイトルの変化 (ブラウザのタブ切替など) にも追従します。WM に依存しません。

`title`・`exe` (例 `firefox.exe`)・`exePath`・`className`・`hwnd`

`menuOpen` は、どこかで標準のポップアップメニュー (トレイアイコンの右クリックメニューなど) が開いている間 `true` になります。メニューを開いている間はポップアップを閉じない、といった用途に使います ([トレイアイコンを畳んでおく](#トレイアイコンを畳んでおく))。

### Audio

既定の出力 (`sink`) と入力 (`source`)。

| `Audio.sink` / `Audio.source` | |
|---|---|
| `volume` | 0.0〜1.0。書き込むと変わる |
| `muted` | 書き込むと変わる |
| `name` / `id` / `available` | |

`Audio.sinks` / `Audio.sources` はデバイスの一覧 (`[{ id, name, isDefault }]`)。
`Audio.setDefaultSink(id)` / `Audio.setDefaultSource(id)` で既定のデバイスを切り替えます (Windows の非公開のインターフェース `IPolicyConfig` を使います。EarTrumpet などと同じ方法です)。

`Audio.sessions` は、既定の出力デバイスで音を扱っているアプリの一覧です (Windows の音量ミキサーと同じもの)。アプリの増減に追従します。

| `Audio.sessions` の各要素 | |
|---|---|
| `name` | 表示名 (アプリが付けた名前、なければ実行ファイルの説明、なければファイル名) |
| `icon` | アプリのアイコン (`Image.source` にそのまま使える) |
| `active` | いま音を出している |
| `system` | システムの音 (System Sounds) |
| `volume` / `muted` | 書き込むと変わる |
| `processId` / `exePath` / `id` | |

```qml
// 音を出しているアプリだけ
Column {
    Repeater {
        model: Audio.sessions
        Row {
            required property var modelData
            visible: modelData.active && !modelData.system
            spacing: 8
            Image { source: modelData.icon; sourceSize: Qt.size(20, 20) }
            Text { text: modelData.name + " " + Math.round(modelData.volume * 100) + "%" }
        }
    }
}
```

```qml
Text {
    text: (Audio.sink.muted ? "🔇 " : "🔊 ") + Math.round(Audio.sink.volume * 100)
    MouseArea {
        anchors.fill: parent
        onClicked: Audio.sink.muted = !Audio.sink.muted
        onWheel: wheel => Audio.sink.volume += wheel.angleDelta.y > 0 ? 0.02 : -0.02
    }
}
```

### Media

再生中のメディア (メディアキーが操作する対象)。

| | |
|---|---|
| `available` / `appId` / `playerCount` | |
| `title` / `artist` / `album` | アプリが渡した値 (ブラウザでは空のことがある) |
| `artUrl` | ジャケット画像 (data: URL。`Image.source` にそのまま使える) |
| `status` / `playing` | `"playing"`・`"paused"`・`"stopped"` など |
| `canPlay` / `canPause` / `canNext` / `canPrevious` / `canSeek` | |
| `position` / `length` | 秒。`position` はたまにしか更新されないので、再生中は `positionUpdatedAt` からの経過時間を足して表示する |
| `playPause()` / `play()` / `pause()` / `next()` / `previous()` / `seek(seconds)` | |

### Power

| | |
|---|---|
| `hasBattery` / `percent` (-1 = 不明) / `pluggedIn` / `charging` / `secondsRemaining` / `batterySaver` | |
| `keepAwake` | `true` の間、画面が消えることとスリープを防ぐ。書き込みで切り替え。ホットリロードをまたいで保たれ、winq の終了で解除される |
| `designCapacity` / `fullCapacity` | 設計容量と満充電容量 (mWh。0 = 不明) |
| `health` | 電池の状態 (満充電容量 / 設計容量、%。-1 = 不明) |
| `cycleCount` | 充放電回数 (-1 = 不明) |
| `rate` | 充放電の電力 (W。放電中は負)。変化の通知がないので、表示している間は `refresh()` を定期的に呼ぶ |
| `powerMode` | 電源モード (`"efficiency"` / `"balanced"` / `"performance"`)。書き込むと変わる (設定アプリと同じ非公開の関数を使う)。電源接続時とバッテリー駆動時で別々に保存され、いまの状態のほうが変わる |

```qml
Timer { interval: 5000; repeat: true; running: page.visible; onTriggered: Power.refresh() }
Text { text: Math.abs(Power.rate).toFixed(1) + " W" }
```

### Network

`connected`・`connectivity` (`"none"` / `"local"` / `"constrained"` / `"internet"`)・`type` (`"wifi"` / `"ethernet"` / `"cellular"` / `"other"` / `"none"`)・`name`・`ssid`・`signalBars` (0〜5)

Windows 11 24H2 以降は、位置情報へのアクセスがオフだと `ssid` が空になります。

`details` はインターネット接続に使っているアダプターの情報です: `{ adapter, ipv4, ipv6, gateway, mac, linkSpeed }` (`linkSpeed` は Mbps)。

**Wi-Fi**

| | |
|---|---|
| `wifiAvailable` | Wi-Fi のアダプターがある |
| `wifiEnabled` | Wi-Fi がオン。書き込むと切り替わる (クイック設定の Wi-Fi と同じ) |
| `wifiNetworks` | 周りのネットワーク (`[{ ssid, signal, secured, connected, known, auth }]`)。接続中が先頭、あとは電波の強い順。`signal` は 0〜100、`known` は保存済み |
| `wifiError` | 一覧が取れない理由。`"location"` は位置情報へのアクセスがオフ (Windows 11 24H2 以降) |
| `connectingTo` | 接続中の SSID |
| `scan()` | 探し直す (Windows が間引くことがある)。終わると `wifiNetworks` が更新される |
| `connectWifi(ssid, password)` | 接続する。保存済みとパスワードのないネットワークは `password` 不要。新しい WPA2/WPA3 パーソナルのネットワークはパスワードを渡す (プロファイルを保存し、接続に失敗したら消す)。エンタープライズなどは非対応で `false` が返る |
| `disconnectWifi()` | 切断する |
| `wifiConnected(ssid)` / `wifiConnectFailed(ssid, reason)` | 接続の結果 |

```qml
ListView {
    model: Network.wifiNetworks
    delegate: Text {
        required property var modelData
        text: modelData.ssid + (modelData.connected ? " (接続中)" : "")
        MouseArea {
            anchors.fill: parent
            onClicked: if (modelData.known) Network.connectWifi(modelData.ssid)
        }
    }
    Component.onCompleted: Network.scan()
}
```

### SystemTheme

`accent`・`accentLight1`〜`3`・`accentDark1`〜`3` (アクセントカラー)・`darkMode` (アプリ)・`systemDarkMode` (タスクバーなど)・`transparencyEffects`・`wallpaper`・`wallpaperUrl`

### Apps

インストール済みアプリ (スタートメニューの「すべてのアプリ」と同じ。ストアアプリを含む)。

| | |
|---|---|
| `apps` | `[{ id, name, icon }]` |
| `loading` | 一覧の取得中か (起動直後は数秒かかる) |
| `refresh()` | 一覧を取り直す (ランチャーを開くたびに呼んでよい。変化がなければ `apps` は変わらない) |
| `launch(id)` | 起動する |

### FileSearch

Windows Search のインデックスから、名前でファイルとフォルダーを探します。インデックスに入っている場所 (既定ではユーザーのフォルダーなど。「インデックスのオプション」で変えられる) だけが対象です。

| | |
|---|---|
| `search(text)` | 探す。空白で区切った語がすべて名前に含まれるものを、更新日時の新しい順に返す。裏で動き、新しい `search` は古いものを置き換える。空文字なら結果を空にする |
| `results` | `[{ path, name, folder, isDir, icon }]` (`icon` は `Image` の `source` にそのまま使える) |
| `query` | `results` がどの語の結果か |
| `busy` | 検索中か |
| `error` | 失敗した理由 (Windows Search のサービスが止まっているなど)。成功したら空 |
| `limit` | 最大件数 (既定 100) |
| `open(path)` | 既定のアプリで開く |
| `reveal(path)` | エクスプローラーでフォルダーを開き、そのファイルを選んだ状態にする |

打つたびに呼ぶ場合は、少し待ってから呼ぶと無駄な問い合わせが減ります。

```qml
Timer { id: delay; interval: 120; onTriggered: FileSearch.search(input.text) }
TextInput { id: input; onTextChanged: delay.restart() }
ListView { model: FileSearch.results /* delegate で modelData.name・modelData.folder など */ }
```

### SystemStats

CPU とメモリの使用率。Windows には変化の通知がないので、`interval` (既定 2000 ms) ごとに取得します。

`cpu` (0.0〜1.0)・`memory` (0.0〜1.0)・`memoryUsedGiB`・`memoryTotalGiB`・`interval`

### Bluetooth

`available`・`enabled` (書き込むと無線のオン/オフ)・`devices` (ペアリング済み `[{ id, name, connected, kind }]`)・`connectedCount`・`openSettings()`

デバイスの接続・切断はできません (`openSettings()` で設定画面を開いてください)。

### SystemTray

他のアプリのトレイアイコン。

| | |
|---|---|
| `items` | `[{ key, tooltip, icon, exe }]` (`icon` は `Image.source` にそのまま使える) |
| `click(key, button, x, y)` | `button`: `"left"`・`"right"` (アプリのメニュー)・`"middle"`・`"double"`。`x`・`y` はクリック位置 (省略可) |

```qml
Repeater {
    model: SystemTray.items
    Image {
        required property var modelData
        width: 16; height: 16
        source: modelData.icon
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: mouse => {
                const p = mapToGlobal(mouse.x, mouse.y)
                SystemTray.click(parent.modelData.key, mouse.button === Qt.RightButton ? "right" : "left", p.x, p.y)
            }
        }
    }
}
```

制限: Windows のシステムアイコン (音量・ネットワークなど) は、表示されてもクリックに反応しないことがあります。

---

## 6. レシピ

完成した例は [`examples/bar`](../examples/bar/shell.qml) (横・縦を切り替えられるバー) と [`examples/launcher`](../examples/launcher/shell.qml) (ランチャー) にあります。

### バーを横・縦で切り替えられるようにする

```qml
ShellRoot {
    id: root
    property bool vertical: true
    readonly property int thickness: vertical ? 48 : 32

    Variants {
        model: Screens.all
        PanelWindow {
            required property ShellScreen modelData
            screen: modelData
            anchors { top: true; left: true; right: !root.vertical; bottom: root.vertical }
            implicitWidth: root.thickness
            implicitHeight: root.thickness
            exclusiveZone: root.thickness

            Grid {
                // 縦なら 1 列、横なら 1 行
                columns: root.vertical ? 1 : 0
                rows: root.vertical ? 0 : 1
                spacing: 8
                // ...
            }
        }
    }
}
```

縦バーで長い文字 (ウィンドウのタイトルなど) を出すときは、`rotation: 90` で回すか、省略 (`elide`) します。
Qt には縦書きのレイアウトがありません。1 文字ずつ縦に並べるなら `font.features: { "vert": 1 }` で縦書き用の字形になります。

### スリープ防止のボタン

```qml
Text {
    text: "☕"
    opacity: Power.keepAwake ? 1 : 0.35
    MouseArea { anchors.fill: parent; onClicked: Power.keepAwake = !Power.keepAwake }
}
```

### トレイアイコンを畳んでおく

バーにはボタンだけ置き、アイコンは `PopupWindow` に並べます。

```qml
Text {
    id: trayButton
    text: "⋯"
    MouseArea { anchors.fill: parent; onClicked: trayPopup.visible = !trayPopup.visible }
}

PopupWindow {
    id: trayPopup
    anchor.item: trayButton
    anchor.edges: Edges.Right
    anchor.gravity: Edges.Right
    implicitWidth: 160
    implicitHeight: icons.implicitHeight + 16
    grabFocus: true
    onDismissed: visible = false
    color: "#f0313244"

    Grid {
        id: icons
        x: 8; y: 8
        columns: 6
        spacing: 8
        Repeater { model: SystemTray.items; /* アイコン (5 章の SystemTray の例) */ }
    }
}
```

一部のアイコンだけバーに出すなら、`SystemTray.items.filter(i => i.exe === "wireguard.exe")` のように `exe` で絞り込みます。

### ランチャー

骨組みは次のとおりです。全体は [`examples/launcher`](../examples/launcher/shell.qml) を参照してください。

```qml
Frecency { id: history; store: "launcher" }

function open() {
    input.text = ""
    Apps.refresh()
    launcher.activate()
    input.forceActiveFocus()
}

IpcHandler {
    target: "launcher"
    function toggle() { launcher.visible ? launcher.hide() : open() }
}

OverlayWindow {
    id: launcher
    screenFromCursor: true
    imeEnabled: false
    onDeactivated: hide()

    TextInput {
        id: input
        onTextChanged: list.model = Fuzzy.filter(text, Apps.apps, ["name"])
                                         .map(m => Object.assign(m, { rank: m.score + 25 * Math.log(1 + history.score(m.item.id)) }))
                                         .sort((a, b) => b.rank - a.rank)
        Keys.onEscapePressed: launcher.hide()
        Keys.onReturnPressed: {
            const app = list.model[list.currentIndex].item
            history.record(app.id)
            launcher.hide()
            Apps.launch(app.id)
        }
        Keys.onUpPressed: list.decrementCurrentIndex()
        Keys.onDownPressed: list.incrementCurrentIndex()
    }
    ListView { id: list; /* delegate に Image { source: modelData.item.icon } など */ }
}
```

emakiWM から開く: `"$mod+d" = "spawn winqcw ipc call launcher toggle"`

### 定期的に外部コマンドの結果を表示する

```qml
Process {
    id: weather
    command: ["curl", "-s", "wttr.in/?format=%t"]
    onLine: text => temp.text = text
}
Timer { interval: 600000; running: true; repeat: true; triggeredOnStart: true; onTriggered: weather.running = true }
```

---

## 7. つまずきやすい点

**関数呼び出しはバインディングで再計算されない**
`text: EmakiWM.monitorFor(modelData).activeWorkspace` のように関数の戻り値を使うと、状態が変わっても更新されません。
プロパティを読む形 (`EmakiWMMonitor { screen: modelData }` の `activeWorkspace`) を使ってください。

**サービスは最初に参照したときに動き始める**
起動直後にはまだ値がないことがあります。表示はバインディングで書けば、値が来た時点で更新されます。

**オブジェクトのスプレッド構文 (`{ ...obj }`) は使えない**
QML の JavaScript は、配列や関数呼び出しのスプレッド (`[...a]`・`f(...args)`) は使えますが、オブジェクトのスプレッドは構文エラーになります。
`Object.assign({}, obj, { key: value })` を使ってください。

**ShellRoot の直下では `parent` が使えない**
`ShellRoot` やウィンドウはアイテムではないため、子から `parent.foo` で参照できません。`id` を付けて参照してください (`id: root` → `root.foo`)。

**監視されるのは `.qml` / `.js` / `.mjs` / `qmldir` だけ**
画像などを差し替えたときは、QML ファイルを保存し直すか `winqc reload` を実行してください。
シェルのディレクトリにログやキャッシュを書いても読み込み直しは起きませんが、置き場所は `Paths.state` にしてください。

**キーバインドからは `winqcw`**
`winqc` だと、開いたランチャーが一瞬で閉じることがあります ([IpcHandler](#ipchandler) を参照)。

**`exclusiveZone` は 1 つの辺に張り付いたときだけ**
4 辺すべてや、向かい合う 2 辺だけ (`left` + `right` のみ) を指定すると、作業領域は確保されません。

**同じシェルは 1 つしか動かない**
起動しても何も起きないときは、すでに動いていないか `winqc shells` で確認してください。

**うまく動かないときは**
`winq.log` を見てください。QML のエラー (行番号付き) や、各サービスの警告が出ます。
トレイのアイコンが出ない・クリックが効かないときは、環境変数 `WINQ_TRAY_DEBUG=1` を付けて起動すると、受け取ったトレイのメッセージがログに出ます。
