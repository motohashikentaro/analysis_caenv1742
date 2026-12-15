# GitHub同期でサーバーの位置解析を実行する

コード・手順書・Run表をGitHubで同期し、サーバーにあるデータを既存の作業ディレクトリで解析する。
行うことは、ローカルでcommit/push → サーバーでpull/build → 入力確認 → 少数Run確認 → 全Run解析の順。

## 1. ローカル：今回の変更をcommitしてpushする

今回の位置解析関連だけを指定して登録する。電荷応答など、別の作業中の変更はこの一覧に含めていない。

```bash
cd /home/motohashi/work/analysis_caenv1742
git add Makefile README \
    app/analysis_allrun_extra_data.cpp \
    tools/position_analysis_paths.py tools/run_position_resolution.py \
    docs/position_analysis.md docs/server_position_analysis.md \
    verification/seed3x3/test_server_workflow.py \
    config/run_metadata.csv
git diff --cached --stat
git diff --cached
git commit -m "Support GitHub-synced position analysis on server"
git push origin main
git log -1 --oneline
```

`config/run_metadata.csv`は、従来の`data/run_metadata.csv`を内容を変えずに収録したGit管理用のRun表。
位置解析のPythonとC++はこの表を優先して使用する。`config/`の表がない旧配置では`data/`の表へフォールバックする。
生波形・feature・hit・through-event・解析結果は従来どおりGit管理対象外。
以後Run条件を修正する場合は`config/run_metadata.csv`を編集してcommit/pushする。

## 2. サーバー：既存プロジェクトをpullしてビルドする

普段使用しているROOT環境を有効にして実行する。作業先は実際のサーバー配置へ合わせる。

```bash
cd ~/work/lgad/analysis_caenv1742
git status --short
git pull --ff-only origin main
git log -1 --oneline
command -v root-config
root-config --version
python3 --version
make -j2 position-analysis
```

`git log`がローカルでpushしたcommitと一致することを確認する。
サーバーの未コミット変更や分岐によってpullが停止した場合は、その変更を確認して統合してから続ける。
C++17以降に対応したROOT・コンパイラ、GNU Make、Python 3.8以降を使用する。
コンパイラを明示する必要がある環境では`make -j2 CXX="$(root-config --cxx)" position-analysis`を使う。
実行ファイルはサーバーでビルドする。
`position-analysis`は位置解析に必要なオブジェクトをリンクし、`nlohmann/json.hpp`の追加導入は不要。
`src/correlation_analyzer.cpp`でそのheaderがないというエラーが出た場合は、
修正済みMakefileをcommit/pushし、サーバーで`git pull --ff-only origin main`して同じmakeを再実行する。
途中まで生成されたオブジェクトは再利用できるため、`make clean`は不要。

サーバーの従来Run表に独自の追記がある場合は、初回に以下で比較する。
異なる条件があれば、正しい値を確認してGit管理の`config/run_metadata.csv`へ反映してから解析する。

```bash
if test -f data/run_metadata.csv; then
    diff -u data/run_metadata.csv config/run_metadata.csv
fi
```

## 3. サーバー：不足入力とsingle基準を確認する

生波形が別ディスクにある場合は、`raw_dir`をそのディレクトリへ変更する。
このコマンドはROOTを生成せず、入力ファイルの有無だけを確認する。

```bash
raw_dir="$PWD/data/root"
python3 tools/run_position_resolution.py --dry-run --extract-missing-features \
    --raw-dir "$raw_dir"
```

確認するのは`available`・`missing features`・`Available positions`・`Reference`。
`Reference: 05434-05438 feature_available`または`extract_feature`なら基準入力を用意できている。
`missing_feature`なら、下の「結合single基準がない場合」で補う。
入力一覧を保存したい場合だけ`--inventory-json result/input_inventory.json`を追加する。

一覧は全登録シャワーRunのfeature/raw/hit/through-eventの有無を調べる。
`--extract-missing-features`指定時は、生波形からfeatureを補完できるRunも`available`に含める。
ファイルの内容・conditionは実行時に検証する。

2026-12-14のローカルでは登録シャワー330 Run中18 Runだけにfeatureがあり、312 Runは不足、
解析済みのpositionはすべて−1だった。サーバー上の実在は上記コマンドで確認する。
エネルギー・W依存性はposition=−1、位置依存性は全positionを使用する。

## 4. サーバー：少数Runで新conditionのROOT生成を確認する

