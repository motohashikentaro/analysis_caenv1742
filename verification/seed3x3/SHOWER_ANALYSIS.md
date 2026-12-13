# 旧±1.5 mm評価の記録

現行の実行・出力構造・fit設定は[位置解析の手順](../../docs/position_analysis.md)を参照。
本書はピーク限定fitに変更する前の記録。結果は共通階層の`legacy_allrun`へ移動した。

# 新single基準を使うシャワー位置分解能・依存性

2026-12-14に、既存の分散差による評価を新single基準で実行した。
結果は共通階層`reference_Seed3x3ChargeJps2026Alignment/legacy_allrun/`に保存し、旧結果は保持する。

## 入力と母集団

- feature：`correct_charge`。既存featureからhitを生成し、生波形・featureは再生成しない。
- 選別：既存`CorrectThresTracker` / `CorrectThresDut`。
- シャワー：`Jps2026AlignmentStrip-Shower2HitJps2026Alignment`。
  DUT層の選別済み全ヒットの電荷重心（2ヒット以上）。近傍法には変更しない。
- single基準：結合Run `05434-05438`の`Seed3x3ChargeJps2026Alignment`、422イベントから得た
  `slide_fit_results_single_gaussian.txt`を使用。比較用全ヒット重心の基準値は使用しない。
- 両者ともJPS補正値を使用。ゲイン補正・新しいアライメント・追加位置カット・bias補正は行わない。
- Through-eventは従来の6層再構成成功イベント。

対象は、ローカルにfeatureがあり、`data/run_metadata.csv`でW>0と登録された18単独Run：
`05088, 05115, 05141, 05158, 05174, 05184, 05185, 05186, 05187, 05193, 05218, 05254, 05265, 05298, 05335, 05372, 05394, 05428`。
結合Run `05174-05187`は単独Runとの重複を避けて除外する。
W=0の単独Run `05434`〜`05438`はシャワーへ混ぜない。
測定情報のない`05081`と`55555`も除外。入力一覧と除外理由を`inputs.json`に記録する。

エネルギーは1, 2, 2.5, 3, 4, 5 GeV、W総枚数は2〜6枚。
W=2・5 GeVでは5個の単独Runの分散を平均する。
対象Runのpositionはすべて−1。位置別の図は作成するが、位置依存性の傾きや形状は評価できない。

## 評価方法

既存の`analysis_allrun_extra_data`で、各Run・Front/Back・X/Yの残差をfitする。
ヒストグラムは32 bins・−3〜3 mm、fit窓は最大ビン中心±1.5 mm。
σの制約は0.01〜1 mm、Run 05265 Back Xのみ上限2 mmを維持する。

同条件のRunについて、`v_j=σ_j²`、`δv_j=2σ_jδσ_j`を使い、
重み`1/(δv_j)²`で分散を平均する。その後、

```text
D = <σ_shower²> − σ_single²
R = sqrt(D)
δR = hypot(δ<σ_shower²>, 2 σ_single δσ_single) / (2 R)
```

を計算する。基準の誤差はRun平均後に一度だけ加える。
D<=0は欠測とし、0へ置き換えない。基準を共有する点同士には共通の不確かさがある。
fit status=0・fit valid=trueなどの既存採用規則を維持する。

Run 05265では、別途JPS用の`analysis_for_meeting_dif`と`analysis_for_meeting_sigma`も実行した。
こちらのfit窓はJPS手順の±1 mm（Back Xのみ±2 mm）であり、
依存性解析の±1.5 mmと区別する。基準側は従来どおり±0.7 mm。

## 実装と実行

依存性appは`--reference-fit`で基準を指定する。指定しない場合は旧固定値を維持する。
再実行は現行手順に従い、旧結果は再fitせず`legacy_allrun`で保持する。

## 出力と検証

| 出力 | 内容 |
|---|---|
| `generation.json` | feature・hit・through-eventの対応、生成件数 |
| 共通階層`difference/legacy_allrun/fit_results.csv` | 18 Run×4方向のfit値・誤差・制約・fit状態・入力 |
| 共通階層`difference/legacy_allrun/runs/*/difference.png` | 各Runの残差fit図 |
| `per_run_resolution.csv` | Run別の分散差、誤差、基準値、fit制約到達フラグ |
| `grouped_resolution.csv` | 同条件Runの平均分散から求めた図の値・誤差・使用Run数 |
| `energy/`, `tungsten/` | 既存形式の依存性図（PNG/PDF）と実効基準値 |
| `position/` | エネルギーごとの位置別図（今回はposition −1のみ） |
| `jps_05265_resolution.txt` | Run 05265のJPS手順による分散差評価 |
| `validation.json`, `logs/` | 独立照合、制約に達したfit一覧、実行ログ |
| `preserved_sha256.json` | 入力・旧データ・旧結果の保全確認 |

`test_resolution_reference.py`は3つの実appで外部基準、旧固定値、分散平均、誤差伝播、
負の分散差の欠測、不正な基準の拒否を検証する。
`validate_shower.py`は全18 Runのhit選別と全ヒット再構成をNumPyで独立計算して全枝を比較し、
72個のfitも再計算する。集約・誤差を独立に計算して各依存性appの全描画値と照合する。

```bash
python verification/seed3x3/test_resolution_reference.py
python verification/seed3x3/validate_shower.py  # NumPy・PyROOTが必要
```

72 fitはいずれもstatus=0・valid=true・covariance status=3だが、6 fitはσ上限に達している。
既存手順との対応を保つため制約を変更せず結果に含め、該当点をvalidation・CSVに明記する。
この点の幅・依存性の解釈にはfit範囲・モデル・上限制約の再検討が必要。
得られるRは指定した再構成・fit・基準に対する残差幅の差し引き値で、
方法の異なるsingle/シャワーの共通誤差が完全に相殺することやDUT固有分解能を保証するものではない。

実行結果は18 Run・22670 through-event、72 fit。
全hit行・再構成枝・fitの独立照合、および各依存性appの56点の数値・誤差の照合が成功した。
旧入力・データ・結果317ファイルのSHA256不変を確認した。
Run 05265のJPS手順によるR [mm]はFront X=0.649823±0.051361、Front Y=0.621990±0.038231、
Back X=1.088573±0.042883、Back Y=0.743750±0.047097。
これは依存性図の統一fit窓による値とは別に保存した評価である。
