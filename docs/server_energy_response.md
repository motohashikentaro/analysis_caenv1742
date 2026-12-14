# サーバーでの電荷応答・重ね描き

2026-12-14のユーザー提供ログでは `server_full` が完了し、330 Runの
`correct_charge/CorrectThresTracker-CorrectThresDut/Jps2026AlignmentStrip-Shower2HitJps2026Alignment`
ROOT生成と位置解析（1320 fits）まで成功している。ここではそのROOTを再利用する。
raw・feature・hit・through-eventの再生成は不要。

## 更新・依存ヘッダー・ビルド

```bash
cd ~/work/lgad/analysis_caenv1742
git pull --ff-only origin main
source ~/bin/setting_shell/root_for_he06.sh
mkdir -p external/nlohmann
curl -fL --retry 3 \
  https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp \
  -o external/nlohmann/json.hpp
make -j2 energy-response
```

JSONは[公式v3.12.0](https://github.com/nlohmann/json/releases/tag/v3.12.0)の単一ヘッダー。
システムへのインストール・sudoは不要。Makefileが `-Iexternal` を渡す。
ROOT・C++17以降が必要。`external/` はGit管理対象外。

## 新conditionのROOTを解析する

出力名は未使用のものを指定する。同名結果は上書きしない。
以下はthrough-eventの全保存イベントを使う版と、外挿位置をDUT中心基準へ戻して
Front/BackのX/Yすべてに±1 mmを要求する版。
「全保存イベント」は6層貫通・再構成条件を通った母集団を意味する。

```bash
response_input=data/through_event/correct_charge/CorrectThresTracker-CorrectThresDut/Jps2026AlignmentStrip-Shower2HitJps2026Alignment
response_output=result/energy_response/server_full_20261214

./bin/analysis_energy_resolution "$response_input" "$response_output/inclusive" config/run_metadata.csv
./bin/analysis_energy_response_central "$response_input" "$response_output/central" config/run_metadata.csv
```

全positionを読んでも、保存condition・position・Wを分離して集計・fitする。
結合Run・Run表未登録Runは応答曲線に使わない。Front/Backの単純和を使い、ゲイン補正は追加しない。
母集団・入力一覧・Run条件は各出力の `conditions.json` で確認できる。

## W別・エネルギー別の重ね描き

```bash
bash tools/plot_energy_response_overlays.sh "$response_output/inclusive" "$response_output/inclusive/overlays"
bash tools/plot_energy_response_overlays.sh "$response_output/central" "$response_output/central/overlays"
```

he06のROOT設定を読み `/usr/bin/python3` を使用する。別環境では
`CAEN_ROOT_SETUP` / `CAEN_ROOT_PYTHON` を指定できる。
既に適切なPyROOTが有効なら `python3 tools/plot_energy_response_overlays.py INPUT OUTPUT` でもよい。

- `by_w/<condition>_position_<position>/response_mean.png`：横軸エネルギー、W別。
- `by_energy/<condition>_position_<position>/response_mean.png`：横軸W総枚数、エネルギー別。
- いずれもFront・Back・和の3パネル。PDF、ROOT canvas、描画点CSVと説明書も保存する。
- 平均±保存SEMが既定。N=1は誤差棒なし。`--statistic median` で中央値（誤差棒なし）。
- W別凡例は各DUT手前の枚数。W=0では両面0、W>=2ではFront=W−1、Back=W。和は両方を表示する。
- 折れ線は描かない。平均の横軸エネルギー図だけ、保存済みの成立した直線fitを測定範囲内に描く。
- `--mode w` / `--mode energy` で片方だけ、`--nw 2 4 6` でWを指定できる。
- 旧 `plot_energy_response_w_overlay.py INPUT OUTPUT` は従来の保存先を維持し、既定はW別のみ。

集計CSVを再利用し、選別・再集計・fitのやり直しはしない。
入力値は `plotted_points.csv` / `plotted_fits.csv`、各図の軸・系列・点・誤差は
`plot_descriptions.json`、図一覧は `PLOTS.md`、完了印は `COMPLETE`。
中央カット版と無追加カット版、異なる保存condition・positionは別図にする。
シミュレーションのEdepと実験chargeは単位と母集団が異なる。

## 検証

```bash
python3 verification/energy_response/check_energy_response.py bin/analysis_energy_resolution
python3 verification/energy_response/check_central_selection.py bin/analysis_energy_response_central
python3 verification/energy_response/check_response_overlays.py result/energy_response/20261207_central_pm1_allruns
```

最後の検証には保存済み応答集計とPyROOTが必要。入力は変更せず、一時ディレクトリに図を生成する。

2026-12-14のローカル検証：ROOT 6.40.00で `make -j2 energy-response` による
2本のビルド、応答解析・中央選別の既存数値検証、新しい2モード×平均/中央値の
ROOT点・SEM・fit係数と範囲・図出力・入力保持の検証が成功した。
保存済み実データ集計で描画を確認した。サーバーでの新しい応答解析は未実行。
