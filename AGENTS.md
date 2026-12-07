# AGENTS.md

## 1. このリポジトリの目的

`analysis_caenv1742` は、2026年5月に KEK PF-AR で実施した AC-LGAD 電子ビームテストの実験データを解析するための C++ / ROOT リポジトリである。

研究の目的は、AC-LGAD ピクセルセンサーを用いたイメージングカロリメータの実現可能性を評価し、将来的な EIC/ePIC の Zero Degree Calorimeter (ZDC) への応用を検討することである。

主な解析対象は以下の通り。

- 波形、ペデスタル、ノイズ、ピーク、電荷、Time over Threshold (TOT) などの評価
- ヒット選別、ヒット多重度、ヒットマップ、チャンネル間相関
- タングステン中で生成される電磁シャワーの空間分布と各検出層の応答
- ストリップトラッカーによる入射粒子の飛跡再構成と DUT への外挿
- DUT の位置再構成、アライメント、位置残差、位置分解能の評価
- ビームエネルギーおよびタングステン枚数に対する電荷応答・エネルギー分解能の評価

本リポジトリは実験データ解析を対象とする。Geant4 シミュレーションは対象外である。

## 2. ビームテストの概要

| 項目 | 内容 |
|---|---|
| 実施時期 | 2026年5月 |
| 実験施設 | KEK PF-AR |
| ビーム | 電子 (e−) |
| ビームエネルギー | 1–5 GeV の実験条件 |
| DUT | 浜松ホトニクス (HPK) AC-LGAD ピクセルセンサー 2層 |
| センサー型式 | S16694（ピクセル DUT） |
| トラッカー | AC-LGAD ストリップセンサー 4層（上流・下流各 X/Y） |
| 吸収体 | タングステン (W) プレート |
| DAQ | CAEN V1742、DRS4、5 GS/s |
| 波形 | 1チャンネルあたり1024サンプル |

### 2.1 ピクセル DUT

- DUT Front と DUT Back の2層。
- 各層は 4 × 4 のピクセル電極（16チャンネル）、2層で合計32チャンネル。
- ピッチ: 500 µm = 0.5 mm。
- 電極幅: 100 µm。
- 名目上の読み出し領域: 2 × 2 mm²。これはシリコンチップの外形寸法とは異なる。
- 有感層厚: 30 µm。シリコン全厚: 200 µm（確認済み）。
- AC-LGAD では電荷共有により1粒子が複数電極に信号を発生させる。ヒット多重度をそのまま通過粒子数とみなしてはいけない。

### 2.2 ストリップトラッカー

- Front Tracker: Front Strip X、Front Strip Y。
- Back Tracker: Back Strip X、Back Strip Y。
- 各層8読み出しチャンネル、合計32チャンネル。
- ストリップピッチ: 500 µm。名目上の読み出し幅: 4 mm。
- X/Y は測定座標を表す。ストリップ電極が延びる方向と混同しないこと。
- 有感層厚: 30 µm。シリコン全厚: 200 µm（確認済み）。
- X/Y 各層の Z 座標は異なる。単純に同一の測定面として扱わないこと。

### 2.3 実験体系

ビームは +Z 方向に進む。Front/Back はビーム上流/下流を表す。

```text
Beam e− → +Z

Front Tracker
    PCB → Front Strip X (Passive → Active)
    → Air → Front Strip Y (Active → Passive) → PCB

Back Tracker
    PCB → Back Strip X (Passive → Active)
    → Air → Back Strip Y (Active → Passive) → PCB

ZDC prototype / DUT
    [Optional extra W plates]
    → Air → [Fixed W] → PCB → DUT Front (Passive → Active)
    → Air → [Fixed W] → PCB → DUT Back  (Passive → Active)
```

- PCB 厚: 1.6 mm。ビーム通過部に開口なし。
- W は1枚あたり3.5 mm（約1放射長）。
- 実験体系の W 総枚数は 0、2、3、4、5、6 に対応する。W×0 では固定 W も存在しない。W×2 以上では DUT Front/Back の上流に各1枚の固定 W があり、残りは DUT Front より上流の追加 W。
- 追加 W は最大4枚。最下流の追加 W の下流面と DUT Front 固定 W の上流面の間隔は8.6 mm。
- W と PCB の XY 外形は10 cm以上ある。正確な外形は未確認であり、実験データ解析に必要な場合は実測値を確認する。

