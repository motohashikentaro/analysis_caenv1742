# 残差分布をスライド用に作図する

対象は単一粒子 Run 05434–05438（2 GeV、W=0）とシャワー Run 05265
（5 GeV、W=6）。既存through-event ROOTだけを読み、ヒストグラム作成とGaussian
フィットを実行する。raw / feature / hit / 位置再構成の再実行は不要。

## GitHubからサーバーへ反映

サーバーのリポジトリでGitHubのmainを取得する。

```bash
cd ~/work/lgad/analysis_caenv1742
git status --short
git pull --ff-only origin main
```

サーバーに未コミットの変更があってpullできない場合は、その差分を保存・確認してから
取り込む。更新対象のコードは以下。

- `app/analysis_allrun_extra_data.cpp`：`--slide-style` を追加した作図本体。
- `tools/plot_residual_slides.py`：2入力を実行し、スライド用の数値一覧を出力。
- `tools/plot_residual_slides.sh`：既存のROOT環境を読み込む入口。
- `docs/server_residual_slides.md`：この手順書。

図から外す既存の数値の一覧は `docs/residual_slide_values_previous.md`。
サーバー上でのpull・ビルド・作図はユーザーが行う。

## サーバーでビルド・実行

```bash
cd ~/work/lgad/analysis_caenv1742
source ~/bin/setting_shell/root_for_he06.sh
make -j2 bin/analysis_allrun_extra_data
bash tools/plot_residual_slides.sh result/slide_residuals_20261216
```

ROOT設定の場所が違う場合は、使用中の設定をsourceした上で実行する。
シェル入口の設定は `CAEN_ROOT_SETUP`、Pythonは `CAEN_ROOT_PYTHON` でも指定できる。
Pythonは標準ライブラリのみを使う。MatplotlibとPyROOTは不要。

入力の既定値は以下。プロジェクトの配置はスクリプトから判定する。

```text
data/through_event/correct_charge/CorrectThresTracker-CorrectThresDut/
  Jps2026AlignmentStrip-Seed3x3ChargeJps2026Alignment/through_event_05434-05438.root
  Jps2026AlignmentStrip-Shower2HitJps2026Alignment/through_event_05265.root
```

出力先は新規ディレクトリを指定する。既存ディレクトリには書き込まない。
途中で失敗した場合も、原因を解決して別の新規出力先を指定する。
入力が別の場所にある場合：

```bash
bash tools/plot_residual_slides.sh result/slide_residuals_custom \
  --single-input /absolute/path/to/through_event_05434-05438.root \
  --shower-input /absolute/path/to/through_event_05265.root
```

## 表示と解析条件

- 2×2配置は上段Front X / Back X、下段Front Y / Back Y。
- 横軸は `Front X residual [mm]` 等。残差の定義は再構成位置−外挿位置。
- 軸タイトルと目盛りを拡大。右列の `Entries` タイトルを省略。
- 右列の左余白を縮め、左右の図間を詰める。
- 注記は `Work in Progress`、`Run`、`Energy`、`W plate` の4行を拡大して表示。
- Position、μ、σ、誤差、フィット状態は図に表示せず、別の一覧に残す。
- Gaussian曲線は元と同じフィット範囲内に描く。統計ボックスは表示しない。
- 縦軸の表示範囲と目盛り分割は通常の図と同じ設定を使う。
- 注記はグラフ枠内に置く。ヒストグラムとの重なりを許容し、注記用に縦軸の上限を広げない。

既定はスライドと同じ60ビン（−3～3 mm、ビン幅0.1 mm）。フィット半幅は単一粒子0.5 mm、
シャワー0.9 mm。既存のピーク探索、χ²フィット、σの制約を引き継ぐ。
**同じ入力・実行環境では表示オプションの有無でフィット数値は変わらない。**
今回はフィットも実行するため、過去の実行環境やコードの差により過去の値と
異なる場合は、今回のCSVをスライドの数値の根拠にする。

条件を変更する場合：

```bash
bash tools/plot_residual_slides.sh result/slide_residuals_b120 \
  --bins 120 --single-fit-half-width 0.5 --shower-fit-half-width 0.9
```

## 出力とスライドへの反映

```text
result/slide_residuals_20261216/
  single/
    difference.png           # 単一粒子分布
    difference.pdf           # ベクトル形式
    difference.root          # canvas・ヒストグラム・フィット関数
    histogram_bins.csv       # 各ビンの境界・件数・誤差（範囲外も含む）
    fit_results.csv          # 全精度のフィット係数・誤差・品質・条件
    fit_results.txt
    fit_settings.txt
  shower/                    # 同じ構成
  slide_numbers.md           # 図から外した値・条件の一覧
  slide_numbers.csv          # 2条件のフィット結果をまとめたCSV
  commands.json              # 実行コマンド
```

スライドに記載するμ・σ・誤差・フィット範囲・位置・χ²/ndfなどは
`slide_numbers.md` で確認する。fit_status / fit_valid / covariance とσ境界到達も
併記される。成功した最小化だけでフィットの妥当性を判断せず、分布も確認する。

PNGを取得し、スライド側の以下のファイルに置き換えればTeXの変更は不要。

| サーバーの出力 | スライドのファイル |
|---|---|
| `single/difference.png` | `pic/run_05434-05438_difference_b60_h0p5.png` |
| `shower/difference.png` | `pic/run_05265_difference_b60_h0p9.png` |

今後の表示変更には `difference.root` のcanvas・ヒストグラム・関数が使える。
CSVにもビンの件数とGaussianの振幅・平均・σ・範囲が揃うので、再フィットをせずに
別の作図環境で再描画できる。ビン数を変える場合は元のthrough-event ROOTを使う。