```bash
python3 tools/run_position_resolution.py --reuse-existing --roots-only \
    --extract-missing-features --raw-dir "$raw_dir" \
    --runs 05088 05265 --label server_check
```

これはシャワー2 Runとsingle基準Runを処理して、ROOT生成までで止まる。
必要なfeatureだけを抽出し、feature→hit→through-eventの順に進む。
既存featureが使えるRunでは生波形の再抽出を行わない。
`--reuse-existing`は既存hitをfeatureから全行再計算し、through-eventもhitから再構成して照合する。
不一致では停止し、既存ROOTを上書きしない。

| 段階 | 使用するcondition |
|---|---|
| feature | `correct_charge`（baseline基準の電荷） |
| hit | `CorrectThresTracker-CorrectThresDut` |
| Strip | `Jps2026AlignmentStrip` |
| single基準 | `Seed3x3ChargeJps2026Alignment`、Run `05434-05438` |
| シャワー | `Shower2HitJps2026Alignment`（2ヒット以上、全ヒット電荷重心） |

singleはleading pixel中心の3×3領域内の電荷重心を使う。
JPS補正値はStrip(−1.07, −1.92)、DUT Front(−1.69, −2.66)、Back(−1.70, −2.74) mm。
既存定義に従ってローカル座標から引き、StripはBack層だけへ適用する。
新たなゲイン補正やアライメントfitは行わない。

生成先は以下。`--label`はfit・図・ログの出力版にだけ適用し、ROOTのconditionは変えない。

```text
data/through_event/correct_charge/CorrectThresTracker-CorrectThresDut/
  Jps2026AlignmentStrip-Seed3x3ChargeJps2026Alignment/through_event_05434-05438.root
  Jps2026AlignmentStrip-Shower2HitJps2026Alignment/through_event_<Run>.root
```

## 5. サーバー：全RunのROOT生成・fit・プロットを実行する

```bash
python3 tools/run_position_resolution.py --reuse-existing --require-all-runs \
    --extract-missing-features --raw-dir "$raw_dir" --label server_full
```

`--require-all-runs`は、Run表に登録されたシャワーRunや基準入力が不足していれば処理前に停止する。
未取得・欠損Runがあり、利用可能な入力だけで描画する場合は、このオプションを外す。
既に全featureがある場合は`--extract-missing-features`と`--raw-dir`も省略できる。
fit・描画まで少数Runで確認したい場合は、手順4から`--roots-only`だけを外して実行する。

出力は既存プロジェクトのcondition階層へ保存される。

```text
result/all_runs/through_event/correct_charge/CorrectThresTracker-CorrectThresDut/
  Jps2026AlignmentStrip-Shower2HitJps2026Alignment/position_resolution/
    difference/core_h0p5_b120_server_full/
    reference_Seed3x3ChargeJps2026Alignment/core_h0p5_b120_server_full/
      energy/  tungsten/  position/
      per_run_resolution.csv
      grouped_resolution.csv
      analysis.json
      logs/
```

single・シャワーとも全体−3〜3 mm・120 binsのヒストグラムを使い、ピーク±0.5 mmでfitする。
同条件の分散を逆分散重みで平均してからsingle分散を差し引く。
`analysis.json`の`showers`・`positions`で処理対象、`input_inventory`で入力不足、
`invalid_fits`・`fit_at_limit`とCSVで描画されない点やfitの状態を確認する。
使用したRun表のパスとSHA256も`analysis.json`へ保存する。

既存fitの再利用には入力・バイナリ・出力の指紋一致が必要。
Run追加や再ビルドで不一致になった場合は、`--label server_full2`など別名で既存結果を残す。
ローカルへ図を戻す場合は、必要な`result/`内のファイルを従来の方法で取得する。

## 結合single基準がない場合だけ行うこと

`data/feature/correct_charge/feature_05434-05438.root`があれば、この節は不要。
結合生波形が`raw_dir`に既にある場合も、手順4・5の自動feature抽出を使えばよい。
個別の5 Runだけがある場合は、以下で結合生波形を作って基準featureを抽出する。

```bash
mkdir -p data/root
(
  set -e
  if test ! -e data/root/run_05434-05438.root; then
    for run in 05434 05435 05436 05437 05438; do
        test -f "$raw_dir/run_$run.root"
    done
    ./bin/rootfile_merger data/root/run_05434-05438.root \
        "$raw_dir/run_05434.root" "$raw_dir/run_05435.root" \
        "$raw_dir/run_05436.root" "$raw_dir/run_05437.root" \
        "$raw_dir/run_05438.root"
  fi
  if test ! -e data/feature/correct_charge/feature_05434-05438.root; then
    (cd bin && ./feature_extractor ../data/root/run_05434-05438.root)
  fi
)
```