| W 総枚数 | 固定 W | 追加 W | DUT Front までの W 枚数 | DUT Back までの W 枚数 |
|---:|---:|---:|---:|---:|
| 0 | 0 | 0 | 0 | 0 |
| 2 | 2 | 0 | 1 | 2 |
| 3 | 2 | 1 | 2 | 3 |
| 4 | 2 | 2 | 3 | 4 |
| 5 | 2 | 3 | 4 | 5 |
| 6 | 2 | 4 | 5 | 6 |

上表は物理配置の定義であり、各 Run の実際の条件は Run 管理情報で確認すること。W 枚数を DUT Front までの枚数や放射長と混同しないこと。PCB 等の物質量は表に含めない。

## 3. DAQ と入力データ

### 3.1 ハードウェア・波形

- Digitizer: CAEN V1742（2 boards × 32 channels = 64 channels）。
- サンプリングレート: 5 GS/s（名目サンプル間隔 0.2 ns = 200 ps）。
- 1波形は1024サンプル。名目取得窓は204.8 ns。
- 主に負極性のパルスを解析する。
- サンプル番号、時間（ns）、ADC 値、電圧、電荷の単位を区別する。DRS4 の時間校正・振幅校正や増幅率の扱いは既存コードとデータ仕様を確認すること。名目サンプル間隔は校正済み時間軸を保証しない。

### 3.2 Raw waveform ROOT

過去に確認した入力形式:

```text
 data/root/run_XXXXX.root
   TTree: tree
     ev_id                 Long64_t (/L)
     amp_b0_ch00[1024]      Float_t (/F)
     ...
     amp_b0_ch31[1024]
     amp_b1_ch00[1024]
     ...
     amp_b1_ch31[1024]
```

- Tree のタイトルが `Pedestal-corrected` のファイルを確認済み。タイトルだけを根拠に後段の baseline 処理を削除しないこと。
- ファイルによって entry 数は異なる。固定のイベント数を仮定しないこと。
- ROOT の TTree に複数の cycle が存在する場合は、既存 Reader の選択規則を確認すること。
- `ev_id` と TTree の entry index を同一視しないこと。
- Raw ファイルは大容量であり、元データを変更・上書き・削除しないこと。

## 4. チャンネルマッピングと座標系

### 4.1 Digitizer channel と検出器

| Board | Channel | 検出器 |
|---:|---|---|
| 0 | 0–7 | Front Strip X |
| 0 | 8–15 | Front Strip Y |
| 0 | 16–23 | Back Strip X |
| 0 | 24–31 | Back Strip Y |
| 1 | 0–31 | DUT Front/Back のピクセル（各16 ch） |

上表は検出層の区分であり、物理ストリップ番号やピクセルの (x,y) 順序まで示すものではない。

- `include/channel_map.h` などの既存 mapping を正とする。
- `Digi2CorrectStripPosition`、`Digi2PixelPosition`、`Digi2Lgad` など既存の変換処理を確認して再利用する（関数名・配置は現行コードで確認）。
- Board 1 の channel を単純に `ch / 16`、`ch % 4` などで DUT ID / ピクセル座標へ変換しないこと。
- 過去の解析で使用しなかった Board 1 のチャンネル: 1, 8, 16, 18, 28。これは過去の不良チャンネル候補であり、全 Run・全条件共通とは断定しない。現行の mask 設定を確認すること。

### 4.2 センサーの Z 座標

解析で使用してきた実験座標系（単位 mm）:

| 検出層 | Z [mm] |
|---|---:|
| Front Strip X | -22.0 |
| Front Strip Y | 2.0 |
| Back Strip X | 353.0 |
| Back Strip Y | 377.0 |
| DUT Front | 468.5 |
| DUT Back | 488.0 |

これらはビーム側から見たシリコン上流面の位置である。既存の `DetectorsOpticalPosition` 等の座標定義を優先し、原点や基準面を勝手に変更しないこと。測定面を有感層中心として補正する場合は、センサーの向きに応じた補正を明示し、既存の再構成との互換性を検討すること。

X/Y のローカル座標は、名目上の読み出し領域中心を原点とする。物理チャンネル順序の変換後に、ピッチから座標を計算する。

```text
Strip (8 strips): u = (i - 3.5) * 0.5 mm    (i = 0..7)
Pixel (4 x 4):    x = (ix - 1.5) * 0.5 mm  (ix = 0..3)
                  y = (iy - 1.5) * 0.5 mm  (iy = 0..3)
```

ローカル座標とアライメント補正後の座標を混同しないこと。X/Y の反転・回転は実装済みの mapping に従う。

## 5. Run 情報

