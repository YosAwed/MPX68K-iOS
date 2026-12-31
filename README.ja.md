# MPX68K for iOS

[English](README.md) | 日本語

**iPhone / iPad** 向けのシャープ X68000 エミュレータです。px68k のエミュレーションコアに、UIKit・SpriteKit・Swift で作った iOS ネイティブの画面を組み合わせています。

## 主な機能

- px68k コアと Musashi（MC68000 CPU コア）による X68000 のエミュレーション。
- フロッピーディスク `.dim` `.xdf` `.2hd` `.d88` `.hdm`（2 ドライブ）。
- ハードディスクイメージ `.hdf` `.hds`。
- アプリの Documents フォルダにあるイメージのディスク一覧と、ファイル App などからの取り込み。
- タッチ操作: 8 方向の仮想ジョイスティックと A/B ボタン、トラックパッド式のマウス、画面上の X68000 キーボード。
- ハードウェアキーボードと対応するゲームコントローラ。
- FM 音源と ADPCM。ROM を用意すれば内蔵 SC-55 または MT-32 / CM-32L で MIDI を鳴らせます。外部 MIDI にも対応。
- iPhone / iPad の向きや使える表示領域に合わせた画面と操作系の配置。
- ディスクメニューから CPU クロック（1〜50 MHz、既定 24 MHz）と Turbo / No-Wait の速度モードを選択。
- ジョイスティック 1 の CYBER STICK（アナログモード）エミュレーション（ディスクメニューで選択）。

### iPhone Duo

iPhone Duo（iOS 27.1 以降）では、持ち方に合わせて画面構成が変わります。

- **閉じた状態・全開:** 全画面表示で、タッチ操作を重ねて表示。
- **L 字・ノート PC 持ち:** 上半分に X68000 の画面、下半分は X68000 キーボード・仮想パッド・トラックパッド・サウンドモニターから選択。キーボードの上のランプ列に FDD0 / FDD1 のアクセス、HD BUSY、キーボード LED（かな・ローマ字・コード入力・CAPS・INS・ひらがな・全角）を表示。
- **本の持ち方:** 片側に画面、もう片側にドライブベイ（フロッピー 2 台とハードディスク。アクセスランプ、ディスク名、取り出しボタン。スロットをタップするとそのドライブのディスクメニュー）。ドライブの下には、ゲームが MIDI を送っている間は内蔵 SC-55 / MT-32 の液晶、それ以外は小さな OPM モニターを表示。
- **ヒンジ:** 約 50° より閉じるとブラウン管の電源を切ったような演出になり、開き直すと画面が戻ります。CYBER STICK を選んでいるときは、ヒンジの角度がスロットルになります（80° 以下でいちばん手前、170° 以上でいちばん前）。

### サウンドモニター

MMDSP 風の OPM（YM2151）と ADPCM のモニターです。FM 8 チャンネルそれぞれの音名、7 オクターブの鍵盤、ピーク保持つきレベルメーター、パン、アルゴリズム（チャンネル 8 がノイズのときは `NOIS`）と、ADPCM の再生状態、LFO、ADPCM のサンプリング周波数を表示します。FM 音源エンジンは内部状態を出さないので、レベルはレジスタへの書き込みから推定しています。

ゲームが内蔵 MT-32 に MIDI を送っている間は、MT-32 の表示に切り替わります。パート 1〜8 とリズムの 9 段で、音色名、鳴っている音をすべて示す鍵盤（和音も表示）、レベルメーター（ベロシティとパートの音量から推定）、パンを表示します。最後の MIDI から 10 秒で OPM に戻ります。モニターをタップするたびに、もう一方の表示に切り替わります。見出しに `HOLD` と出ている間は、MIDI の有無にかかわらず選んだ表示のままです。

内蔵 SC-55 のときは、同じ形で 16 パートを表示します。音色名（ドラムパートはドラムセット名）、鳴っている音、レベル、パン（ランダムは `RND`）です。このレベルは推定ではなく、本体の液晶のバーと同じく各パートの音から測ったものです。外部 MIDI はここには表示しません。

