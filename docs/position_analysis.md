# 位置再構成・シャワー分解能の実行と出力

## サーバーでの実行

GitHubでの同期、新conditionのROOT生成、入力不足確認から全Run描画までの詳細は
[サーバー実行手順](server_position_analysis.md)を参照。
Run表は`config/run_metadata.csv`でGit管理し、位置解析のPython/C++はこの表を優先する。
旧配置への互換性として、`config/`に表がなければ`data/run_metadata.csv`を使う。

ROOTが使える環境を有効にして、サーバー上で以下を実行する。
サーバーへのアクセス・転送・実行はユーザーが行う。

```bash
cd ~/work/lgad/analysis_caenv1742
git pull --ff-only origin main
root-config --version
make -j2 position-analysis

# feature -> hit -> through-event ROOT -> single/shower fit -> 各種依存性
python3 tools/run_position_resolution.py --reuse-existing --label server_full
```

Pythonは標準ライブラリのみを使用し、PyROOT・NumPyは実行の必須条件ではない。
Makefileは`root-config`からコンパイル・リンク設定を取得するため、`crg++`は不要。

入力は`data/feature/correct_charge/feature_*.root`。
`config/run_metadata.csv`に登録され、入力が利用可能なW>0の単独Runを処理する。
エネルギー・W枚数依存性は従来どおりposition=-1、位置依存性は全positionを使用する。
サーバーに他のpositionのfeatureがあれば、自動的に解析へ入る。
結合シャワーRunは単独Runとの重複を避けて除外し、未登録Run・除外理由は`analysis.json`へ記録する。
`--dry-run`で不足Runを含む入力状況を確認できる。
`--inventory-json report.json`で保存し、`--require-all-runs`で不足時に実行を停止できる。
`--roots-only`はhit・through-event生成と検証までで止める。
`--raw-dir /path/to/raw`でサーバーの生波形ディレクトリを指定できる。

single基準の既定入力は`feature_05434-05438.root`。
hit選別は`CorrectThresTracker-CorrectThresDut`、singleは`Seed3x3ChargeJps2026Alignment`、
シャワーは`Shower2HitJps2026Alignment`。両方ともStripは`Jps2026AlignmentStrip`。
シャワーの全ヒット重心・20 ADCのDUT選別・ゲイン補正なしの方針は維持する。

### featureがまだない場合

生波形ROOTが`data/root/run_*.root`にある場合は、次のオプションで不足分だけ抽出する。
既存のfeature・hit・through-event ROOTは上書きしない。

```bash
python3 tools/run_position_resolution.py --reuse-existing --extract-missing-features
```

結合基準のfeatureがない場合は、対応する`data/root/run_05434-05438.root`が必要。
個別の生ROOTのみ存在する場合は、既存の結合処理を明示的に実行してから抽出する。
以下の出力が既にあれば、結合は実行しない。

```bash
make bin/rootfile_merger
if test ! -e data/root/run_05434-05438.root; then
    ./bin/rootfile_merger data/root/run_05434-05438.root \
        data/root/run_05434.root data/root/run_05435.root data/root/run_05436.root \
        data/root/run_05437.root data/root/run_05438.root
fi
python3 tools/run_position_resolution.py --reuse-existing --extract-missing-features
```

結合では既存コードの規則でイベントIDを連番に付け直す。個々の入力ROOTは保持する。
参照測定のエネルギー・W・positionが5 Runで一致しない場合はfitを停止する。

## 共通ディレクトリ構造

Run別の既存階層は維持し、同じdifference解析は同じ配置・ファイル名で保存する。

