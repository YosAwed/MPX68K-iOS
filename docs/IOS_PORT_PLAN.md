# MPX68K for iOS 移植計画

MPX68K（macOS 版）をベースに、iOS / iPadOS 版「MPX68K for iOS」を開発する。
最重要ターゲットは iPhone Duo（iOS 27、内側 7.6" 1878×2670 / 外側 5.4" 1398×2034、ProMotion 120Hz）。

> 開発環境の移行手順・ブランチ状況・次の作業は [IOS_HANDOFF.md](IOS_HANDOFF.md) を参照。

## リポジトリ運用

- `origin`   : https://github.com/YosAwed/MPX68K-iOS （private）
- `upstream` : https://github.com/YosAwed/MPX68K （macOS 版）
- エミュレーションコア（`X68000 Shared/px68k`、`SC55/core`、`c68k`）は upstream と共通に保ち、
  iOS 固有の変更は `#if os(iOS)` / `TARGET_OS_IOS` で分離して `git merge upstream/master` を容易にする。
- iOS ターゲットは MPX68K の `68a0c0c`（`f2ba723` で削除される直前）に存在した
  `X68000 iOS/` を出発点として復元した。
- iOS 用プロジェクト `MPX68K iOS.xcodeproj` は `tools/generate_ios_project.py` が
  macOS プロジェクト（`X68000.xcodeproj`）のビルド対象から生成する。upstream マージ後は再生成する:
  `python3 tools/generate_ios_project.py`（`X68000.xcodeproj` は手で編集しない）。
- ROM は MPX68K と同様に外部ファイル。iOS では `Documents/MPX68K`（「ファイル」アプリの
  「このiPhone内」→「MPX68K for iOS」→「MPX68K」）に `IPLROM.DAT` / `CGROM.DAT` を置く。
- ROM（CGROM.DAT / IPLROM.DAT / SC-55 ROM 等）は絶対にコミットしない。

## iPhone Duo 対応の要件（Apple 公式ガイダンスより）

