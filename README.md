# UTAU Track

REAPERのトラックに挿すと、そのトラックのMIDIをUTAUの音源が歌うVST3。1トラックに1人。歌詞はプラグインの画面で打ちます。

- 歌声は [OpenUtau](https://github.com/openutau/OpenUtau) 0.1.576 の中身（`upstream/`、変更なし）を別プログラム `UtauTrackEngine` として動かして作ります。
- 音源は、入っているOpenUtauのもの（`Documents\OpenUtau\Singers`）をそのまま読みます。OpenUtauの設定やファイルには書き込みません。
- メロディーはREAPERの機能で先に全部読むので、REAPER専用です。

## つくり

| | |
|---|---|
| `Engine/` | 歌声を作るプログラム（C#）。プラグイン1つにつき1つ動き、プラグインが閉じると終わる |
| `Source/Lyrics` | どの音符に何の歌詞が付くか。アイテムの移動、コピー、分割、接着、音符の追加と削除についていく |
| `Source/ReaperTrack` | トラックのMIDIを読む |
| `Source/Singer` | エンジンとの通信、再生 |
| `HotReload/` | REAPERを閉じずに中身を入れ替える仕組み |
| `Tests/` | 作り物の声での試験。本物のREAPERでは、キーボードで歌詞を打って書き出すところまで |

`git push` のたびにWindowsでビルドと試験が走り、コミット文に `[release]` を付けると公開します。
