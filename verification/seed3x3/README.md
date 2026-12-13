# 現行の入口

実行・共通ディレクトリ・ピーク限定fitは[位置解析の手順](../../docs/position_analysis.md)を参照。
以下は3×3再構成を追加した当初の定義・検証記録。旧fit結果は`difference/legacy_jps/`へ移動済み。

# Single粒子用3×3電荷重心

2026-12-14に追加した再構成conditionは`Seed3x3ChargeJps2026Alignment`。
選別・全ヒットのシャワー再構成・既存conditionの定義は変更しない。

## 定義

- 入力は`correct_charge/CorrectThresTracker-CorrectThresDut`のhit ROOT。
- 各DUT層で電荷最大のヒットをleadingにする。同電荷ならdigitizer ch番号が小さい方。
- mapping後の整数ピクセル座標で`abs(dx)<=1 && abs(dy)<=1`を満たす、
  leadingを含む最大9chをすべて使う。斜めchも含め、X/Yを同じch集合の電荷重心で求める。
- 端・欠損・閾値未満chを補完せず、不良chリストによる領域全体の棄却もしない。
  9ヒットの成立は要求せず、領域内2ヒット以上と正の有限な電荷和を要求する。
- 負・非有限の電荷、不正・重複ピクセルを含む入力は不成立にする。波高で順位付けしない。
- ローカル座標は`(index-1.5)*0.5 mm`。`Jps2026AlignmentDutData`を引く。
  Stripは既存`Jps2026AlignmentStrip`のまま。ゲイン補正・新しいアライメントfitは行わない。
- Through-eventは従来どおり6層の再構成成功を要求する。
  `n_hit_ch_front/back`と`total_charge_front/back`は、近傍内ではなく選別済みの全層ヒットに対する量を維持する。
- ROOT schemaは既存と同じ。追加メタデータ`pixel_reconstruction_definition`に計算定義を記録する。

旧`ShowerSeedIncludeDeadch`は旧アライメントを含めそのまま残す。
`Shower2HitJps2026Alignment`の全ヒット重心と、JPS補正定数も変更しない。

## 実行

ROOTと`crg++`が使える環境でプロジェクト直下からビルドする。

```bash
make -j2 bin/hit_extractor bin/through_event_extractor_jps2026 bin/analysis_for_meeting_dif
make test-seed3x3
```

今回の対象は結合Run `05434-05438`（single基準、200000イベント）。
既存featureを使用するため、生波形からの再抽出は不要。
**以下のhit生成は出力が存在しない場合だけ行う。既存hitは上書きしない。**

```bash
if test ! -e data/hit/correct_charge/CorrectThresTracker-CorrectThresDut/hit_05434-05438.root; then
    (cd bin && ./hit_extractor ../data/feature/correct_charge/feature_05434-05438.root)
else
    echo "Existing hit retained; generation skipped."
fi

./bin/through_event_extractor_jps2026 \
    data/hit/correct_charge/CorrectThresTracker-CorrectThresDut/hit_05434-05438.root \
    --pixel-condition Seed3x3ChargeJps2026Alignment
```

このthrough-event入口は既存出力を拒否する。引数を省略した従来の呼び方では
全ヒット重心`Shower2HitJps2026Alignment`を選び、新conditionへ自動変更しない。
同じhitから全ヒット重心も生成し、電荷定義を揃えた比較に使った。

```bash
./bin/through_event_extractor_jps2026 \
    data/hit/correct_charge/CorrectThresTracker-CorrectThresDut/hit_05434-05438.root

cd bin
./analysis_for_meeting_dif \
    ../data/through_event/correct_charge/CorrectThresTracker-CorrectThresDut/Jps2026AlignmentStrip-Seed3x3ChargeJps2026Alignment/through_event_05434-05438.root
cd ..
```

differenceは`DUT再構成位置−外挿位置 [mm]`。
当初の検証は学会用single Gaussian手順（32 bins、−3〜3 mm、最大ビン中心±0.7 mm、σ制約0.01〜1 mm）を使用した。現行の入口はピーク限定fitへ統一した。
追加の位置カットは行わない。出力先は各conditionの`result/run_05434-05438/through_event/.../`。
既存の解析出力がある場合も再実行して上書きしない。

## 検証と出力

- `test_condition.cpp`：9chの寄与、斜め、電荷leading、端・欠損、同電荷、異常入力と旧conditionの補正を検証。
- `validate.py`：全featureから独立にhit選別を再計算し、生成hitの全行・全枝を比較。
  NumPyでmapping・Strip・近傍重心・外挿・全ヒット重心を独立計算し、両ROOTの全枝・全イベントIDを照合する。
  Gaussian fitを再計算してappの保存値と照合し、同一イベントでの比較も保存する。
- 実行ログ、入力と旧結果のSHA256、件数、fit結果と検証結果は
  Run別`difference/legacy_jps/verification/`に保存する。

```bash
python verification/seed3x3/validate.py
```

validationはNumPy・PyROOTが必要。生成物はGit追跡しない。
再構成の母集団が異なる場合、各conditionのfit幅をそのまま改善量と解釈しない。
fitのσは残差コア幅であり、裾・bias・トラッカーの外挿誤差を含む分布全体やDUT固有分解能と区別する。

2026-12-14の実行ではhit 1716152行、新condition 422イベント、全ヒット重心716イベントを生成。
共通422イベントでも比較し、両conditionの全出力枝とイベントIDの独立照合、
4方向の保存fit値の再計算照合が成功した。fit statusはすべて0。
入力・旧結果37ファイルのSHA256不変と、出力上書き・不明condition・旧feature入力の拒否も確認した。
共通イベントのGaussianコア幅の変化はあるが、4方向の全体RMSはいずれも改善していない。
この実行だけで位置分解能の改善を確定したとは扱わない。

新single基準を使うシャワー分散差・各種依存性の解析は[SHOWER_ANALYSIS.md](SHOWER_ANALYSIS.md)を参照。
