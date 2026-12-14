# エネルギー応答解析

新しい入口は `app/analysis_energy_resolution.cpp`。既存のsrc/include、Reader、Makefileは変更しない。
ROOTとROOT付属の `nlohmann/json.hpp` を使う単独のC++プログラム。

## ビルドと実行

ROOTの環境を有効にし、プロジェクト直下で実行する。

```bash
mkdir -p bin
crg++ -O2 -Wall -Wextra app/analysis_energy_resolution.cpp -o bin/analysis_energy_resolution

./bin/analysis_energy_resolution \
    data/through_event/correct_threshold/CorrectThresTracker-CorrectThresDut/NewAlignmentStrip-Shower2HitNewAlignment \
    result/energy_response/initial
```

`crg++` がない環境では次を使用する。

```bash
c++ -O2 -Wall -Wextra app/analysis_energy_resolution.cpp \
    -o bin/analysis_energy_resolution $(root-config --cflags --libs)
```

引数は `input.root_or_directory output_directory [run_metadata.csv]`。
入力は単一ROOTファイル、または同じ条件ディレクトリ直下のROOTファイル。再帰探索はしない。
メタデータCSVは省略時に実行位置・入力パスの祖先から `data/run_metadata.csv` を探す。
外部の入力・メタデータを使う場合は第3引数でCSVを明示する。`--help` も使用可能。
出力先は新規または空のディレクトリを指定する。

### 電荷応答の縦軸を指定する

両方の解析入口で `--response-y-max FRONT BACK SUM` を使用できる。
`response.png` / PDF / ROOT canvas のFront・Back・和の縦軸を、0から指定上限へ固定する。
例：`--response-y-max 1000 5000 6000`。未指定なら従来の自動範囲。
他の図・イベント選別・統計・fitには適用しない。
非有限値・0以下の上限、平均±SEM・中央値・fitが範囲外になる指定はエラーとする。
指定値は `conditions.json` と当該図の説明JSONにも保存する。

2026-12-14のHEMTG比較用再解析は `result/energy_response/shared_axes_20261214/`。
同じJPS2026 through-eventのW=2、position=-1の6 Runを両解析へ入力した。
`inclusive/` と `central/` の対応する3パネルを同じ縦軸に揃えている。
旧保存結果のW=2の統計18行・fit3行・応答点18行は両解析とも数値一致した。
ROOT canvasの実際の軸範囲と不正指定の拒否も確認し、`validation.json`へ記録した。

## 入力と母集団

- 既存の `total_charge_front/back`、`n_hit_ch_front/back` を読み、全エントリを使用する。
- 新たな波高・S/N・charge・位置・件数のカットは加えない。0や負のchargeも残す。
- ブランチ欠損・型不整合・非有限chargeは入力エラーとし、勝手に再抽出・補完・イベント除去しない。
- 保存済みの5種類の条件メタデータを比較し、異なる条件は別系列にする。
- Run番号から `data/run_metadata.csv` のenergy/nw/positionを参照する。
- 結合Runとメタデータ未登録Runも分布・Run別統計に含めるが、応答曲線には使わない。
  結合Runの混在による二重計数と、エネルギー・位置の推測を避けるため。理由を条件JSONとCSVに残す。
- 同じ保存条件・W枚数・位置・エネルギーの単独Runは、イベントを合算して集計する。
  W枚数や位置をまたいでエネルギー応答をフィットしない。
- front/backの単純和も評価する。ゲイン補正・MIP規格化は行わない。

## 出力

| ファイル | 内容 |
|---|---|
| `run_summary.csv` | 各Run×front/back/sumの件数、平均、幅、分位点など |
| `condition_summary.csv` | 同じ測定条件で合算した統計量と寄与Run |
| `response_fits.csv` | 平均chargeをQ=aE+bでフィットした傾き・切片・誤差・共分散・成立状況 |
| `response_points.csv` | フィット予測値、相対残差、一次較正を仮定した相対幅。幅の列は割合（%ではない） |
| `conditions.json` | 入力ファイル、保存条件、Run別の測定設定、母集団と集計定義 |
| `analysis.root` | 各図のTCanvas。ヒストグラム・グラフ・線をpad内に保存 |
| `PLOTS.md`, `plot_descriptions.json` | 実ファイルごとの日本語説明・軸・単位・Fill単位・規格化・誤差・参照ROOT canvas |
| `COMPLETE` | 図と説明書、CSV、ROOTの出力完了後に作成 |