過去の解析で参照した代表的な Run。網羅的な Run リストではない。

| Run | ビームエネルギー | W 条件 / 用途 |
|---|---:|---|
| 05088 | 2 GeV | W×2 |
| 05174 | 5 GeV | W×2 |
| 05265 | 5 GeV | W×6 |
| 05434–05438 | 要確認 | アライメント用 Run |

Run の条件は、現行の Run リスト、取得時ログ、設定ファイルを優先すること。表の情報は過去の解析で参照した条件であり、バイアス電圧、入射位置、トリガー条件などはここでは確定していない。Run 番号だけから未記載条件を推測しないこと。

## 6. 解析パイプライン

```text
Raw waveform ROOT
    ↓ feature_extractor
Feature ROOT（イベント・チャンネル単位）
    ↓ hit_extractor
Hit ROOT（選別されたヒット）
    ↓ through_event_extractor / MatchedHitAnalyzer
Through Event ROOT（マッチング・位置再構成）
    ↓ analysis applications
Histogram / graph / fit / physics results
```

補助アプリケーションとして `waveform_map`、`feature_summary`、`correlation_summary`、`hit_event_checker`、`waveform_search`、`analysis_alignment`、`analysis_sumcharge` などが過去に使用されている。実際の名称、CLI、入出力形式は `README`、`Makefile`、`app/`、`src/`、`include/` を確認すること。

### 6.1 Feature extraction

波形ごとに主に次の物理量を取得する。

- Pedestal / baseline、noise。
- `peak_adc`、`peak_time`（負極性パルスの最小値と位置）。
- 各 threshold の立ち上がり・立ち下がり時刻（交差点の線形補間）、charge、TOT、slope。

過去の実装ではペデスタルに先頭付近のサンプルを使用し、ピーク探索・選別には sample 110–220 付近の条件が用いられた。複数の閾値配列や pedestal 区間が使用されているため、これらは一律の固定条件ではない。現行の extractor、設定値、branch 命名を確認すること。

- TOT は同じ閾値に対する fall time と rise time の差。
- Charge は既存実装の積分区間・baseline・符号・単位に従う。閾値以下の波形の積分が使われている実装がある。ADC 積分値を校正なしに fC と表記しないこと。
- 閾値の配列添字と物理的な ADC 閾値を混同しないこと。

### 6.2 Hit extraction

- Feature ROOT に対し、ピーク、時刻、TOT、相関カット、不良チャンネル除外などを適用する。
- ストリップと DUT では信号特性が異なり、異なる条件を使用する場合がある。
- `CorrectThresTracker`、`CorrectThresDut`、`RejectAllDut` 等の過去の選別モードがある。名称から意味を推測せず、現行の条件分岐を確認すること。
- Hit の代表的な情報: `evt`, `board`, `ch`, `charge`, `tot`, `fall_time`, `raise_slope` 等。正確な型、枝名、保存粒度は Reader と Writer を確認すること。
- カットの変更は選別効率や電荷・位置分布を変えるため、解析条件を明示し、既存条件の結果を上書きしないこと。

### 6.3 Through event extraction / position reconstruction

- `Is6Through` は4つのストリップ層と2つの DUT 層の全6層にヒットが存在するイベントを選別する処理として使用されている。
- ストリップは同じ層のヒットをクラスタ化し、既存の隣接条件・ヒット数条件に従って重み付き重心を求める。
- DUT はピクセルヒットから位置を再構成する。過去に全ヒット重み付き重心、Seed3×3、AxisNeighbor 等が検討された。現行の再構成モードを維持すること。
- 重み付き重心の基本式（重みの定義は現行コードに従う）:

```text
u_reco = sum_i(w_i * u_i) / sum_i(w_i)
```

- Front/Back の X 測定面および Y 測定面から独立に直線を求め、各 DUT の Z 座標まで外挿する。

```text
slope_x = (x_back - x_front) / (z_back_x - z_front_x)
x_pred(z) = x_front + slope_x * (z - z_front_x)
```

Y も同様。X/Y で異なる Z 座標を使用すること。

- Through Event の過去の出力情報: `evt`, `strip_position_front/back`, `dut_position_front/back`, `extrapolated_front/back`, `slope_x/y` 等。
- `total_charge_front`、`total_charge_back` の追加作業履歴がある。各 DUT に属する選別済みピクセルヒットの charge の合計を意味する。現行の `MatchedHitAnalyzer`、構造体、Writer、Reader に実装が揃っているか確認すること。
- 出力先の過去の構造: `data/through_event/<feature_condition>/<hit_condition>/<reconstruction_condition>/`。現在のパス・命名規則を優先すること。

