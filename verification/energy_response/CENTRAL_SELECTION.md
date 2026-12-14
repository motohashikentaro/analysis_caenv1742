# 外挿位置による中央領域のエネルギー応答

新しい入口は `app/analysis_energy_response_central.cpp`。
既存の無カット版 `analysis_energy_resolution.cpp` を基に、入力時の位置選別と選別記録を追加した独立プログラム。
無カット版や既存Readerは変更しない。

## 条件

JPS2026のthrough_eventに保存されたアライメントJSONを読み、各外挿位置をDUT中心基準へ変換する。

```text
centered_position = stored_extrapolated_position + saved_DUT_alignment_offset
-1.0 <= centered_position <= +1.0 mm
```

front X、front Y、back X、back Yの4座標すべてに要求する。±1 mmの境界を含む。
これは半径1 mmの円ではなく、各DUT面の2×2 mm²の正方形領域。
front/back/sumを同じ採用イベントで比較する。再構成位置には追加カットをしない。
保存済み入力は6層貫通と位置再構成の条件を通過済みで、その母集団に位置条件を追加する。
波高・S/N・charge・ヒット数などには新たな条件を追加しない。

保存座標をそのまま−1〜1 mmで切る処理ではない。
JPS2026条件以外、補正JSON欠損、外挿ブランチ欠損・型不整合、非有限値は入力エラー。
別の補正値を推測したり、不正値を0で補完したりしない。

## ビルドと実行

ROOTを使える環境でプロジェクト直下から実行する。

```bash
crg++ -O2 -Wall -Wextra app/analysis_energy_response_central.cpp -o bin/analysis_energy_response_central

./bin/analysis_energy_response_central \
    data/through_event/correct_threshold/CorrectThresTracker-CorrectThresDut/Jps2026AlignmentStrip-Shower2HitJps2026Alignment \
    result/energy_response/central_extrapolated_pm1
```

引数は `input.root_or_directory output_directory [run_metadata.csv]`。
単一ROOTファイルでも実行できる。ディレクトリの場合は直下のROOTを読む。
出力先は新規または空のディレクトリ。既存結果は上書きしない。
`crg++` がなければ `c++ ... $(root-config --cflags --libs)` でビルドする。

電荷応答を無カット版と同じ縦軸にする場合は、両方に
`--response-y-max FRONT BACK SUM` を指定する。
範囲指定・出力への記録・検証は[無カット版の説明](README.md#電荷応答の縦軸を指定する)を参照。

## 出力

図・統計量・フィットの定義は[無カット版](README.md)と同じで、採用イベントだけで再計算する。
エネルギー応答は生のchargeの算術平均・中央値であり、ピークのGaussianフィット値ではない。
`selection_summary.csv` にRun別の入力件数・採用件数・位置条件で除外した件数・採用割合を追加出力する。
割合の分母はthrough_eventの入力件数で、ビーム全イベントに対する効率ではない。
`conditions.json` と全図の説明にも、座標変換、4座標のAND条件、境界の扱い、保存補正値を記録する。
`PLOTS.md`、`plot_descriptions.json`、ROOT、各CSVも同時出力する。
結合Runは選別後の分布と統計量のみとし、エネルギー応答曲線には重複計上しない。

W枚数をまたいで平均だけを重ねる場合は、保存済み集計に
[`tools/plot_energy_response_w_overlay.py`](README.md#複数のw枚数の平均応答を重ねる)を使用できる。
中央領域の再選別・全Runの再解析は不要。

## 数値検証

```bash
python verification/energy_response/check_central_selection.py bin/analysis_energy_response_central
```

既知の位置とchargeを持つ一時ROOTを作り、±1 mmを含むこと、4座標のどれが範囲外でも落ちること、
保存座標と中心基準座標を混同しないこと、件数・平均・応答フィット・説明ファイルを確認する。