## 動作環境

- **iOS / iPadOS 17.0 以降**の iPhone / iPad（arm64）。iPhone Duo の姿勢別レイアウトとヒンジの機能は **iOS 27.1 以降**。
- ソースからビルドするには **Xcode 27.1 以降**の入った Mac（[ソースからのビルド](#ソースからのビルド)を参照）。
- 起動に必要な IPL-ROM はアプリの初回起動時に取得できます。手元にある ROM を使うこともできます。

## ROM とディスクイメージの用意

初回起動で **配布サイトから IPL-ROM を取得…** → **ダウンロード** を選ぶと、[X68000 LIBRARY](http://retropc.net/x68000/software/sharp/x68bios/) からシャープが無償公開した X68000 EXPERT の IPL-ROM 1.0 を取得します。アプリは展開した ROM と許諾条件の SHA-256 を照合し、許諾条件を表示します。内容を確認し、同意できる場合は **同意して保存** を選んでください。ROM と許諾条件が端末に保存されます。アプリに ROM は含まれていません。

`CGROM.DAT` がない場合は **内蔵フォントで起動** を選ぶと、端末のフォントから文字を生成できます。後から `CGROM.DAT` を追加すると、そちらを優先します。

手元の ROM を使う場合は、次のどちらかを選べます。

- XEiJ の統合 ROM（1 MiB、1,048,576 バイト）：`IPLROM.DAT` または `XEIJROM.DAT` の 1 ファイルだけで起動できます。`CGROM.DAT` は不要です。
- 分割 ROM の `IPLROM.DAT`（128 KiB）。`CGROM.DAT`（768 KiB）は任意です。

選択画面から取り込んだ統合 ROM は、従来のファイルを上書きしないよう `XEIJROM.DAT` として保存し、起動時に優先します。分割 ROM に戻すには、`XEIJROM.DAT` をフォルダの外に移し、128 KiB の `IPLROM.DAT` を置いて再起動してください。

初回起動時、足りない ROM があると選択画面が出ます。ファイル App で次の場所にコピーしてもかまいません。

```text
このiPhone内（またはこのiPad内）
└── MPX68K for iOS
    └── MPX68K
```

ディスクイメージも同じ `MPX68K` フォルダに置きます。アプリのディスクメニューから選ぶか、**その他の場所…** でファイル App などから取り込めます。フロッピーとハードディスクは拡張子で判別します。

すぐ試せるように、ディスクを 3 枚同梱しています。シューティングゲーム **HARBOR RAID**、対戦ゲーム **TANKDUEL**（[説明](tools/tankduel/README.md)）、SC-55 / MT-32 の MIDI デモ **MIDITEST** です。初回起動時に `MPX68K` フォルダへコピーされ、起動ディスクの選択画面の **ディスク一覧から選択…** とディスクメニューに出ます。不要なら削除でき、削除したものは戻りません（[同梱ディスクについて](tools/bundled-disks/README.md)）。

ROM には著作権があります。使用が認められた入手元のものだけを使ってください。ROM イメージをこのリポジトリに追加したり、アプリと一緒に配布したりしないでください。

### 内蔵 MIDI 音源（任意）

内蔵音源を使うには、ROM ファイルを同じ `MPX68K` フォルダに置いてアプリを再起動します。

- **SC-55 / SC-155 / SC-55mkII:** MPX68K 独自の SC-55 エンジンで対応しています（[SC55Native.md](SC55Native.md)）。`sc55_rom1.bin` `sc55_rom2.bin` `sc55_waverom1.bin`〜`sc55_waverom3.bin` のほか、SC-55 v1.21・SC-155・SC-55mkII の既知 ROM セットは SHA-256 で判別するためファイル名は問いません。
- **MT-32 / CM-32L:** 対応するコントロール ROM と PCM ROM（Munt `libmt32emu`）。

既知の SC-55 系および MT-32 の ROM は内容で判別するので、ファイル名は問いません。MIDI メニューで「外部 MIDI」「内蔵 SC-55」「内蔵 MT-32」を切り替えます。これらの ROM も含まれていません。

ROM がない音源は、**SoundFont** で代用できます。MIDI メニューでその音源を選ぶと、フリーの MuseScore_General（MIT ライセンス、約 216 MB。アプリには含まれません）のダウンロードを案内します。手持ちの SoundFont 2（`.sf2`）を `MPX68K` フォルダに置くと、そちらを優先します。代用するかどうかは音源ごとに決まり、ROM がある音源は必ず ROM で鳴ります。音色は実機と異なり、ゲームが MT-32 に独自に定義した音色は、内蔵の音色に置き換わります。

### メインメモリ

実機と同じく、メインメモリの容量は SRAM の設定値で決まります（変更するまでは 1 MB）。MXDRV などがメモリ不足を訴えるときは、`SWITCH.X` で容量を増やしてリセットしてください。

## 操作

- **仮想ジョイスティック:** 8 方向と A/B ボタン。方向パッドをカーソルキーとして使う設定もあります。
- **タッチマウス**では、1 本指でなぞるとポインタが移動します。1 本指タップで左クリック、長押ししてから動かすと左ドラッグできます。2 本指タップで右クリックできます。VisualShell のメニューは、2 本指で触れて開き、そのまま項目までなぞって指を離すと選択できます。対応するポインティングデバイスをつないだ iPad ではホバーも使えます。
- **LEFT（左クリック）と RIGHT（右クリック）** は専用トラックパッド（TRACKPAD）の下にだけ表示されます。どちらかを押したまま、別の指でパッドや画面をなぞると、そのボタンでドラッグできます。専用パッドが出ないときも、画面上でタップやドラッグができます（仮想ジョイスティック表示中を除く）。
- **画面上のキーボード:** ファンクション・編集・カーソル・修飾キーを含む JIS 配列の X68000 キーボード。iPhone と iPad の横向きでは、左にあるキーボードのボタンで表示・非表示を切り替えます（横向きでは画面が縮んで場所を空けます）。iPad の縦向きでは、画面の下の切り替えで選びます。
- **ハードウェアキーボード・ゲームコントローラ:** 対応する機器をつなぐと、タッチ操作の代わりに使えます。
- **8BitDo Zero 2:** R+START で電源を入れ（キーボードモード）、SELECT を 3 秒押して iOS の Bluetooth 設定でペアリングし、ディスクメニューの「ジョイスティック」→「8BitDo Zero 2（キーボードモード）」をオンにします。十字キーと A/B がジョイスティックになり、X/Y は A/B の連射、L/R は B です。CYBER STICK を選んでいるときの割り当ては拡張ゲームパッドと同じです。オンの間、Zero 2 が送る文字（C〜K、M〜O）はハードウェアキーボードから入力できません（Control・Option・Command と同時に押した場合を除く）。
- **CYBER STICK:** ディスクメニューの「ジョイスティック」で「CYBER STICK（アナログ）」を選び、仮想パッドを開きます。表示が KEY の場合はタップして CYB に切り替えます。左のスティックは上下・左右とも 256 段階で、指を離すと中央に戻ります。右のボタンは同時押しできます。親指を置く右下の A/B（実機のスティックのトリガー）を大きくし、その上に D/E1/E2（実機ではスロットル側）、B の左に C、いちばん上に SELECT/START を並べています。Duo を本のように持つと、左画面の左下にスティック、右画面の右下にボタンが出ます。iPhone Duo ではスロットルがヒンジに連動し、変わると THROTTLE の表示が少しの間出ます。それ以外の端末ではスロットルは中央のままです。
  - ディスクメニューの「ジョイスティック」→「CYBER STICK の設定」で、実機（XE-1AJ）のスイッチや特殊モードに当たる設定を変えられます。
    - A / B ボタン: 通常・連射（押している間）・連射固定（押さなくても連射）。連射中のボタンには「連射」「固定」と表示されます。連射の速さは 8 / 12 / 16 回/秒。連射はエミュレートした CPU の時間で数えます。
    - スティックの移動量: 標準・1.5 倍（AP モード）・2 倍。外付けコントローラにも効きます。
    - スティックの中心: 固定、または触れた位置（スティックの左側のどこに指を置いてもそこが中心になる）。
    - スティックの前後を反転、スロットルの前後を反転（閉じるほど前）。
    - A′ / B′ ボタンを表示: XE-1AJ 本体にはないボタンなので、既定では出しません。
  - 外付けコントローラでは左スティックで方向を操作します。十字キーでは各方向に最大まで倒せます。A/B/X/Y は A/B/C/D、L1/R1 は E1/E2、L2/R2 は A′/B′、Menu/Options は START/SELECT に対応します（搭載ボタンのみ）。
  - [シャープの AJOY.X](http://retropc.net/x68000/software/hardware/analog/ajoy/) の仕様に合わせ、A′/B′ は独立した入力に加え、A/B と共通のビットにも反映します。

## ソースからのビルド

1. リポジトリを取得します。

   ```bash
   git clone https://github.com/YosAwed/MPX68K-iOS.git
   cd MPX68K-iOS
   ```

2. **Xcode 27.1 以降**で `MPX68K iOS.xcodeproj` を開きます。
3. **MPX68K iOS** スキームと、iPhone / iPad のシミュレータまたは接続した実機を選びます。
4. ビルドして実行します。実機に入れるには Apple Developer アカウントでの署名が必要な場合があります。

ビルドには iOS 27.1 以降の SDK を使ってください。iOS 27.0 などの古い SDK には iPhone Duo の配置とヒンジの API がないため、ビルドは「cannot find 'UIArrangementViewController' in scope」というエラーで止まります。先に `sh tools/check_ios_build_env.sh` を実行すると、SDK が足りているかを確認できます。`xcode-select` が別の Xcode を指している場合は、コマンドラインで `DEVELOPER_DIR` を指定します。

```bash
DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer xcodebuild \
  -project "MPX68K iOS.xcodeproj" -scheme "MPX68K iOS" -configuration Debug \
  -destination 'generic/platform=iOS Simulator' build
```

プロジェクトファイルは `tools/generate_ios_project.py` で生成しています。ソースファイルを追加・削除したら再実行してください。

iPhone Duo シミュレータを使うには、iOS 27.1 のシミュレータランタイムを入れて「iPhone Duo」のデバイスを作ります。Debug ビルドをシミュレータで動かすと、ヒンジの代わりに画面左上に HINGE スライダーと CRT ボタンが出ます。セットアップの詳細とシミュレータの癖は [docs/IOS_HANDOFF.md](docs/IOS_HANDOFF.md) を参照してください。

## コアのテスト

エミュレータコアのテストは Xcode も ROM もなしで実行できます。

```bash
make -C tests/core
make -C tests/core musashi
make -C tests/mt32
make -C tests/sc55
make -C tests/soundfont
```

`swiftc` があれば `make -C tests/core` で XEiJ 統合 ROM も合成データで検証します。単独で実行するには `sh tests/xeijrom/run-host-tests.sh` を使います。

実 ROM での検証用に、`tests/mt32` には `rom` ターゲット（例: `make -C tests/mt32 rom ROM_DIR=...`）、`tests/sc55` には `native` ターゲット（例: `make -C tests/sc55 native ROM_DIR=...`）があります。

コアテストの一部（`test_scc_rs232c`）は loopback TCP で待ち受けます。待ち受けソケットを禁止するサンドボックス環境では、その部分だけが落ちて他は通ります。これはコアの退行ではなく環境の制限として扱ってください。GitHub Actions（`.github/workflows/build.yml`）では、このホスト側テスト、生成済み iOS プロジェクトの鮮度確認、iOS アプリのビルド（ランナーに iOS 27.1 以降の SDK がある場合。ないときは警告を出してビルドだけ飛ばす）を実行します。macOS 版は別リポで開発しているため、ここではビルドしません。

## ディレクトリ構成

- `MPX68K iOS.xcodeproj` — iPhone / iPad アプリのプロジェクト。
- `X68000 iOS/` — iOS アプリのライフサイクル、画面配置、タッチ操作、ディスク一覧、iPhone Duo の姿勢別パネル（`DuoPanels.swift`）、サウンドモニター（`SoundMonitorView.swift`）。
- `X68000 Shared/` — 共有の Swift 部分とエミュレータのコード。
- `X68000 Shared/px68k/` — X68000 ハードウェアのエミュレーションコアと Musashi MC68000 CPU コア（`m68000/musashi/`）。
- `X68000 Shared/SC55Native/` — MPX68K 独自の SC-55 / SC-155 / SC-55mkII 音源エンジン。
- `X68000 Shared/MT32/` — Munt `libmt32emu` による内蔵 MT-32 / CM-32L 音源。
- `X68000 Shared/SoundFont/` — ROM がない音源の代わりに鳴らす SoundFont シンセ。
- `c68k/` — ホスト側テストの比較用 M68000 CPU コア（アプリには含まれません）。
- `tests/` — エミュレータコアと内蔵 MIDI 音源のホスト側テスト。
- `tools/` — プロジェクト生成スクリプトと確認用ディスクのソース（CPU 速度、CRT モード、CYBER STICK など）。
- `docs/` — iOS 移植の設計メモ（[IOS_PORT_PLAN.md](docs/IOS_PORT_PLAN.md)）と開発の引き継ぎメモ（[IOS_HANDOFF.md](docs/IOS_HANDOFF.md)）。

## クレジットとライセンス

MPX68K は px68k エミュレータをもとにし、ほかの上流のコンポーネントも含んでいます。ライセンスの概要は [LICENSE](LICENSE)、上流プロジェクトのクレジットの詳細は [ATTRIBUTION.md](ATTRIBUTION.md) を参照してください。

### サードパーティについて

- **px68k**（hissorii/px68k）— 上流のエミュレータコア。Kenjo 氏の WinX68k（けろぴー）から派生しています。WinX68k の条件は `LICENSES/kero_src.txt` です。
- **[Musashi](https://github.com/kstenerud/Musashi)** — Karl Stenerud 氏の MC68000 CPU コア。MIT ライセンス。MPX68K 用に改変しています。John R. Hauser 氏の **SoftFloat** 2b を含みます。告知とライセンス本文は `LICENSES/THIRD_PARTY_NOTICES.txt` です。
- **C68K**（Stephane Dallongeville 氏）— MC68000 CPU エミュレータ。GPL-2.0-or-later（`LICENSES/GPL-2.0.txt` を参照）。ホスト側テストの比較用で、アプリには含まれません。
- **fmgen** — FM/PSG 音源の実装。Copyright (C) cisc 1998, 2003. px68k / MPX68K 用に改変しています。[原文の利用条件（EUC-JP）](X68000%20Shared/px68k/fmgen/readme.txt)と[改変内容](X68000%20Shared/px68k/fmgen/MODIFICATIONS.md)を参照してください。
- **[Munt libmt32emu](https://github.com/munt/munt)** — 内蔵 MT-32 / CM-32L 音源。LGPL-2.1-or-later（`X68000 Shared/MT32/COPYING.LESSER.txt` を参照）。
- **MuseScore_General** SoundFont — S. Christian Collins 作（Frank Wen の FluidR3、Michael Cowgill の FluidR3Mono が元）、MIT。アプリには含まず、利用者が求めたときだけ取得します。表記は `LICENSES/THIRD_PARTY_NOTICES.txt` にあります。
- **d68k**、**BSD のホスト／ファイル入出力コード**、**AnalogJoystick**、**SHA-1（Micael Hildenborg 氏）** — 告知とライセンス本文は `LICENSES/THIRD_PARTY_NOTICES.txt` です。

This product includes software developed by NONAKA Kimihiro.
This product includes software developed by TooLs GmbH.

*SHARP X68000 は SHARP CORPORATION の商標です。本プロジェクトは SHARP CORPORATION とは関係ありません。*
