#!/usr/bin/env python3
"""Make the two slide residual plots from existing through-event ROOT files."""
import argparse
import csv
import json
from pathlib import Path
import subprocess

PROJECT = Path(__file__).resolve().parent.parent
ROOT_BASE = PROJECT / 'data/through_event/correct_charge/CorrectThresTracker-CorrectThresDut'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, help='New output directory')
    parser.add_argument('--single-input', type=Path, default=ROOT_BASE /
                        'Jps2026AlignmentStrip-Seed3x3ChargeJps2026Alignment/through_event_05434-05438.root')
    parser.add_argument('--shower-input', type=Path, default=ROOT_BASE /
                        'Jps2026AlignmentStrip-Shower2HitJps2026Alignment/through_event_05265.root')
    parser.add_argument('--bins', type=int, default=60)
    parser.add_argument('--single-fit-half-width', type=float, default=0.5)
    parser.add_argument('--shower-fit-half-width', type=float, default=0.9)
    args = parser.parse_args()
    output = args.output.resolve()
    if output.exists():
        parser.error(f'Output exists; choose a new directory: {output}')
    engine = PROJECT / 'bin/analysis_allrun_extra_data'
    for path in (engine, args.single_input, args.shower_input):
        if not path.is_file():
            parser.error(f'Missing file: {path}')
    # Detect an old server executable before creating output.
    usage = subprocess.run([str(engine)], capture_output=True, text=True)
    if '--slide-style' not in usage.stdout + usage.stderr:
        parser.error('Executable lacks --slide-style; rebuild bin/analysis_allrun_extra_data')
    output.mkdir(parents=True)
    report = ['# スライド用残差分布の数値', '',
              '残差は DUT再構成位置 − トラッカー外挿位置 [mm]。',
              '図中の注記は Work in Progress / Run / Energy / W plate の4項目。',
              '以下は図から外した情報を含む、今回の実行結果。', '',
              f'ヒストグラム：−3 ～ 3 mm、{args.bins}ビン、ビン幅 {6 / args.bins:g} mm。',
              'フィット：3隣接ビンの件数和が最大となるビンを中心とする範囲でGaussianをフィット。',
              'フィットは今回再実行する。波形処理・ヒット抽出・位置再構成は実行しない。', '']
    all_rows = []
    commands = []
    for label, source, half in [('single', args.single_input, args.single_fit_half_width),
                                ('shower', args.shower_input, args.shower_fit_half_width)]:
        target = output / label
        command = [str(engine), str(source.resolve()), str(target), '--bins', str(args.bins),
                   '--fit-half-width', str(half), '--slide-style']
        commands.append(command)
        subprocess.run(command, cwd=PROJECT, check=True)
        with (target / 'fit_results.csv').open(newline='') as stream:
            rows = list(csv.DictReader(stream))
        if len(rows) != 4:
            raise RuntimeError(f'Expected four fit rows: {target}')
        all_rows.extend(dict(dataset=label, **r) for r in rows)
        first = rows[0]
        report.extend([f'## {label}: Run {first["run_number"]}', '',
                       f'Energy = {first["energy"]} GeV、W = {first["nw"]}、Position = {first["position"]}。',
                       f'フィット半幅 = {half:g} mm。入力：`{source.resolve()}`。', '',
                       '| 方向 | μ ± 誤差 [mm] | σ ± 誤差 [mm] | フィット範囲 [mm] | χ² / ndf | Entries | 範囲外 (下/上) | status / valid / covariance | σ上限 [mm] / 境界到達 |',
                       '|---|---:|---:|---|---|---:|---|---|---|'])
        for r in rows:
            def f(key):
                return f'{float(r[key]):.3f}'
            report.append(f'| {r["side"].title()} {r["axis"].upper()} '
                          f'| {f("mean_mm")} ± {f("mean_err_mm")} '
                          f'| {f("sigma_mm")} ± {f("sigma_err_mm")} '
                          f'| [{f("fit_min_mm")}, {f("fit_max_mm")}] '
                          f'| {f("chi2")} / {r["ndf"]} | {r["entries"]} '
                          f'| {r["underflow"]} / {r["overflow"]} '
                          f'| {r["fit_status"]} / {r["fit_valid"]} / {r["cov_matrix_status"]} '
                          f'| {r["sigma_max_mm"]} / {r["fit_at_limit"]} |')
        report.append('')
    (output / 'slide_numbers.md').write_text('\n'.join(report) + '\n', encoding='utf-8')
    with (output / 'slide_numbers.csv').open('w', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=list(all_rows[0]))
        writer.writeheader()
        writer.writerows(all_rows)
    (output / 'commands.json').write_text(json.dumps(commands, indent=2) + '\n')
    print(f'Slide values: {output / "slide_numbers.md"}')


if __name__ == '__main__':
    main()