6層ヒット必須条件を効率測定や無条件のエネルギー応答評価に流用すると、DUT のヒットを要求することによる選択バイアスが生じ得る。評価目的に応じた母集団を定義すること。

## 7. 物理解析に関する注意

### 7.1 アライメントと位置分解能

- トラッカーからの外挿位置と DUT の再構成位置の残差を評価する。
- アライメントは残差の平均等から検出層間のオフセットを求める。補正の符号はコードで確認し、二重補正を避けること。
- 過去の中心座標基準の補正値の例（mm）:

| 対象 | X | Y |
|---|---:|---:|
| Strip | -1.07 | -1.92 |
| DUT Front | -1.69 | -2.66 |
| DUT Back | -1.70 | -2.74 |

これらは特定のアライメント条件で得られた過去の値であり、新しい Run や再構成方式に無条件に適用してはならない。どの量に加算・減算するかは現行コードを参照すること。

- 残差分布の幅には DUT の測定誤差、トラッカーの外挿誤差、多重クーロン散乱、シャワーの広がりなどが含まれる。残差の Gaussian sigma を DUT 固有の位置分解能と無条件に同一視しないこと。

### 7.2 電荷応答・エネルギー分解能

- ビームエネルギー、W 総枚数、センサー層、バイアス、位置、選別条件を区別すること。
- 各 DUT の total charge とビームエネルギーとの関係を調べる。Front/Back の合算を使用する場合は明示すること。
- 同じ物理条件のイベントを比較し、分布の平均・標準偏差、または妥当なフィットの平均・幅を使い分けること。
- `sigma_Q / mean_Q` は電荷応答の相対幅である。エネルギーへの校正・応答の線形性・選別や有限読み出し領域の影響を確認してからエネルギー分解能として解釈すること。
- DUT はシャワーの一部分をサンプリングする小面積センサーであり、ビームの全エネルギーを測定する完全収容型カロリメータではない。
- 負極性パルスの積分値を用いる場合は電荷の符号規約を確認する。欠損値、ゼロヒット、異常な分母の扱いを明示すること。

## 8. Codex に対する実装方針

### 8.1 既存コードの尊重

- 作業開始時に `README`、`Makefile`、該当する `app/`、`src/`、`include/` の実装を確認する。既存の Reader、Writer、条件定義、チャンネルマッピングを再利用する。
- 実験上の意味を理解してからコードを変更する。ROOT branch 名、条件ディレクトリ名、CLI オプション、座標系、符号、単位を理由なく変更しない。
- この文書は実験の背景と解析方針を記述するもので、現行コードの完全な仕様書ではない。食い違いがある場合は、物理的に重要な変更を自動で決定せず、差異を明示する。
- 依頼範囲外のリファクタリングや大規模な命名変更を避ける。既存の C++ スタイル・ビルド構成に合わせる。
- 実験条件、選別条件、校正値を推測してハードコードしない。未確定の値は明示する。

### 8.2 ROOT データの変更

- Branch 追加時は、関連するデータ構造、Writer、Reader、利用側アプリケーションを確認する。
- 過去の ROOT ファイルとの互換性を考慮する。欠落した branch を無条件に 0 とみなさない。必要に応じて明示的なエラーや NaN 等を使用し、その方針を文書化する。
- イベントの grouping や matching は既存のイベント ID と保存粒度に従う。単純な entry index の一致を仮定しない。
- 上流のデータが変わらない変更であれば、不要な raw / feature / hit の再生成を行わない。
- 大容量ファイルや実験データの削除、上書き、再生成は明示的な指示なしに実行しない。

### 8.3 ビルド・検証

- 主な環境: Linux、C++、ROOT、Makefile。過去に he06 (AlmaLinux) とローカル openSUSE / WSL、ROOT 6.38–6.40 系を使用。
- サーバー側とローカル側で ROOT / compiler / shared library の環境が異なる。`root-config --version`、`which root-config`、現行 `Makefile` を確認し、既存の環境設定を使用する。
- 変更後は可能な範囲で対象のビルド、小規模な入力による試験、出力 tree/branch の確認を行う。全 Run の一括処理は依頼されていない限り実行しない。
- 既存の検証記録（例: `verification/20261129_waveform/`）を維持する。
- 作業報告では変更したファイル、物理的意味・仕様の変更、互換性、実行した検証、未検証事項を示す。検証していないことを成功と報告しない。