mergerはイベントIDを連番に付け直し、入力の5 Runは保持する。
単純な`hadd`によるfeature/hit結合では代用しない。
5 Runのenergy・W・positionが一致しない場合はfitを停止する。

## 検証

```bash
make test-seed3x3
python3 verification/seed3x3/test_pipeline_cache.py
python3 verification/seed3x3/test_server_workflow.py
python3 verification/seed3x3/test_resolution_reference.py
```

通常のパイプラインと上記検証はROOT C++環境とPython標準ライブラリで実行可能。
独立再fitの検証コードだけはPyROOT・NumPyを使用する。

2026-12-14、ROOT 6.40.00で対象11 appを別ディレクトリに新規ビルドした。
既存featureを入力に、基準Run `05434-05438`（422イベント）、Run `05088`（817イベント）、
`05265`（1851イベント）の新condition ROOTを生成し、全行再利用照合・12 fit・3依存性描画を確認した。
12 fitは独立再計算と一致した。外部raw入力は1イベント×64波形の模擬入力で確認した。
Git管理用Run表への切替後も、Python/C++の`config/`優先、C++の`config/`単独配置と旧`data/`配置への互換性を確認した。
実データ2 Runと基準Runで再利用照合・12 fit・3依存性描画まで再実行して成功した。
he06でのJSON header不足への修正後は、そのheaderを読み込むと必ずエラーにする環境で
対象11 appを新規ビルドし、Seed3x3条件・サーバー手順・3依存性の基準値検証を実行して成功した。
サーバー接続・GitHubへのpush・全Runの本番実行は行っていない。

## 2026-12-15 ビン幅の調整

Difference分布の既定を120ビン（0.05 mm）から60ビン（0.10 mm）へ変更。
範囲−3〜3 mm、ピーク±0.5 mmのGaussian fit、選別条件は維持する。
既存結果を残し、単一粒子基準とRun 05265を同じビン幅で再fitする例：

```bash
cd ~/work/lgad/analysis_caenv1742
git pull --ff-only origin main
source ~/bin/setting_shell/root_for_he06.sh
make -j2 position-analysis
python3 tools/run_position_resolution.py --reuse-existing --runs 05265 --bins 60 --label coarse60
```

新しい図の末尾は `difference/core_h0p5_b60_coarse60/difference.png`（単一粒子）と
`position_resolution/difference/core_h0p5_b60_coarse60/runs/run_05265/difference.png`（シャワー）。
元のROOTと120ビンの結果は維持する。比較にはfit_results.txt/csvのsigma、誤差、
fit status、共分散、制約到達も確認し、ビン幅だけで改善と断定しない。

## シャワーのみ全幅1.5 mmへ拡大

`run_position_resolution.py`の既定はシャワー±0.75 mm、single±0.5 mm。
60ビンを維持する。単体C++の共通既定は±0.5 mmのままで、Pythonが各範囲を渡す。
既存ROOTから別labelで再解析する：

```bash
python3 tools/run_position_resolution.py --reuse-existing --runs 05265 --bins 60 --fit-half-width 0.75 --single-fit-half-width 0.5 --label shower15
```

singleの出力キーは`core_h0p5_b60_shower15`、シャワーは`core_h0p75_b60_shower15`。

## 全Runを確定した幅で再fit（2026-12-15）

既定は60 bins（0.10 mm）、シャワー±0.9 mm、single±0.5 mm。
保存済みthrough-event ROOTを使う場合は`--fits-only`で上流配列の再計算照合を省略できる。
各ROOTのRun・condition・alignmentは検査し、fitの入力SHA256を保存する。
feature/hit/through-eventは生成・変更しない。通常モードの完全照合も維持する。

```bash
python3 tools/run_position_resolution.py --fits-only --reuse-existing --require-all-runs \
  --bins 60 --fit-half-width 0.9 --single-fit-half-width 0.5 --label all_shower18_20261215
```

`--runs`を省略すると全330 Runが対象。タングステン・エネルギー依存性はposition=-1、
位置依存性はエネルギー別に集計する。出力キーは`core_h0p9_b60_all_shower18_20261215`。
上流ROOTの生成・完全照合が必要な場合は`--fits-only`を付けずに実行する。