`runs/<condition_id>/run_<run>/` には生のcharge分布、前後charge相関、ヒットch数とchargeの相関を保存。
`response/<family_id>/` にはエネルギー別の規格化分布、平均・中央値の応答、エネルギーあたりの応答、直線性の残差、
chargeの相対幅、一次較正を仮定した相対幅を保存。すべてPNGとPDFで出力する。
保存条件IDとfamily IDの対応は `conditions.json` を参照する。

## 複数のW枚数の平均応答を重ねる

保存済みの`condition_summary.csv`・`response_fits.csv`・`conditions.json`から、
W総枚数別の平均応答と一次式のフィットを重ねて描ける。
PyROOTが使えるPython環境で実行する。through_eventの再解析は不要。

```bash
python tools/plot_energy_response_w_overlay.py \
    result/energy_response/20261207_central_pm1_allruns \
    result/energy_response/20261207_central_pm1_allruns/response_w_overlay
```

Front・Back・単純和の3パネルに、保存済みの算術平均±SEMと各W枚数の線形フィットQ=aE+bを描く。
色とマーカーはW総枚数。凡例は各DUT手前の枚数（和はFront/Back両方）を示す。フィット係数・重み付け・成立状況は`response_fits.csv`をそのまま引き継ぎ、
各系列の測定エネルギー範囲に線を描く。測定点を結ぶ線は描かない。
保存条件ID・入射位置が違うものは別の図にする。中央領域版・無カット版の両方の集計に使用可能。
W枚数を絞る場合は`--nw 2 4 6`などを追加する。省略時は存在する全枚数を使用する。
出力先は新規または空のディレクトリを指定する。
PNG・PDF・ROOT canvasと、描画に使った集計行`plotted_points.csv`・フィット行`plotted_fits.csv`、
条件付きの説明を保存する。
入力の集計値とイベント選別は変更しない。

## 数値定義

- `stddev_population` = sqrt(sum((Q−mean)²)/N)。分布の幅。
- `sample_stddev` = sqrt(sum((Q−mean)²)/(N−1))、`mean_stderr` = sample_stddev/√N。
  N=1では両者をnanとし、平均だけ描く。件数カットはしない。
- `rms_about_zero` = sqrt(mean(Q²))。平均の周りの幅とは区別する。
- q16/median/q84は生データをソートし、(N−1)p番目を線形補間する。
  `half_width_68` = (q84−q16)/2。Gaussianフィットは行わない。
- chargeの相対幅はstddev_population/|mean|とhalf_width_68/|median|。
- 応答の直線フィットはエネルギーが2点以上のとき実行する。
  全点でSEM>0なら1/SEM²重み。SEMが未定義または0の点があれば、点を除外せず全点を等重みにする。
  重み付きの共分散は既知SEMを使う逆正規行列。等重みでは残差分散SSE/(点数−2)で尺度を決める。
  等重みで2点しかない場合、係数は求めるが係数誤差・共分散はnan。
  `objective` は重み付きならχ²、等重みなら残差平方和 [a.u.²]。
- 直線性の残差 = 100×(mean−fit)/fit [%]。
  誤差棒は100×SEM/|fit|のみで、同一データから求めたフィットとの共分散を含まない。
- E_rec=(Q−b)/aを仮定すると相対幅はstddev_population/(|a|E)またはhalf_width_68/(|a|E)。
  同じデータで較正と評価を行う記述的な結果で、独立データによる性能検証ではない。
  幅や較正パラメータの不確かさをこの図の誤差棒には伝播しない。
- 分母0・較正不能などの未定義値はCSVにnanを記録し、該当する点だけ描かない。
  これは保存イベントの品質選別ではない。
- 元の波形が入力にないため、この解析では飽和判定・積分方法・閾値を再評価しない。
  受理率の分母となる選別前イベント数もthrough_eventのみからは算出しない。

## 検証

ROOTをimportできるPython環境で次を実行する。

```bash
python verification/energy_response/check_energy_response.py bin/analysis_energy_resolution
```

一時ROOTを使い、既知の平均・幅・分位点、イベント合算、条件と位置の分離、結合Runの扱い、
0・負のcharge、直線較正、N=1、入力エラー、全図と説明・ROOT canvasの対応を確認する。

## サーバー・2種類の重ね描き

新conditionの全330 RunのROOTはサーバーで作成済み。
JSONのcurl導入、`make energy-response`、ROOT再利用、W別・エネルギー別の
重ね描きの手順は [server_energy_response.md](../../docs/server_energy_response.md) を参照。
新しい入口は `tools/plot_energy_response_overlays.py`（既定で両方）と
he06用 `tools/plot_energy_response_overlays.sh`。
`--statistic median` も選択可能。領域比較は追加しない。
