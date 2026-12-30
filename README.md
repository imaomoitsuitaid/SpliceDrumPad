# Splice Drum Pad

ダウンロード済みの Splice 素材を並べて、ドラムパターンを打ち込むプラグイン（VST3 / 単体アプリ、Windows）。JUCE 8 で作っています。
素材そのものは入っていません。PC にあるファイルをその場で読みます。

## 使い方

| やりたいこと | 操作 |
|---|---|
| 素材フォルダ | 最初は `Documents\Splice\Samples\packs` を自動で探します。左上のボタンで変更、新しくダウンロードした時は「Rescan」 |
| 音を選ぶ | 右でトラックを選び、左の一覧をクリック（押すたびに鳴ります）。↑↓キーで次々に試せます。一覧からトラックへドラッグもできます |
| 絞り込み | 種類のボタン、検索（スペース区切り）、☆ の「Favorites only」（☆ は一覧と、右の各トラックのどちらからでも付け外しできます）、余韻が短い音だけの「Dry only」 |
| 打ち込み | マス目をクリックでオン／オフ、横になぞると続けて入力。マウスホイールで強さ、右クリックで連打（1 マスに 2〜8 発） |
| パターン | A〜H の 8 個、1 / 2 / 4 小節。Shift を押しながら A〜H で今のパターンをコピー。「Patterns...」に出だしの型 |
| 音の調整 | Volume、Pan、Pitch、Start、Length。「Make dry」は 90 ms で切ってドライにします。Length で微調整 |
| ループ素材 | 自動でテンポに合わせます（音の高さはそのまま）。マス目をオフにした所だけ鳴らなくなります。速さが合わない時は「Loop」で長さを指定 |
| 音のプリセット | 左上の「Sound presets」で名前を付けて「Save」。音とその設定、全体の音量をまとめて保存します。クリックで呼び出すと、パターンはそのままで、音だけが同じ種類どうしで入れ替わります。ミュート、ソロ、鍵は保存されず、呼び出しても今のままです。プリセットに無い種類の音は、マス目が入っていれば残ります。ファイルは `Documents\Splice Drum Pad\Presets` に 1 つずつ |
| パターンのプリセット | 「Pattern presets」で名前を付けて「Save」。今見えているパターン（マス目、強さ、連打、小節数、Swing）を保存します。クリックすると今のパターン（A〜H のうち選んでいるもの）に入り、音はそのままです。マス目は同じ種類のトラックに入り、無い種類は空のトラックが増えます。ファイルは `Documents\Splice Drum Pad\Pattern presets` に 1 つずつ |
| プリセット共通 | 呼び出しは Undo で戻せます。右端の「…」で名前の変更・上書き・削除。どのプロジェクトからでも使えます |
| ランダム | トラックのサイコロで 1 つだけ、「Random sounds」で全部。パターンはそのまま。鍵を閉めたトラックは変わりません。絞り込みはランダムにも効きます |
| 書き出し | 右上の「MIDI」「WAV」「WAV x lanes」を DAW へドラッグ。MIDI はこのプラグインを挿したトラックに置きます。ファイルは `Documents\Splice Drum Pad` に残ります |
| 1 発ずつ並べる（REAPER） | 「WAV x lanes」を REAPER のタイムラインに落とすと、音ごとに新しいトラックができ、1 発ずつ別のアイテムで並びます。続けて鳴るループは 1 本のままです。アイテムの中身は、Splice からダウンロードした元のファイルそのものです（新しい WAV は作りません）。Pitch・Start・Length・逆再生・テンポ合わせはアイテムの設定に、Volume・Pan はトラックに入るので、REAPER 側で直せます。テンポ合わせは REAPER の機能で伸び縮みします。REAPER の「元に戻す」1 回で消せます。ほかの DAW では、音ごとの長い WAV になります |
| フィル | 「Fill」タブ。下の「フィル」を見てください |

### フィル

「Fill」タブで、小節の切り替わりの直前に入るフィルを作ります。4 種類まで保存でき、それぞれ 4 枚まで重ねられます。フィルのサンプルは、終わりが小節線に揃うように置かれます。

| やりたいこと | 操作 |
|---|---|
| 音を入れる | レイヤーを選び、左の一覧をクリック。0.45 秒より長い音はテンポに合わせます |
| 入る場所 | 「every」で何小節ごとか、「Length」で長さ（1 拍〜2 小節）。「Drums stop during the fill」がオンなら、フィルが鳴り始めた所からドラムが止まります |
| 刻む | 「Random cuts」（押すたびに変わる）、「Stutter」（だんだん細かく連打）、「Uncut」（元どおり） |
| 横に動かす | 音の入ったマスを左右へドラッグ。Ctrl を押しながらドラッグするとコピー |
| まとめて選ぶ | Ctrl + クリックで 1 つずつ、Shift + クリックでそこまで全部（レイヤーをまたいでも選べます）。ドラッグ、Delete、ホイール、右クリックが選んだマス全部に効きます |
| 自分で刻む | マス目をクリックでオン／オフ、ホイールで強さ、右クリックで連打と逆再生。マスを選んで下の波形をクリックすると、そこで鳴らす部分が変わります |
| 書き出し | 右上が「Drums + fill」「Fill」「Fill x layers」に変わります |

「Play this fill」がオンの間は、DAW の再生に合わせて鳴ります。

「Play with DAW」がオンの間は、DAW の再生に合わせてパターンが鳴ります。書き出したものを置くと二重に鳴るので、ドラッグした時に自動でオフになります。

MIDI キーボードでは C2（ノート 36）から上へ、トラックの順に鳴ります。ループのトラックは、ドラムより上の C4（ノート 60）からです。1 つの音が 16 分音符 1 マス分で、上へ順に「ループの何マス目か」を表します。2 つ目のループはその上（ノート 92 から）に続き、鍵盤に入りきらない分だけチャンネル 2 以降になります。v1.2.1 までに書き出した MIDI（チャンネル 11〜16）も、そのまま鳴ります。

## 更新

右下の「Check updates」で新しい版を探し、「Update now」を押すと、DAW を開いたまま中身だけが入れ替わります（プロジェクトの内容、開いている画面、再生はそのまま。元に戻すの履歴だけ消えます）。
仕組みは `HotReload/Shell.cpp` の先頭に書いてあります。v1.0.1 以前から上げる時だけは、インストーラーと DAW の開き直しが必要です。

## ビルド

`main` に push すると GitHub Actions が Windows 用インストーラーを作ります。`VERSION` の番号を上げると Release として公開します。

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## テスト

```bash
cmake -B build-test -DSDP_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-test --target PluginTest HostTest SpliceDrumPad_VST3
./build-test/PluginTest_artefacts/Release/PluginTest work screenshot.png
./build-test/HostTest_artefacts/Release/HostTest "build-test/SpliceDrumPad_artefacts/Release/VST3/Splice Drum Pad.vst3"
```

`Tests/reaper` は、`main` 以外のブランチに push した時に、本物の REAPER で「WAV x lanes」のドラッグを試します。
