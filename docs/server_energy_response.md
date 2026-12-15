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
- いずれもFront・Backの2パネル（W=0とsumは非表示）。PDF、ROOT canvas、描画点CSVと説明書も保存する。
- 平均±保存SEMが既定。N=1は誤差棒なし。`--statistic median` で中央値（誤差棒なし）。
- W別凡例は両面とも系全体のW総枚数。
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

## 描画時の物理単位換算

`tools/plot_energy_response_overlays.py`（旧W重ね描き入口を含む）は、保存済みの
集計CSVを読み、描画時だけchargeをCに換算する。解析ROOT、集計CSV、選別、
積分区間は変更しない。C++解析の分布・相関・応答図も描画時にCへ換算する。
数値CSVは従来のADC×sample単位を保持する。

根拠は `external/DS3159_742_Digitizer_Family_r2_w.pdf` のp.1,3：
12 bit、標準FSR 1 Vpp、入力50 Ω。既存featureのchargeは負極性パルスを
正にしたADC×sampleの台形積分（閾値交差間、baseline基準）である。
5 GS/s（名目0.2 ns/sample）では以下となる。

- 電圧差：`ADC × 1000 / 4096 = ADC × 0.244140625 mV`
- 電荷：`charge × (1 / 4096) × (0.2e-9 / 50) C`
  = `charge × 9.765625e-16 C`

この電荷はディジタイザ入力の積分電荷である。増幅器ゲイン、センサー増倍率、
閾値外の面積の補正は含まない。平均・中央値・SEM・fitの傾きと切片を同じ係数で
換算し、再fitはしない。電圧はbaselineからの差の換算であり、DC offsetを復元しない。
DRS4のセル別時間校正は追加せず、既存のサンプル積分に名目時間間隔を掛ける。

実機が特注2 Vppの場合は `--full-scale-v 2` を指定する。
`--sampling-rate-gsps`（既定5）、`--impedance-ohm`（既定50）も指定可能。
実機の取得設定に合わせること。例：

```bash
bash tools/plot_energy_response_overlays.sh "$response_output/central" "$response_output/central/overlays_coulomb"
```

新しい出力先を使う。`plot_descriptions.json` に取得設定・換算係数・Cでの描画点を記録し、
ROOT canvasとPNG/PDFもCとなる。`plotted_points.csv` / `plotted_fits.csv` は
入力照合用に換算前の値を保持する。後で他のPython描画へ追加するときは
`tools/digitizer_units.py` の `adc_to_mv` / `charge_to_coulomb` を再利用できる。

## 2026-12-15 図の更新

通常解析（inclusive / central）と重ね描きの両方で、W=0とsumを図から除外する。
図はFront / Backの2パネル。W凡例は系全体の総枚数。
応答・保存直線fitの図は両軸を0始まりにする。相対残差の図は横軸を0始まりとし、
負の残差は縦軸に残す。fitの範囲は測定範囲のまま（原点通過を強制しない）。
CSVのW=0・sum・元の数値統計・fit係数は維持する。描画ROOTとPNG/PDFのchargeはC。
C++にも `--full-scale-v` / `--sampling-rate-gsps` / `--impedance-ohm` を指定できる。
`--response-y-max FRONT BACK SUM` の上限は今後C単位。互換性のため3値を受けるがsumは描かない。

既存の集計CSVだけから応答の図を更新する場合：

```bash
bash tools/plot_energy_response_overlays.sh "$response_output/central" "$response_output/central/overlays_20261215"
```

分布・相関・残差図も更新する場合は `make -j2 energy-response` の後、
既存のthrough-event ROOTを入力に新規の出力名で再解析する。rawからの再処理は不要。
今回のローカル生成例は `result/energy_response/overlays_20261215/`。
サーバーでの更新・実行は別途行う。
