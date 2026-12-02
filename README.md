# winq

Windows 向けの宣言的シェル基盤。QML でバー・ランチャー・ウィジェットを書き、`winq` で実行する。

winq 自身はバーやランチャーを持たない。ウィンドウ型 (画面端に張り付くパネルなど)・サービス (音量・メディア・WM の状態など)・ユーティリティを QML の型として提供し、その上のシェルはユーザーが書く (`examples/` にサンプルがある)。

> 開発初期。画面端のパネル・ポップアップ・オーバーレイ、ホットリロード、各種サービス (WM 連携・音量・メディア・電源・ネットワーク・Bluetooth・トレイなど)、ランチャー用の部品まで実装済み。シェルの書き方は [docs/GUIDE.md](docs/GUIDE.md)、設計は [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) を参照。

## 使い方

```powershell
winq -p <ディレクトリ or .qml>   # シェルを直接指定して起動
winq -c <name>                  # %USERPROFILE%\.config\winq\<name>\shell.qml を起動
winq                            # %USERPROFILE%\.config\winq\default\shell.qml を起動
winq --restore-taskbar          # 強制終了などで残ったタスクバーの設定を元に戻す
winq -p <dir> --autostart on    # サインイン時に起動する (off で解除)
```

起動中のシェルは `winqc` で操作する (シェルの `IpcHandler` で公開した関数を呼べる):

```powershell
winqc ipc list                              # 公開中の関数の一覧
winqc ipc call launcher toggle              # 関数を呼ぶ
winqc -p examples\launcher ipc call launcher toggle   # シェルが複数起動しているときは -c / -p で指定
winqc reload / winqc quit / winqc shells
winqcw ipc call launcher toggle             # コンソールを作らない版。キーバインドからはこちら (出力なし)
```

## サンプル

- `examples/bar`: ワークスペース (emakiWM)・前面ウィンドウのタイトル・メディア・音量・ネットワーク・バッテリー・時計のバー。
  `vertical: true` で左端の縦バーになる
- `examples/launcher`: アプリと emakiWM のウィンドウを一緒に検索するランチャー (ローマ字でかなに一致)。
  emakiWM のキーバインドから開く: `"$mod+d" = "spawn winqcw -p <このディレクトリ> ipc call launcher toggle"`

## ビルド

### 必要なもの

- Visual Studio 2022 Build Tools (「C++ によるデスクトップ開発」ワークロード。MSVC と Windows SDK)
- CMake 3.28 以降、Ninja
- Qt 6.12 (MSVC 2022 64-bit)。既定の場所は `C:\Qt\6.12.1\msvc2022_64`。別の場所に置いた場合は環境変数 `WINQ_QT_DIR` で指定する

Qt 6.12 は、aqtinstall 3.3.0 ではリポジトリ構成の変更により入れられない。
`scripts/install-qt.ps1` が Qt の公式リポジトリから必要なものだけを取得して `C:\Qt` に展開する (Qt のアカウントは不要)。

### ビルドと実行

```powershell
./scripts/build.ps1                                 # debug ビルド
./scripts/build.ps1 -Preset release
./scripts/build.ps1 -Run -- -p examples/hello       # ビルドして実行
```

WSL から実行する場合 (ソースは Windows 側のファイルシステムに置く):

```bash
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Run -- -p examples/hello
```

## インストール

### リリースから

[Releases](../../releases) から `winq-vX.Y.Z-windows.zip` をダウンロードして好きな場所に展開し、展開した `winq` ディレクトリを
ユーザーの PATH に追加する。Qt や MSVC の再頒布パッケージは同梱しているので、別に入れる必要はない。
zip にはガイド (`docs/GUIDE.md`) とサンプル (`examples/`) も入っている。

### ソースから

```powershell
./scripts/install.ps1      # release ビルド → %LOCALAPPDATA%\Programs\winq に配置し、ユーザーの PATH に追加
./scripts/uninstall.ps1    # 配置したファイル・PATH・自動起動の登録を削除 (シェルと状態ディレクトリは残す)
```

Qt の DLL・QML モジュール (`windeployqt`) と MSVC のランタイムも同じ場所に置くので、Qt や再頒布パッケージの
インストールは不要。管理者権限も不要。

release の `winq.exe` はコンソールを持たない GUI アプリ。`winq --version` などの出力は起動元のターミナルに表示するが、
プロンプトが戻った後に出る。シェルの操作には `winqc` を使う。

## ライセンス

MIT — [LICENSE](LICENSE)

winq は [Qt](https://www.qt.io/) を LGPLv3 として動的リンクで使う。`scripts/install.ps1` が配置する Qt の DLL と QML モジュールは
Qt のライセンスに従う。
