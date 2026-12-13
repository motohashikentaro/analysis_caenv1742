# 学会2026アライメントの保存

学会のシングルGaussian difference評価と一致した補正を、専用conditionとして固定した。
既存の `NewAlignmentStrip` / `Shower2HitNewAlignment` と既存ROOT・図は変更しない。

新しいconditionは `Jps2026AlignmentStrip-Shower2HitJps2026Alignment`。
選別、重心の重み、チャンネルmapping、外挿計算は従来と同じ。
Stripはcharge上位2本の隣接ヒット、DUTは2ヒット以上の全ヒットcharge重心を使う。

| 補正値 [mm] | X | Y |
|---|---:|---:|
| Back Strip | -1.07 | -1.92 |
| DUT Front | -1.69 | -2.66 |
| DUT Back | -1.70 | -2.74 |

各値をローカル座標から引く。Front Stripには平行移動を加えない。
専用の `Jps2026Alignment*Data` を参照し、将来legacyの値を変えても影響しない。
この版の定数・再構成処理を変更する場合は、別のversion/conditionを作る。

Single粒子用の新しい3×3重心は、同じJPS補正値を参照する別condition
[`Seed3x3ChargeJps2026Alignment`](../seed3x3/README.md)として追加した。
下記の引数省略時の再構成方法は従来どおり全ヒット重心。

ROOTにはcondition名のほか `alignment_version`、`alignment_constants_mm`（JSON）、
`source_hit_file` を保存する。JSONには定数の符号・単位・適用方法と外挿に使ったZ座標を含める。

ROOT環境を有効にし、プロジェクト直下から実行する。

```bash
make bin/through_event_extractor_jps2026

# 1 Run
./bin/through_event_extractor_jps2026 \
    data/hit/correct_threshold/CorrectThresTracker-CorrectThresDut/hit_05265.root

# 指定条件の全Run。上の1 Runがすでに出力済みの場合は重複で停止する。
bash script/throuevt_extra_jps2026.sh \
    data/hit/correct_threshold/CorrectThresTracker-CorrectThresDut
```

出力は `data/through_event/<feature>/<tracker>-<dut>/Jps2026AlignmentStrip-Shower2HitJps2026Alignment/`。
入力hitの再生成は不要。既存の出力があれば上書きせずエラーで停止する。
上記は保存済みJPS版の再現手順であり、旧`correct_threshold`入力を明示している。
今後の解析ではbaseline基準の電荷を持つ`correct_charge`を使用するため、
一括スクリプトの引数省略時の入力は`data/hit/correct_charge/CorrectThresTracker-CorrectThresDut`とする。
そのhitは`correct_charge` featureから別途生成する。今回の入力先修正ではROOTを生成していない。
旧ディレクトリにある12月4日のROOTも新補正が適用されているため、新版はそれと数値一致する。
9月8日の旧図を生成した旧補正ROOTを復元する処理ではない。
元の図はそのまま残し、新旧condition名の履歴をこの文書で区別する。

## 中心基準の相関図

```bash
make bin/correlation_summary
cd bin
./correlation_summary \
    ../data/through_event/correct_threshold/CorrectThresTracker-CorrectThresDut/Jps2026AlignmentStrip-Shower2HitJps2026Alignment/through_event_05265.root \
    --dut-correlation-only
```

外挿・再構成の両座標から同じ補正後DUT中心を引く。
中心はFront (1.69, 2.66)、Back (1.70, 2.74) mm。分布平均を0にする操作ではない。
保存されたROOT座標、difference、イベント選別は変更しない。
各Runで4pad共通の原点対称範囲を使用し、全イベントが収まるよう拡張する。
ビン幅は従来と同じ0.125 mm。破線はy=x。

出力先は `result/run_<Run>/through_event/<feature>/<hit>/Jps2026AlignmentStrip-Shower2HitJps2026Alignment/`。
`dut_extrapolated_track_correlation.png`、PDF、ROOT、`conditions.json`、`PLOTS.md`、
`plot_descriptions.json` を保存し、既存出力があれば停止する。
この専用オプションでは他のsummary図や固定範囲のdifferenceフィットを実行しない。
JPS2026以外の入力は、専用オプションではエラーにし、従来の通常実行では旧座標のまま扱う。

位置解析の現行入口・出力構造・ピーク限定fitは[位置解析の手順](../../docs/position_analysis.md)を参照。