参照: [Preparing your app for iPhone Duo](https://developer.apple.com/documentation/technologyoverviews/preparing-your-app-for-iphone-duo)、
[Designing for iPhone Duo (HIG)](https://developer.apple.com/design/human-interface-guidelines/designing-for-iphone-duo)、
Tech Talks 111461 / 111464

- iOS 27.1 SDK（Xcode 27.1）でビルドしないとステータスバー・カメラ下まで全画面にならない。
- 最新 SDK では UIScene ライフサイクルが必須（TN3187）。`SceneDelegate` を導入する。
- 内側ディスプレイは supported orientations を無視する。レイアウトは向き・idiom ではなく
  サイズクラスとシーン境界で決める。`UIScreen.main` は将来非推奨。
- Split View マルチタスクに全アプリが参加するため、任意のサイズで破綻しないこと。
- ゲーム向け HIG: 「レターボックスよりアスペクト比の変更を優先。避けられないなら余白をアートワークで埋める」
  → X68000 画面は 4:3 固定なので、余白をバーチャルパッド / ソフトキーボード / 筐体アートで埋める。
- 折り目: `UIView.ReservedRegion` / `reservedRegions(kind:options:)`（半開き時のみ active）。
- 2 ペイン配置: `UIArrangementViewController`（overlay スタイルで半開き時に折り目の両側へ自動振り分け）
  → 半開き「ノート PC モード」= 片側に X68000 画面、片側にキーボード。
- ヒンジ: `UIHingeInteraction`（閉/半開/全開 + 角度）。レイアウトではなく演出用途。
- 検証: Xcode 27.1 Device Hub の iPhone Duo シミュレータ、App Resizability スキル。

## MPX68K 共有コードの iOS 移植性

Shared 配下に macOS 専用ファイルはないが、以下の修正が必要。

### コア（C/C++）

iPhoneOS 27.0 SDK（arm64, `-DHAVE_C68K -DTARGET_IOS`）で `clang -fsyntax-only` を実施し、失敗は以下 2 ファイルのみ。

- `px68k/x68k/scsi.c` : `#ifdef __APPLE__` で `<IOKit/usb/IOUSBLib.h>` を include → iOS SDK に存在しない。
  `TARGET_OS_OSX` ガードに変更（SCSI-U は iOS 非対応）。
- `px68k/x68k/ppi.c:21-27` : IOKit USB/シリアルヘッダを無条件 include（JoyportU）。`pia.c` / `winx68k.cpp` から
  `PPI_*` が呼ばれるため除外不可 → `TARGET_OS_OSX` でガードし iOS ではスタブ化。
- iOS ターゲットのプリプロセッサ定義は `HAVE_C68K, C68K_NO_JUMP_TABLE, TARGET_IOS`、リンクは `-lc68k`。
  （macOS 側の `TARGET_MACOS` はコア内で参照されていない。XDF/DIM/SASI は `TARGET_IOS` でメモリバッファ経由の読み込み）
- D88 は旧 iOS 版にあった `TARGET_IOS` のメモリバッファ読み込みが消え、パスを `fopen` する方式。
  iOS ではサンドボックス内にコピーしたパスを渡す。
- `X68000_GetImage` は再描画が無いフレームでは何もしない。Swift 側は永続バッファを保持し
  `X68000_GetFrameInfo` / `X68000_GetImageInto` を使う（最大 1024×1024）。
- 常時有効のファイルログ（`winx68k.cpp` の `DebugLog` → `/tmp`、`X68000_AppendSCSILog` → `$HOME/Documents/MPX68K/`）は
  iOS では Documents にゴミを出しうるため無効化する。
- `scc.c` の `/dev/ptmx`、`winx68k.cpp` の Monitor UNIX ソケットは iOS では使わない（TCP シリアルのみ検討）。
- `fmgen_simd.h` は arm64 で NEON に分岐済み。`*_optimized*` ファイルはプロジェクト外のデッドコード。
- 旧 X68iOS の画像リソースのうち現行コードが参照するのは `jStick` / `jSubstrate` / `X68000LogoW`（アセットカタログ）のみで、
  いずれも MPX68K に残っているため復元不要。
- SC-55（Nuked-SC55, `SC55/core`）は SDL 非依存化済みで iOS でもそのままビルド可能見込み。Debug でも `-O2`。
- ブリッジングヘッダは新コアの API（`X68000_GetImageInto` / `X68000_GetFrameInfo` / `X68000_IsFrameDirty` /
  `X68000_Mouse_Event` / `SCC_*` / `X68000_SCSI_*` / `X68000_Monitor_*` 等）を使うこと。

### Swift

| 分類 | ファイル |
|---|---|
| そのまま | BenchMark, ConfigScene, X68Device, TAAnalogJoyStick, X68JoyCard, X68ErrorHandling, X68Security, X68Logger（subsystem 名変更）, CRT/CRTSettings, CRT/CRTFilterManager, Superimpose/SuperimposeManager, SC55/SC55Synthesizer, AudioStream |
| 小修正 | JoyController（通知許可リクエスト削除）, CRT/CRTOverlay（NSEvent ハンドラを `#if os(macOS)`）, SCCManager（TCP のみ） |
| 要改修 | FileSystem / GameScene / MIDIController（`.withSecurityScope` ブックマークは iOS で使用不可 → ヘルパー化）, MIDIController（`import AppKit`・`NSAlert` をガード）, X68MouseController（iOS のタッチ絶対座標パスが消失 → 復元）, GameScene（`UIApplication.shared.windows` → シーン経由、iOS で仮想パッドが既定で非表示になる問題、座標直書き） |
| 対象外 | `X68000 macOS/*`（iOS 版 SceneDelegate / ViewController を新規作成）, SCSI-U, SCC PTY/シリアル |

- iOS 用に `AVAudioSession` 設定（旧 iOS AppDelegate の `configureAudioSession`）と
  割り込み / ルート変更対応を追加する（AudioQueue と SC-55 の AVAudioEngine の両方）。
- ハードウェアキーボードは旧 iOS `GameViewController` の `pressesBegan` + `iOStoX68` テーブルを移植。

## フェーズ

1. ✅ **iOS ターゲット復元**: `68a0c0c` の `X68000 iOS/` を復元し、UIScene 化した上で新コアに対してビルドを通す。
   Info.plist 整理（`armv7` 削除、`CADisableMinimumFrameDurationOnPhone`、表示名「MPX68K for iOS」）。
2. **iOS 実用化**: オーディオセッション、タッチマウス、仮想パッド既定値、ファイル取り込み（Document Picker / ROM インポート）。
3. **リサイズ対応**: `.resizeFill` 化、safe area 内に 4:3 画面 + 余白に操作系を配置、Split View 対応。
4. **iPhone Duo 最適化**: ReservedRegion / UIArrangementViewController による半開きノート PC モード、120Hz 検証。

## Phase 1 結果（2026-09-25）

- `MPX68K iOS.xcodeproj` を生成し、Xcode 27.0 / iOS 27.0 シミュレータでビルド・起動を確認。
  ROM 未配置時は iOS のアラートで配置場所を案内する。
- iOS 固有: `SceneDelegate`（UIScene ライフサイクル）、プログラムで生成する `SKView`、
  ハードウェアキーボード（`iOSKeyMap`）、`AVAudioSession`、iOS 用アプリアイコン（`X68000 iOS/Assets.xcassets`）。
- 共有コードの変更（いずれも macOS の動作は不変）:
  - `scsi.c` / `ppi.c`: IOKit USB/シリアルを `TARGET_OS_OSX` に限定、SCSI-U のスタブ追加
  - `winx68k.cpp`: 旧 iOS 製品名由来のバージョン記号参照を削除
  - `FileSystem` / `GameScene` / `MIDIController`: ブックマークオプションを `x68SecurityScope` 経由に（iOS では通常ブックマーク）
  - `MIDIController` / `CRTOverlay`: AppKit 依存を `#if os(macOS)` に
  - `JoyController`: 通知許可リクエストを macOS のみに
  - `GameScene`: iOS のアラート表示を UIScene ベースに
- 未対応（Phase 2 以降）: タッチマウス、仮想パッド既定表示、タイトルの「for macOS」表記、
  ドキュメントピッカーでの ROM / ディスク取り込み、D88 のサンドボックス外パス、常時ファイルログの無効化、
  バンドル ID（仮: `NANKIN.MPX68K-iOS`）の確定。
- iPhone Duo シミュレータには Xcode 27.1 beta が必要（インストール済みの Xcode-beta は 27.0 beta）。

### 動作確認（2026-09-25, iPhone 18 Pro シミュレータ / iOS 27.0）

- 外部 ROM（`Documents/MPX68K` の IPLROM.DAT / CGROM.DAT）で起動し、Human68k 3.02（XDF）が `A>` まで起動。
- 「ファイルを開く」（`scene(_:openURLContexts:)`）経由の XDF マウントと、ハードウェアキーボード入力（`dir`）を確認。
- 既知の問題:
  - ディスクなしで起動すると IPL 実行中に CPU が `PC=$000154`（例外ベクタ領域）で停止し画面が黒いまま。
    macOS 版（同一コア・同一 ROM）でも同じ状態を確認したため iOS 固有ではない（upstream で要調査）。
  - 停止後にディスクを開いてもリセットされないため起動しない。iOS ではディスク投入時のリセット、またはリセット UI が必要。
  - 再起動時に前回のディスクが自動マウントされない（AutoMountMode 既定値 hybrid はファイルを記録するだけ）。
- macOS ターゲットは swift-crypto を外せば本ブランチの共有コード変更込みでビルド可能（swift-crypto はどの Swift ファイルからも import されていない）。

### タッチ入力（2026-09-25）

- マウス: `TouchMouseController`（SKView 上のジェスチャー）。1 本指ドラッグ＝相対移動、タップ＝左クリック、
  2 本指タップ＝右クリック、長押し＋ドラッグ＝左ドラッグ、ポインタのホバー（iPad トラックパッド / Pencil）＝移動。
  `X68MouseController` のキャプチャモード（macOS と同じ相対入力経路）に流す。X-BASIC の `mouse(1)` で追従を確認。
- 仮想パッド: `VirtualPadView`（UIKit、Auto Layout、safe area 基準）。8 方向パッド＋A/B。
  A＝トリガー A（`JOY_TRG2`, bit5）、B＝トリガー B（`JOY_TRG1`, bit6）。X-BASIC の `stick(1)`=6 / `strig(1)`=1 を確認。
  ※ macOS 版の画面上ジョイカード（`X68JoyCard`）は A/B が逆（A=`JOY_TRG1`）。物理パッド（`JoyController`）は規格どおり。
- 右上のボタンでマウス／パッドを切り替え（`virtual_pad` に保存）。GameScene の旧タッチマウス（絶対座標）と
  シーン内の入力モード表示は iOS では使わない。
- ハードウェアキーボード（`iOSKeyMap`）: 印字可能文字は入力された文字（`UIKey.characters`）から
  「X68000 JIS 配列のどのキーか＋SHIFT が必要か」を決め、SHIFT を一時的に上げ下げして送る。
  US 配列・JIS 配列どちらのホストキーボードでも刻印どおりに入力できる（記号・大小文字を Human68k で確認）。
  特殊キー（矢印・F1〜F10・Ctrl・Caps・テンキー等）は KeyTable 拡張領域の位置で送る。SHIFT キー自体は押下中そのまま送る。
  - F1〜F10 は KeyTable の f.1〜f.10（0x1be〜0x1c7）を使用。未検証（シミュレータから送れない）。
- 共有コードで修正済み（macOS 版にも効く）:
  - KeyTable の ASCII 割り当て: `'` を `0x6d`（電卓が出る）→ 7 キー、`:` `*` → `:*` キー、`;` `+` → `;+` キー。
  - 画面上ジョイカード（`X68JoyCard`）の A/B を規格どおりに（A＝トリガー A）。
  - macOS 版で JIS の ¥ キー（ASCII 外）が送られなかった問題（kVK_JIS_Yen → `\` の KeyTable）。
  - 常時有効だったコアのファイルログ（`winx68k.cpp` の `DebugLog` / `X68000_AppendSCSILog`）を
    `MPX68K_ENABLE_RUNTIME_FILE_LOGS`（既定 0）で無効化。
  - 未使用の swift-crypto 依存を `X68000.xcodeproj` から削除（Xcode 27.0 でビルド不能だった）。
- macOS 版の残課題（方針: US 配列での記号ずれは現状維持）:
  - macOS 版の F1〜F10（0x163〜0x16c）は KeyTable の空き（NC）を指しているように見える。
  - macOS 版 `AppDelegate.appendSCSILog` / `resetSCSILogs` も Documents/MPX68K と /tmp にログを常時書く。

### ROM 取り込み（2026-09-25）

- 起動時に IPLROM.DAT / CGROM.DAT が無ければ、macOS 版と同じ `GameViewController.promptForMissingROMFiles` 経路
  （GameScene の `#if os(macOS) || os(iOS)`）で iOS のドキュメントピッカー（複数選択）を表示。
  `FileSystem.importROMFiles`（サイズ検証つき）で Documents/MPX68K にコピーし、そのままエミュレータを起動する。
  足りない ROM やファイル名の誤りは、理由を示して選び直せる。シミュレータで取り込み→起動まで確認。

### Phase 3: 折り目対応レイアウト（2026-09-25）

- Xcode 27.1 beta（27A9269, iOS 27.1 SDK）の iPhone Duo シミュレータで動作確認。
  外側（閉）・内側（全開）とも全画面で動作。Device Hub の開閉操作はシミュレータ上でのみ可能（simctl 不可）。
- 画面構成: `GameViewController` を入れ物にし、`ScreenViewController`（SKView をシーンの縦横比で safe area に
  aspect-fit）と `ControlPanelViewController`（仮想パッド・モード切替・トラックパッド、タッチ透過）に分離。
  共有の GameScene は固定サイズのまま。
- iOS 27.1 以降は `UIArrangementViewController` の overlay 配置（primary＝操作パネル、secondary＝画面）。
  閉・全開では画面の上に操作パネルが重なり、半開きでは画面が上／前側、操作パネルが下／後側に分かれる。
  半開きかつマウスモードでは操作パネル側にトラックパッド面を表示。
  27.1 未満の実行時は単純な重ね表示にフォールバック。
  以前は SDK 27.0 でもビルドできるよう `#if canImport(UIKit.UIArrangementViewController)` で囲んでいたが、コードが抜けたままビルドが通り、
  半開きでも全画面のままのアプリができるので、2026-12-28 に外した（`IOS_HANDOFF.md` の「iPhone Duo 実機でのテスト」）。
  `#if !canImport(...)` と `#error` で止める方法は使えない。Xcode 27.3 の依存関係の調査（コンパイルの前段）では、API のある SDK でも
  `canImport` が偽になり、`#error` で止まってしまう。
- 確認済み: ノート PC 持ち（横の折り目）の半開きで、上に X68000 画面・下にトラックパッド。
- 既知: 閉じた状態で上下逆さの縦向きにしてもアプリの向きが変わらない（システムがアプリシーンを
  portraitUpsideDown に回さない。キーボード用シーンだけ回る）。Info.plist には追加済み。OS の仕様とみて現状維持。

### 入力まわりの追加（2026-09-25）

- 仮想パッドの JOY/KEY 切替: KEY では方向パッドがカーソルキー、A/B の代わりに Z・X・C・SPACE（下段）と RETURN（右中央）。
- 縦向きで分割なし（閉・全開）は画面を上寄せ（上・左右 12pt の余白）し、操作系をその下に配置。
- 内側ディスプレイ縦向き（全開・半開き）では X68000 フルキーボード（`X68KeyboardView`）を自動表示。
  F1〜F10 / メイン（JIS）/ SHIFT・CTRL・OPT.1・OPT.2（ラッチ）/ XF1〜5 / 編集・カーソルキー。
  コアに `X68000_Key_DownScancode` / `X68000_Key_UpScancode`（KeyTable を経由しない送出）を追加。
  シミュレータで入力を確認（ユーザー確認）。
- SpriteKit のデバッグ表示（FPS・ノード数）を削除。
- 残り候補: 余白のアートワーク（HIG）、`UIHingeInteraction` の演出、バンドル ID 確定と TestFlight 準備、
  `ios/phase2-boot` を `master` へ統合。

### 8BitDo Zero 2（キーボードモード、ブランチ `ios/zero2-keyboard-pad`）

- キーボードモードの Zero 2 が送る文字（C〜K、M〜O）を `iOSKeyMap.zero2Button` でパッドのボタンに読み替え、
  `JoyController.keyboardPad` に渡す。ディスクメニューの「ジョイスティック」でオンにする（既定はオフ）。
- Zero 2 は修飾キーを送らないので、Control・Option・Command と同時に押された文字はハードウェアキーボードの入力として扱う。

### iPhone と横向きのキーボード（2026-12-31、ブランチ `ios/phone-keyboard`）

- `InnerPanelPicker` が出ない場面（iPhone、iPad の横向き、iPhone Duo の外側画面・本の持ち方）では、左のキーボードボタンで
  `X68KeyboardView` を出す。ビルド 11 まではこれらの場面でキーボードを出せず、同梱の MIDITEST を iPhone だけでは進められなかった。
- 縦向きでは画面の下の空きに置く。横向きは置き場所が無いので、画面を安全領域の高さの 42% に縮めて上に寄せ、
  下の 50% をキーボードにする（`ScreenViewController.leavesRoomForKeyboard`）。
- 表示状態は保存しない（起動時は常に隠れている）。
- 同時に直したもの: ROM の案内をキャンセルした状態でリセットすると落ちていた（コアのメモリが未確保。ビルド 11 にもある）。
  `GameScene.resetSystem()` は、エミュレータの初期化前なら何もしない。
- 確認（シミュレータ、iOS 27.3）: iPhone 縦・横、iPad 縦・横、iPhone Duo の閉・全開・本・L 字。実機は未確認。

### iPhone Duo の姿勢別レイアウト（2026-10-26、ブランチ `ios/duo-posture`）

- 姿勢の判定は `GameViewController.updateLayoutState` で、arrangement が置いたペインの位置から行う。
  - 上下に分かれた半開き（L 字・ノート PC 持ち）: 画面が上、操作パネルが下
  - 左右に分かれた半開き（本の持ち方）: `isBookPosture`
  - 内側ディスプレイの縦向き（L 字、または全開の縦）: `isUprightInnerDisplay`
- 内側ディスプレイが縦のときは、下半分の中身を上段の切り替え（`InnerPanelPicker`）でキーボード／仮想パッド／トラックパッドから選べる。
  選んだものは `ios_inner_panel` に保存する。以前はキーボード固定で、L 字ではパッドを使えなかった。
- キーボードの上の端にランプ列（`StatusLampStripView`）を出す: FDD0・FDD1 のアクセス（ディスクが入っていると薄く点灯）、
  HD BUSY、キーボード LED（かな・ローマ字・コード入力・CAPS・INS・ひらがな・全角）。
- 本の持ち方では、操作パネル側の上にドライブベイ（`DriveBayView`）を出す。FDD0・FDD1・HDD の各スロットに、
  アクセスランプ、ディスク名、取り出しボタンがあり、スロットをタップするとディスクメニューの該当部分が開く。
- 姿勢が変わったときは、操作パネルをクロスフェードで切り替える。
- コアに追加したもの（macOS の動作は変わらない）:
  - `FDD_ActivityCount[]`（fdd.c、シーク・読み書きのたびに加算）
  - `HDD_ActivityCount`（sasi.c で定義。SASI は実際のセクタ読み書きの `SASI_Seek` / `SASI_Flush`、
    SCSI は `SCSI_HandleIOCS` / `SCSI_HandleDeviceCommandImpl` の 1 コマンドごとに加算。実機の HD BUSY も
    バスのアクセスで点く。`Sasi_Read` / `Sasi_Write` / `SCSI_ImgBuf` を通らない経路が多いので、そこだけでは点かない）
  - `MFP_KeyboardLEDs`（mfp.c、UDR へ書かれた $80〜$FF の LED コマンド。ビット 0 が点灯）
  - 取得は `X68000_GetFDDActivity` / `X68000_GetHDDActivity` / `X68000_GetKeyboardLEDs`。
    UI 側は `StatusLampMonitor` が 30 Hz で読み、アクセスの後 0.12 秒ランプを点ける。
- UIStackView の並びに入っているビュー（ランプ列のキーボード LED、上段の切り替え・ボタン）は
  `setHiddenInStackView` で表示を切り替える。姿勢変更はアニメーションの中で `applyInputMode()` が 2 回呼ばれ、
  UIStackView はアニメーション中の `isHidden = true` の重ねがけを数えるので、値が変わるときだけ設定しないと
  本の持ち方 → L 字でキーボード LED が消えたままになった。
- 画面（`ScreenViewController`）は左右に常に枠の幅＋2 pt の余白を取る。本の持ち方の左ペインでは画面が幅いっぱいに
  なり、safe area が表示の端まで届くため、枠の左端が切れていた（`master` でも同じだった）。

#### 動作確認（2026-10-26, iPhone Duo シミュレータ / iOS 27.1, Human68k 3.02）

- 閉: ディスクメニューから起動。
- L 字: ランプ列は切り替えと 1 行に収まる。CAPS・かなで対応する LED が点く（ビットの向きは合っている）。
  キーボード／パッド／トラックパッドの切り替え、本の持ち方 → L 字でも LED が残ることを確認。
- アクセスランプ（`simctl io recordVideo` の録画で確認）: `DIR B:` で FDD1、`.HDF` 接続時の `DIR C:` で HD BUSY、
  `.HDS` 接続時の起動で HD BUSY が点く。A: の `SYS` / `BIN` などは起動時に読まれてバッファに残っているので、
  `DIR` してもディスクを読まずランプは点かない。
- 本の持ち方: ドライブベイの 3 スロット、スロットのタップでメニュー、取り出し後のスロット表示の更新。
- 未確認: 姿勢変更のクロスフェード（シミュレータは開閉が段階的で、直後はぼかした静止画になる）。
- `900MSCSIHDD.HDS`（SCSI）から起動すると「Human.sys が壊れています」で止まるのは、イメージのデータ領域が空のため
  （エミュレータの不具合ではない。詳細は `IOS_HANDOFF.md` の 4 章）。起動できる `900MHDD.HDS` なら iOS でもプロンプトまで起動する。
  フロッピーから起動した Human68k では SCSI ドライバが組み込まれず C: も見えない（想定どおり）。


### ドライブベイの音源液晶（2026-10-26、ブランチ `ios/module-lcd`）

- 本の持ち方のドライブベイで、3 つのスロットの下に、MIDI の出力先になっている内蔵音源の液晶を出す
  （外部 MIDI のときは出さない）。パネルをタップすると MIDI メニュー（出力先・音量・テスト音）が開く。
  - SC-55: Nuked SC-55 の `lcd.cpp` のパネル絵と同じ配置。左に PART・INSTRUMENT・LEVEL・PAN・REVERB・CHORUS・
    KEY SHIFT・MIDI CH、右に 16 パートのレベルバー（16 段）。バーはファームウェアがユーザー定義文字（CGRAM）を
    書き換えて描いているので、その文字をそのまま描く。液晶の高さは最大 116 pt。
  - MT-32: 20 文字の液晶と MIDI MESSAGE ランプ。起動時の「** Roland MT-32 **」、パートの状態と音量、
    ゲームが SysEx で送る表示メッセージ（アドレス 20 00 00）、チェックサムエラーなどが Munt の表示エミュレーション
    （`Synth::getDisplayState`）のとおりに出る。
  - 文字は 5×8 ドット。字形は Nuked SC-55 の `lcd_font.h`（HD44780 型の文字 ROM の表）を両方で使う。
- コア（macOS の動作は変わらない）:
  - `SC55/core/mcu.cpp`: これまでスタブだった `LCD_Write` / `LCD_Enable` を upstream の `lcd.cpp` の液晶コントローラ
    （DDRAM 80 バイト・CGRAM 64 バイト）に置き換えた。SDL の描画部分は取り込んでいない。`X68SC55_Render` の終わりと
    `X68SC55_Reset` で状態のコピーをミューテックス付きで公開し、`X68SC55_GetLCD` で読む（どのスレッドからでも可）。
    字形は `X68SC55_LCDGlyph`。mk1 のファームウェアは液晶の有効ビットをボタンの走査と一緒に出すので、
    公開の間に一度でも有効になっていれば点灯とみなす。
  - `MT32/MT32Bridge.cpp`: `X68MT32_Render` の後に `getDisplayState` を取って公開し、`X68MT32_GetDisplay` で読む。
- UI（`DuoPanels.swift`）: `DriveBayView` が表示中だけ 30 Hz の CADisplayLink で `activeInternalSynth` と液晶を読み、
  変わったときだけ再描画する（`SC55LCDView` / `MT32LCDView`、共通部分は `DotMatrixLCDView`）。
  ドライブベイの高さは中身で決まるようにした（`GameViewController` の固定の高さを外した）。
- テスト: `make -C tests/sc55`（液晶コントローラの書き込み、公開のタイミング、リセット、字形）、`make -C tests/mt32`
  （未ロード時）。実 ROM（`rom` ターゲット）では、SC-55 が起動 4 秒後に「001 Piano 1」を表示すること、MT-32 が
  起動時のバナー、SysEx の表示メッセージ、ノートオンで MIDI MESSAGE が点くことを確かめる。
  MT-32 の実 ROM テストの SysEx はチェックサムが 0 で、実機どおり「Exc. Checksum error」になっていたので、正しい値にした。

### CYBER STICK とヒンジのスロットル（2026-10-26、ブランチ `ios/cyberstick-hinge`）

- ディスクメニューの「ジョイスティック」で、ジョイスティック 1 を「標準ジョイスティック」（2 ボタン）か
  「CYBER STICK（アナログ）」にする。選択は `ios_cyber_stick` に保存する。既定は標準
  （アナログモードの CYBER STICK はふつうのジョイスティックとして読めないため）。
- CYBER STICK のとき、スロットルは iPhone Duo のヒンジの角度で決まる: 80° 以下でいちばん手前（$FF）、
  170° 以上でいちばん前（$00）、その間は直線。50° を下回ると CRT の電源演出になるので、そこは使わない。
  ヒンジのない端末ではスロットルは中央（$80）。変えるとき画面の右上に THROTTLE の表示が 1.5 秒出る（`ThrottleHUDView`）。
- シミュレータはヒンジの途中の角度を出さないので、Debug ビルドをシミュレータで動かすときだけ画面左上に
  「HINGE」スライダー（0〜180°、本物のヒンジと同じ `applyHingeAngle` を通る）と「CRT」ボタンを出す。
  実機では Debug ビルドでも出さない（`#if DEBUG && targetEnvironment(simulator)`）。
- 2026-12-21 に CYB 専用の仮想パッドを追加。上下左右は 8 ビットで、A / B / C / D / E1 / E2 / START / SELECT / A′ / B′ は独立。
  KEY 表示中は従来のキー入力を維持する。本の持ち方では CYB だけパッドを左右の画面にまたがって配置し、両端の下に操作を分ける。外付けコントローラの割り当ては README.ja.md を参照。
  JoyController がタッチと外付けの押下を合成し、方向はタッチで倒している間だけそちらを優先する。
  X68000_Joystick_SetCyberInput で X/Y とボタンを渡し、REQ の立ち下がりでスロットルと一緒に取り込む。
  [シャープの AJOY.X](http://retropc.net/x68000/software/hardware/analog/ajoy/) が読む 1 ニブル目に A/A′ と B/B′ の論理和、11 ニブル目にそれぞれの状態を返す。
- 2026-12-22 に XE1AJ-USB の取扱説明書と比べて手直しした。実機は右手のスティックに A（親指）と B（背面）、左手のスロットルに D / E1 / E2、
  中央のパネルに A / B / C と SELECT / START があり、トリガは A〜E2 の 6 個。A′ / B′ は物理ボタンではない。
  - 仮想パッド: A / B を大きくして親指の位置に置き、その上に D / E1 / E2、B の左に C、上に SELECT / START。A′ / B′ は既定で隠す（設定で出せる）。
  - 設定（`CyberStickSettings`、`ios_cyber_*`）: A / B の連射モード（通常・連射・連射固定 = 実機の MANUAL / AUTO / HOLD）と速さ（8 / 12 / 16 回/秒）、
    スティックの移動量（1 倍・1.5 倍 = AP モード・2 倍）、スティックの中心（固定・触れた位置）、スティック前後反転、スロットル前後反転。
  - 連射はコア（`X68000_Joystick_SetCyberRapid`）で、REQ の取り込み時にエミュレートした CPU サイクルで数える。押した瞬間から周期の前半が押下。
    連射固定のボタンは押さなくても連射する。テストは `tests/core/test_cyberstick.c` の `check_rapid`。
  - ヒンジのスロットルは、ヒンジを動かしたときの 1 段だけの変化を無視する（センサーのぶれ対策。両端の値は通す）。
  - 確認していないこと: Xcode でのビルド、実機での押しやすさ、実際のゲーム（アフターバーナー II など）での動作。
- コア（`x11/joystick.c`、macOS の動作は変わらない。既定はオフ）:
  - 手順は MAME の `micomxe1a.cpp`（Dempa XE-1A 系、BSD-3-Clause）のとおり。REQ（ピン 8、ポート C ビット 4 / 5）の
    立ち下がりでそのときの状態を取り込み、50 µs 後から 10 µs ごとに「L/H 切り替え（ACK = H）」「データ（ACK = L）」を
    繰り返して 12 ニブルを出す。ホストは速さを決められない。ポート A はビット 5 = L/H、ビット 6 = ACK、ビット 0〜3 = データ。
  - 時間はエミュレートした CPU のサイクルで測る。メインループが C68k_Exec のたびに `Joystick_CPUSliceDone` を呼び、
    実行中のスライスの進みは `WinX68k_CyclesInSlice`（`C68k_Get_CycleDone`）で足す。µs への換算は CPU クロック（MHz）。
  - API: `X68000_Joystick_SetCyberStick` / `X68000_Joystick_IsCyberStick` / `X68000_Joystick_SetThrottle`。
- テスト: `tests/core/test_cyberstick.c`（シャープのドライバの読み方で 10 / 24 MHz、遅いポーリング、途中での再要求、
  待機中の線の状態、オフに戻したときのふつうのジョイスティック）。実機相当の確認用に `tools/cyberstick-test`
  （セルフブート XDF）を追加した。
- シミュレータで、スティックと HINGE スライダーでのスロットルが動くことを確認（ユーザー確認）。
- 未確認: 実機（ヒンジ）での動作、CYBER STICK 対応ゲームでの動作。

### サウンドモニター（2026-10-27）

- 内側ディスプレイを立てた姿勢（L 字・全開）の下半分の切り替えに 4 つ目の「サウンドモニター」（波形のアイコン）を追加した
  （`SoundMonitorView.swift`、`InnerPanel.sound`）。MDX プレーヤーの MMDSP 風の画面で、OPM（YM2151）の 8 チャンネルと ADPCM を表示する。
  - 各チャンネル: 音名（KC と KF から。OPM は 3.58 MHz 用の値で、X68000 は 4 MHz なので実際の音は約 1.92 半音高い。
    その分を足すと KC 0 が D#0 になり、MXDRV の最低音 o0d+ と一致する）、7 オクターブの鍵盤で今の音、
    16 段のレベルメーター（ピーク保持つき）、パン（L / R）、アルゴリズム。ノイズが有効なときの FM8 は「NOIS」。
  - ADPCM: 再生中は「PLAY」と横長のメーター、パン。見出しに LFO の周波数と波形、ADPCM のサンプリング周波数。
- fmgen は内部状態を読み出せないので、コア（`fmgen/fmg_wrap.cpp`）でレジスタへの書き込みを `MyOPM` に複製して持つ。
  キーオンはチャンネルごとのスロットと回数（1 フレームより短い音も拾うため）で持つ。API は
  `X68000_GetOPMMonitor` / `X68000_GetADPCMMonitor`。macOS の動作は変わらない。
- レベルは推定: キャリアの TL（0.75 dB 単位で上 48 dB を表示）× 簡単なエンベロープ（キーオンで 1、押している間は 0.7 へ、
  キーオフ後はキャリアの RR で減衰）。
- ADPCM は音が終わっても playing のままなので、出力が変化している間だけ PLAY にする。
- 動作確認（2026-10-27, iPhone Duo シミュレータ / iOS 27.1, `HDD-MDX.HDF` の MMDSP + MXDRV）:
  - Ys IV「THEME OF ADORU」などで 8 チャンネルの音名・鍵盤・メーター・パン（L のみ / R のみも）・アルゴリズムが動く。
    音名は同じ瞬間の MMDSP の KC 表示と全チャンネルで同じ間隔（ポルタメント中も MMDSP の現在値と一致）。
  - AIR BUSTER で PCM が PLAY になりメーターが振れる。ADPCM 7.8 kHz、LFO 255 NOI の表示も確認。
  - MXDRV が「メモリが不足しています」で常駐しなかったのは SRAM のメモリ容量が 1 MB（実機と同じく SWITCH.X で
    書き換えるまでの初期値）だったため。シミュレータの `SRAM.DAT` を 12 MB（$ED0008 = $00C00000）に書き換えて解決。

#### 本の持ち方のミニ OPM モニター（2026-10-27）

- ドライブベイの音源液晶の場所に、MIDI が来ていない間は小さなサウンドモニター（`SoundMonitorView(compact: true)`、
  高さ 150 pt、アルゴリズムの列なし）を出す。ゲームが MIDI のチャンネルメッセージを送ると、内蔵音源（SC-55 / MT-32）を
  選んでいれば液晶に切り替え、最後のメッセージから 10 秒で OPM に戻る。外部 MIDI のときは常に OPM。
  以前は内蔵音源を選んでいると、OPM だけのゲーム（超連射 68K など）でも液晶が出ていた。
- コア（`x68k/midi.c`）: 音源へ送るバイトのうち、チャンネルメッセージ（$80〜$EF とそのデータバイト）だけを数える
  `X68000_GetMIDIActivity`。リアルタイムメッセージや、ドライバが起動時に送る GS リセットなどのエクスクルーシブは数えない。
- OPM と MIDI を両方使う曲では液晶になる（OPM はこの場所では見られない。L 字のサウンドモニターで見る）。

#### サウンドモニターの MT-32 表示（2026-12-28、ブランチ `ios/mt32-sound-monitor`）

- 下半分のサウンドモニターは OPM / ADPCM しか見ていなかったので、MIDI 対応のゲームを MT-32 で鳴らすと鍵盤が動かなかった。
  内蔵 MT-32 に MIDI のチャンネルメッセージが来ている間は、パート 1〜8 とリズムの 9 段に切り替える。最後のメッセージから
  10 秒で OPM に戻る（判定はドライブベイと共通の `MIDIActivityWatch`）。
- タップするたびにもう一方の表示に切り替わる。自動の判定と違う表示を選んだときはそれに固定する（見出しに `HOLD`）。
  MT-32 が出力先でなくなると固定は解ける。
- コア（`MT32/MT32Bridge.cpp`）: 液晶と同じく `X68MT32_Render` の後に各パートの状態を公開し、`X68MT32_GetParts` で読む
  （どのスレッドからでも可）。Munt 本体は変更していない。
  - 鳴っている音は `Synth::getPlayingNotes`。離鍵後も余韻が消えるまで残るので、`getPartStates` で押鍵中かどうかを分ける。
  - Munt はクローズド／オープンハイハット（リズム音色 7・8）をキー 1・0 として鳴らすので、リズムの設定からノート番号に戻す。
  - 旧 MT-32（制御 ROM v1.x）では Munt のキーにパートのキーシフトが入っていないので、ブリッジで足す。
  - 音量とパンはパートの一時領域（$030000）から読む。パンは 0 が右、14 が左。
  - 同じ音の連打を拾うため、ノートオンは MIDI チャンネルごとに数え、システム領域のチャンネル割り当てでパートに対応させる。
  - 旧 MT-32 で、余韻が残っている間にキーシフトが変わると、その余韻だけ新しいキーシフトの位置に出る（新しい音は正しい）。
- 鍵盤は OPM と同じ C1〜B7。範囲外の音は、いちばん近いオクターブの同じ音名で光らせる。
- レベルは推定: ベロシティ × パートの音量 × OPM と同じ形のエンベロープ。エクスプレッションとマスターボリュームは入らない。
- テスト: `tests/mt32/test_parts.cpp`（ROM 不要。作り物の制御 ROM で Munt を動かし、SysEx で音色を送る）。
- 本の持ち方のドライブベイは、これまでどおり MT-32 の液晶を出す。SC-55 の鍵盤表示は次の節。
- 確認: `SoundMonitorView.swift` を Linux の Swift 6.1 と簡易な UIKit の代用品でコンパイルし、作り物の ROM の MT-32 につないで、
  自動切り替え、固定、10 秒後の復帰と描画を見た。
- 実機で確認（2026-12-28、iPhone Duo / iOS 27.3.1、Xcode 27.3 の Release ビルド）: MIDI 対応のアフターバーナーで MT-32 の表示に切り替わる。

#### サウンドモニターの SC-55 表示（2026-12-29、ブランチ `ios/sc55-sound-monitor`）

- 内蔵 SC-55 に MIDI が来ている間は、パート 1〜16 の 16 段に切り替える。自動の切り替え、10 秒での復帰、タップでの固定（`HOLD`）は
  MT-32 と同じ。出力先の音源が変わると、固定も MIDI の判定もやり直す。
- コア（`SC55Native/Native.cpp`）: 液晶と同じ時機（音の 8 ms ごと）に各パートの状態を公開し、`X68Native_GetParts` で読む
  （どのスレッドからでも可）。音の計算は変えていない。
  - 鍵盤はボイスの割り当てから作る。発音数の上限で消された音はすぐ消える。押鍵中（ペダルを含む）と余韻を音ごとに分けて渡す。
  - 音の位置は、発音したときのパートと本体のキーシフトを含む。ドラムパートは受けたノート番号のまま。
  - レベルは推定ではなく、液晶のバーと同じ実測値（`partLevels`、0〜16）。モニターのメーターも 16 段なのでそのまま出す。
  - ドラムパートの名前はドラムセット名。多くのドラム音はノートオフを受けないので、鳴り終わるまで押鍵中の色になる。
- 離した音は、最後のわずかな余韻が消えるまでコアに残るので、鍵盤ではレベルに合わせて薄くする。
- テスト: `tests/sc55/test_parts.cpp`（ROM 不要。作り物の ROM でエンジンを動かす）。`make -C tests/sc55` に含まれる。
- 確認: SC-55 v1.21 の実 ROM で音色名・鍵盤・レベル・パンの値を見た。iPhone Duo シミュレータ（iOS 27.1）で、MIDI を流す
  確認用のコードを一時的に入れて、全開での 16 段の表示とタップでの切り替えを見た（L 字で見たのは OPM の表示だけ）。
  実際のゲームと実機では未確認。
- 本の持ち方のドライブベイは、これまでどおり SC-55 の液晶を出す。

#### ROM がない音源の SoundFont 代用（2026-12-30、ブランチ `ios/soundfont-fallback`）

- SC-55 / MT-32 のうち、ROM がない（使えない）方を選んだときだけ SoundFont で代用する。ROM がある方は必ず ROM で鳴る。
  未選択（自動）は SC-55 の ROM、MT-32 の ROM、SoundFont（SC-55 として）、外部 MIDI の順。
- SoundFont は `Documents/MPX68K` の `.sf2`。利用者が置いたものを優先し、なければ MuseScore_General（MIT、約 216 MB）を
  案内してバックグラウンドで取得する（中止しても続きから再開）。配布サーバーは遅いことがある（作成時の回線では 1 接続 20 KB/s 前後）。
- シンセは自作（`X68000 Shared/SoundFont/SoundFontEngine.cpp`）。Apple の `AUMIDISynth` は、再生を始めた後に音色を読み込むと
  プロセスごと落ちる（macOS 27.3 で確認）ので使わない。
- MT-32 の音色番号は GM に読み替える。ゲームが定義した音色は再現できない。代用中は液晶とサウンドモニターのパート表示を出さない。
- テスト: `make -C tests/soundfont`（合成した SF2。本物は不要）。本物での確認は `make -C tests/soundfont font SF2=...`。
- 確認: iPhone 17 シミュレータ（iOS 27.2）で、ROM の有無の組み合わせごとに鳴る音源と、取得の案内・開始・中止を見た。
  取得から切り替えまでの通しは、取得元を Mac 上のサーバーに替えて見た。中止後の再開と、
  内容の違うファイルを保存しないことも確かめた。本物の SoundFont で GM 128 音色とドラムが鳴り、
  音量は SC-55 / MT-32 の実 ROM の平均に合わせた。
  実機と実際のゲームでは未確認。

## RS-232C の対戦ケーブル（2026-11-11）

2 台の端末（iPhone Duo どうし、iPad と iPhone など）で MPX68K を動かし、X68000 の RS-232C をクロスケーブルで
つないだのと同じ状態にする。ディスクメニューの「RS-232C」で両方とも「対戦ケーブル（クロス接続）」を選ぶと自動でつながる
（保存しない。実物のケーブルと同じく、その起動のあいだだけ）。

- **コア**（`X68000 Shared/px68k/x68k/scc.c`、macOS と共有）: Z8530 のチャンネル A（$E98005 / $E98007）を RS-232C として
  実装した。以前はチャンネル A のデータポートが未実装で、シリアル出力がマウス側（チャンネル B）のデータポートにつながっていた。
  送信はボーレートジェネレータの設定どおりの時間をかけ（`SCC_Timer()` を `winx68k.cpp` のメインループから呼ぶ）、受信は
  3 段 FIFO、RR0 の CTS / DCD / DSR（X68000 では SYNCA）/ ブレーク、外部ステータスのラッチ、受信・送信・外部ステータスの
  割り込みとベクタ（チャンネル A がマウスより優先）、オートイネーブル（CTS で送信、DCD で受信を止める）を持つ。
  マウス（チャンネル B）の動作は変えていない。
- **リンク**: ポートの出力（文字、RTS / DTR / ブレークの変化、通信条件）を 4 バイトのイベントの列にして相手へ送り、
  受けた側は TxD→RxD、RTS→CTS、DTR→DSR と DCD として取り込む。文字と信号線の変化は 1 本の列なので順序が保たれる。
  文字は相手のボーレートの間隔で、FIFO に空きができてから渡す（通信の遅延でオーバーランさせない。読まないプログラムには
  16 文字分待ってからオーバーランを立てる）。自分の RTS を下げている間は、すでに送られてきていた文字を渡さずに待つ
  （相手が CTS を見て止まるのと同じ結果にするため。0.1 秒下がったままなら RTS を使っていないとみなして渡す）。
  通信条件（速度、データ長、パリティ）が相手と違うとフレーミングエラーになる。
- **通信路**（`X68000 iOS/RS232CLink.swift`）: Network.framework の Bonjour（`_mpx68k-rs232c._tcp`、peer-to-peer 有効）で
  相手を見つけ、TCP（NoDelay）でつなぐ。同じ Wi-Fi でも、Wi-Fi のない場所でも（発見は Bluetooth、データは端末間 Wi-Fi）
  つながる。Bluetooth だけの接続（BLE L2CAP）は遅延が 1 往復 15〜30 ms ほど増え、シミュレータで試せないので採っていない。
  通信路は `SCC_LinkFeed` / `SCC_LinkDrain` にバイト列を運ぶだけなので、別の通信路を足すのは容易。
  `Info.plist` に `NSLocalNetworkUsageDescription` と `NSBonjourServices` を足した。
- **テスト**: `make -C tests/core`（`test_scc_rs232c`。送ったバイト列をそのまま戻すループバックで 58 項目）。
  シミュレータ 2 台での確認は、Debug ビルド限定の起動オプションで行える:
  `xcrun simctl launch <UDID> NANKIN.MPX68K-iOS -debugRS232CLink YES -debugBootDisk <Documents/MPX68K 内のファイル名>`
  （ケーブルを接続し、ポートの状態を 2 秒ごとに標準出力へ出す。指定したフロッピーから起動する）。
  `-debugBootDisk2 <ファイル名>` でドライブ 1 にも入れられる。シミュレータへのタッチやキー入力は届かないことが多いので、
  これらのオプションを付けたときは `Documents/MPX68K/debug-input.txt` を書くと X68000 を操作できる（1 行 1 コマンド、
  0.5 秒間隔、数値は 16 進。`joy 40`＝トリガ 1（0.2 秒押し。メニューは 2 段動くので `joy 2 50` のように押す時間を ms で短くする）、`scan 1d`＝リターン、`eject1`＝ドライブ 1 の取り出し、`fdd1 <ファイル名>`＝ドライブ 1 へ挿入）。
  Human68k の AUTOEXEC.BAT を、片方は `ECHO ... > AUX` の繰り返し、もう片方は `COPY AUX CON` にしたディスクで、
  9765 bps 8N1・RTS/CTS/DTR/DSR 有効で文字が欠けずに届くこと、片方を終了すると CTS / DSR が落ちて相手を探し直し、
  戻ると再接続することを確認した。
- **OVERTAKE（ZOOM、6 枚組）**: System（`OT_0`）をドライブ 0、Data A（`OT_1`）をドライブ 1 に入れて起動し、GAME を選ぶ。
  「PLEASE INSERT DATA DISK B」が出たら、Data A はドライブ 1 に残したまま、ドライブ 0 の System を Data B（`OT_2`）に
  入れ替えるとタイトルへ進む（Data B をドライブ 1 に入れても進まない）。ゲームは RS-232C を 31250 bps 8N1・RTS / DTR 有効に
  設定し、相手側でも CTS / DSR が立つ。START → QUICK RACE の設定画面まで 2 台で進めたが、通信対戦の入口が分からず未確認。
- **ジオグラフシール（EXACT、2 枚組）**: System をドライブ 0、Data をドライブ 1 に入れて起動し、オープニングの後のタイトルで
  VS MODE を両方で選ぶと対戦できる。シミュレータ 2 台で、VS-MODE CONFIG の機体選択が相手の画面の「Enemy」に反映され、
  対戦フィールドに入ってからも 9765 bps 8N1 で 1 バイトずつ交互に送受信が続くこと（スティックの入力がそのまま送られる）を
  確認した。受信・送信とも割り込みで、送信のたびに RTS を下げて上げ直す使い方をしている。実機での操作感（遅延）は未確認。
- **バスエラー例外**（2026-11-11）: ジオグラフシールは以前は起動バッチの `SMIDRV` で止まっていた（macOS 版も同じ）。
  `SMIDRV` は 2 枚目の MIDI ボード（`$EAFA10`〜`$EAFA1F`）の有無を、バスエラーのベクタを差し替えて読んでみることで調べるが、
  68000 コア（c68k）にバスエラー例外が無く、`$FF` が読めていたので「ボードあり」と判断してステータスを待ち続けていた。
  c68k に `C68k_Bus_Error()` を足し、アクセスした命令が終わった時点で 68000 と同じ 14 バイトのフレームを積んでベクタ 2 に
  入るようにした（`tests/core/test_c68k_buserr.c`）。いまは 2 枚目の MIDI ボードの範囲だけで起こす。ほかの未実装アドレスは
  これまでどおり（`BusErrFlag` を立てるだけで例外にはならない）。
- **レジスタのトレース**: 環境変数 `SCC_RS232C_TRACE=1`（シミュレータでは `SIMCTL_CHILD_SCC_RS232C_TRACE=1 xcrun simctl launch
  --stdout=<file> ...`）で、チャンネル A への書き込み・読み出し・送受信・割り込みを標準出力に出す。各行の先頭は
  `CLOCK_MONOTONIC` のミリ秒（端末の起動からの時間で、アプリの起動からではない）。`FRAME` はフィールドの実行開始、
  `FEED=xx` は相手から届いた文字、`DRAIN n` は相手へ送り出したバイト数（イベント 1 つが 4 バイト）。
  同じ Mac のシミュレータ 2 台なら時計が共通なので、ログを時刻で並べると文字が通信路に乗っていた時間が分かる。
  実機 2 台は時計の起点が違うので、そのままでは並べられない（送った文字と届いた文字の対応から差を求める）。
- **未確認**: 実機どうし（とくに Wi-Fi のない場所での peer-to-peer と、対戦中の遅延の体感）、ポピュラス、OVERTAKE の通信対戦。3 台以上が同時にケーブルを選んだときは、先に見つかった 2 台が組になる（相手を選ぶ画面はない）。
  macOS 版にはメニューを足していない（コアは同じなので、通信路とメニューを足せば使える）。

### ジオグラフシールの実機どうしの対戦（2026-12-07）

iPhone Duo と iPhone 15 Pro Max（同じ Wi-Fi）で VS MODE を選ぶと、1 回は対戦できたが、多くは機体選択から進まないか、
選んだ機体が相手に伝わらなかった。ゲームのコードを読んだ結果、原因はゲームの取り決めが通信路の遅れを想定していない
ことが分かった。以下は通常の対戦ケーブルでの結果。ゲーム専用の対処は末尾に記載。

- **ゲームの通信処理**（メモリを吸い出して逆アセンブル）: ドライバは `$0A5000`。チャンネル A の割り込みは送信 `$0A512C`、
  外部ステータス `$0A5232`、受信 `$0A5252`、特殊受信 `$0A5330`。1 バイト読むのが `$0A52AC`、送るのが `$0A5174`、
  受信バッファを空にするのが `$0A52F0`。
- **接続の取り決め**（`$08BAB4`）: 両方が受信バッファを空にし、乱数で 16〜47 回待ってから役割が決まる。
  - マスター: 'O' を送り、約 33 ms（ディレイ 2 回）待って 1 バイト読む。'K' が 32 回続けて読めたら 'Q' を送る。
  - スレーブ: 約 33 ms ごとに 1 バイト読み、'O' なら 'K' を返し、'Q' なら抜ける。バッファが空なら最初からやり直す。
  - 抜けた後（`$08AFB6`）は受信バッファを空にし、ディレイ 2 回の後に 1 バイト送って 1 バイト受けるのを交互に続ける
    （`$08B6E0`、`$08B674`）。どちらも相手の 1 バイトを待つ対称な交互通信。
- **失敗の仕方**（2 台のトレースで確認）:
  1. マスターが 'Q' を送って受信バッファを空にした後に、遅れた 'K' が届く。マスターはそれを相手のデータとして読み、
     以後ずっと 1 バイトずれる。機体選択が相手に伝わらないのはこれ。
  2. スレーブが 'Q' の届く直前に読みに行ってバッファが空だったため、最初からやり直す。マスターはもう抜けているので進まない。
- **通信路の遅れだけでは安定しない理由**: 両方が同じ約 33 ms の周期で動くので、成功するのはスレーブが読みに行く位相が、
  ばらつきの分より後で、かつ「33 ms − 片道の遅れの 2 倍」より前に収まったときだけ。早すぎると 2、遅すぎると 1 になる。
  実物のケーブル（遅れ約 1 ms）ならこの範囲が広いが、端末間 Wi-Fi の遅れとばらつきが入ると範囲がほとんど残らない。
  ゲームの待ち時間そのものに由来するので、通信路を速くするか、ゲームの通信処理を書き換えない限り確実にはならない。
- **シミュレータでの再現**: Debug ビルドのシミュレータ限定で `-debugLinkDelayMs <ms>` と `-debugLinkJitterMs <ms>` を
  付けると、送るバイトをその時間（＋0〜ばらつき分の乱数、順序は保つ）遅らせる（`RS232CLink.swift`）。
  `debug-input.txt` の `dump <アドレス> <長さ>` でゲストのメモリを `dump-<アドレス>.bin` に書き出せる。
  2 台で各 5 回試した結果:
  - 遅れなし: 5 回中 3 回成功。失敗の 2 回はどちらも 2。
  - 片道 2.5 ms ＋ばらつき最大 3 ms: 5 回中 0 回。4 回は 1（'Q' の 14〜33 ms 後に古い 'K' が届いた）、1 回は取り決めが終わらなかった。
- **試して取り下げたもの**: 1 フィールド分を一度に実行せず実時間に沿って分けて進める変更、フィールドを実時間の時計で
  刻む変更。どちらも遅れなしで 5 回中 3 回のままで、改善の証拠がないので入れていない。
- **残る手**: ゲームの通信処理にパッチを当てる（例: 'Q' の後の受信バッファの扱いを変える）か、リンクの側でこのゲームの
  取り決めを認識して古い 'K' を捨てる。続く専用設定では前者を使う。
- **通信路の小修正**（2026-12-07）: `RS232CLink` は接続が `.waiting` になったら即切断していた。peer-to-peer の経路確立には
  秒単位かかることがあり、確立済みの接続も経路の作り直しで `.waiting` に戻るので、成功しかけの試行を取りこぼしていた。
  10 秒待って、まだ `.waiting` のままなら切断するよう変更した。同一 Wi-Fi での上記の失敗とは無関係だが、
  Wi-Fi のない場所での peer-to-peer 接続の安定度に関わる。

#### ジオグラフシール専用の Wi-Fi 対戦設定

同じ修正版を両方の端末で使う。System をドライブ 0、Data をドライブ 1 に入れてタイトルまで進み、両方で
ディスクメニューの「RS-232C」→「対戦ケーブル（クロス接続）」を選んでから、ゲームの VS MODE を選ぶ。
接続中は 0.5 秒ごとにゲスト RAM の接続ルーチンを確かめ、元の版が載っていれば自動で書き換えて
「ジオグラフシールの通信対戦に合わせました」と表示する。ゲームを起動し直してルーチンが読み直されたときや、
つなぎ直して役割（呼び出し側・受け側）が変わったときも、次の確認で当て直す。
（最初はメニューの「ジオグラフシール対戦を準備」を両方で選ぶ方式だったが、RS-232C のサブメニューの奥にあって
見つけにくく、2026-12-07 の実機試験では選ばずに VS MODE へ進んで元の取り決めのまま失敗した。選んだ後の試験では対戦できた。）

書き換えはロード済みのゲームの接続ルーチンとその呼び出し元の SHA-256 が一致したときだけ行う。
変更先はゲスト RAM。TCP 接続を開いた側が O を送り、受けた側は最初の O にだけ K を返す。
呼び出し側は K が 1 個届いたら Q を送り、受け側は Q が届くまで待つ。TCP は順序を保つので Q の後ろには
最初の対戦データが続き得る。接続直後の受信バッファ消去を飛ばして、そのデータを保持する。
対戦中はゲーム本来の通信処理を使う。

Debug シミュレータ 2 台で片道 2.5 ms ＋最大 3 ms の揺らぎを加え、片方で選んだ機体 B がもう片方の Enemy に表示されること、
両方のトリガで対戦フィールドへ入れることを確認した。遅延を入れる機能自体も、同じ期限の送信を 1 個の
タイマーと FIFO で処理するよう変更した。以前は片側で古いパリティ設定が残り、最初の K が受信エラーになった。
フィールドで両端に別の操作を入力した後、SCC の送信列を相手側の受信列と先頭から照合し、両方向とも
先頭 10,678 バイトが一致した。実機 2 台の Wi-Fi での成功率と操作遅延は未測定。
