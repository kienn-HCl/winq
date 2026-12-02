# winq

Windows 向けの宣言的シェル基盤。QML でバー・ランチャー・ウィジェットを書き、`winq` で実行する。

winq 自身はバーやランチャーを持たない。ウィンドウ型 (画面端に張り付くパネルなど)・サービス (音量・メディア・WM の状態など)・ユーティリティを QML の型として提供し、その上のシェルはユーザーが書く (`examples/` にサンプルを置く予定)。

> 開発初期 (Phase 2: 画面端のパネル、ホットリロード、各種サービスまで)。設計は [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) を参照。

## 使い方

```powershell
winq -p <ディレクトリ or .qml>   # シェルを直接指定して起動
winq -c <name>                  # %USERPROFILE%\.config\winq\<name>\shell.qml を起動
winq                            # %USERPROFILE%\.config\winq\default\shell.qml を起動
winq --restore-taskbar          # 強制終了などで残ったタスクバーの設定を元に戻す
```

## ビルド

### 必要なもの

- Visual Studio 2022 Build Tools (「C++ によるデスクトップ開発」ワークロード。MSVC と Windows SDK)
- CMake 3.28 以降、Ninja
- Qt 6.12 (MSVC 2022 64-bit)。既定の場所は `C:\Qt\6.12.1\msvc2022_64`。別の場所に置いた場合は環境変数 `WINQ_QT_DIR` で指定する

Qt 6.12 は、aqtinstall 3.3.0 ではリポジトリ構成の変更により入れられない。Qt の公式インストーラを使うか、
公式リポジトリ (`download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_6121/qt6_6121_msvc2022_64/`) の
`Updates.xml` に載っている `qt.qt6.6121.win64_msvc2022_64` と `qtshadertools`・`qtimageformats` のアーカイブを取得し、上記の場所へ展開する。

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

## ライセンス

MIT — [LICENSE](LICENSE)