```text
result/run_<Run>/through_event/<feature>/<hit>/<strip>-<pixel>/
  difference/
    core_h0p5_b120/
      difference.png
      fit_results.txt
      fit_results.csv
      fit_settings.txt
      complete.json
    legacy_jps/                  # 旧JPS手順で既に作成した結果
      difference.png
      fit_results.txt

result/all_runs/through_event/<feature>/<hit>/<strip>-<shower>/position_resolution/
  difference/
    core_h0p5_b120/
      fit_results.csv
      runs/run_<Run>/difference.png
      runs/run_<Run>/fit_results.txt
      fit_settings.txt
      complete.json
    legacy_allrun/               # 旧±1.5 mmの結果
  reference_<single-condition>/
    core_h0p5_b120/
      energy/                   # PNG/PDF・実効基準値・完了記録
      tungsten/
      position/                 # エネルギーごと
      per_run_resolution.csv
      grouped_resolution.csv
      analysis.json
      logs/
    legacy_allrun/
```

既定のsingle-conditionは`Seed3x3ChargeJps2026Alignment`。
旧コードに埋め込まれていた基準による結果は`reference_legacy_jps2026/`へ置く。
同じ解析を日付名の別トップディレクトリへ分けない。
フィット範囲・ビン数を変更した結果は`core_h<半幅>_b<ビン数>`で区別する。

`organize_position_results.py`は、旧`result/etc`の位置解析、
`result/shower_resolution/seed3x3_reference_20261214`、
`result/reconstruction/seed3x3_20261214_run05434-05438`とRun別の旧single Gaussian図を移動する。
相関図・波形・電荷応答など別の解析は移動しない。元と移動先のSHA256を照合し、
`result/position_result_migrations.json`に対応を記録する。判別できない旧結果は`unrecorded`条件で保持する。
旧検証記録内の当時のパスは書き換えず、移動記録で対応を追えるようにする。

## ピークに限定するfit

`analysis_for_meeting_dif`と`analysis_allrun_extra_data`は共通のfit実装を使用する。
既定は以下。

- 全ヒストグラムは−3〜3 mm・120 bins（1 bin=0.05 mm）。裾も図には残す。
- 隣接3ビンの合計が最大になる中央ビンをピーク中心とする。
- ピーク中心±0.5 mmのみをsingle Gaussianでfitする。singleとシャワーに同じ規則を使う。
- σの制約は従来と同じ0.01〜1 mm、Run 05265 Back Xだけ上限2 mm。
- 実際のfit範囲、ビン数、fit状態、誤差、σの制約到達をCSV・テキストに記録する。

裾をfitから外すための操作であり、裾の原因を多重散乱と確定するものではない。
窓を狭くすると幅の不確かさが大きくなる場合がある。
`analysis.json`の`invalid_fits`・`fit_at_limit`と図を確認して解釈する。

幅を変えた比較も既存結果を残して実行できる。

```bash
python3 tools/run_position_resolution.py --reuse-existing --fit-half-width 0.4 --bins 120
```

同じ設定でもコード・入力が変わった場合、未確認の既存fitは再利用せず停止する。
新しい出力版を作る場合は`--label review2`を指定する。
`--runs 05088 05265`でシャワーRunを限定する場合も、既存の全Run解析と混ざらない新しいlabelを使う。

## 再利用と検証

`--reuse-existing`では、既存hitの全行をfeature・選別から再計算して照合し、
既存through-eventもhitから再構成してイベントID・全位置・傾き・電荷・件数を照合する。
ROOTの条件名・JPS補正値も確認する。ROOTを上書きして合わせることはしない。
fit・依存性の再利用には入力・実行ファイルなどの指紋が一致する完了記録を要求する。

同条件Runの分散を逆分散重みで平均した後、single分散を差し引き、基準誤差を一度だけ加える。
D<=0は欠測として残す。描画値・誤差を別計算と照合してCSVへ保存する。
これは指定した方法・選別・fitによる残差幅の差し引き評価で、DUT固有の位置分解能とは区別する。

```bash
make test-seed3x3
python3 verification/seed3x3/test_resolution_reference.py
python3 verification/seed3x3/test_pipeline_cache.py
# 以下の詳細独立検証だけはNumPy・PyROOTが必要
python3 verification/seed3x3/test_core_pipeline.py
```

手元の18 Runで通し実行し、single 4 fitとシャワー72 fitの独立再計算、分散差・誤差・移動ファイルのSHA256照合を実施した。
サーバー側の全positionデータでの実行はユーザーが行う。
