# アプリに同梱するディスク

App Store 版に入れるディスクイメージです。`tools/tankduel/tankduel.xdf` と合わせた 3 枚を、アプリが初回起動時に `Documents/MPX68K` へコピーします（`X68000 iOS/BundledDisks.swift`）。

| ファイル | 一覧での名前 | 内容 |
|---|---|---|
| `harborraid.xdf` | `HARBOR RAID.xdf` | 縦スクロールシューティング HARBOR RAID（`FAINTG.X`）。作者は MPX68K と同じ。[リリース `sample-faintg`](https://github.com/YosAwed/MPX68K/releases/tag/sample-faintg) のゲームを Halfling68k で起動する版 |
| `miditest.xdf` | `MIDITEST.xdf` | SC-55 / MT-32 の MIDI デモ（`MIDIDEMO.X`）。MIDI ボード CZ-6BM1 を直接操作する。最初に 1 か 2 のキーで音源を選ぶ（仮想パッドでは選べない） |
| `../tankduel/tankduel.xdf` | `TANKDUEL.xdf` | 対戦ゲーム TANK DUEL（[説明](../tankduel/README.md)） |

- **Human68k のファイル（`HUMAN.SYS`、`COMMAND.X`、`KEY.SYS`、`USKCG.SYS` など）は入れない。** シャープ / ハドソンの著作物なので、代わりに [Halfling68k](https://github.com/yunkya2/halfling68k) 0.1（MIT ライセンス）で起動する。
- どちらのプログラムも elf2x68k の newlib を使う。Halfling68k と newlib の通知は `LICENSES/THIRD_PARTY_NOTICES.txt` と `LICENSES/COPYING.NEWLIB.txt` にあり、アプリにも入る。
- 作り直すときは、入れるファイルだけのフォルダを用意し、Halfling68k に付属の `mkxdf.py` を使う。

  ```bash
  python3 mkxdf.py <フォルダ> miditest.xdf --label MIDITEST
  ```

- ディスクを足すときは、`BundledDisks.swift`、`tools/generate_ios_project.py` の `IOS_RESOURCES`、`tools/release/archive_ios.sh`、`.gitignore` の 4 か所を直す。
