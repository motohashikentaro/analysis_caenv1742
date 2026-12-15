#!/usr/bin/env python3
"""Overlay saved charge responses by W count or beam energy (PyROOT)."""
import argparse
import csv
import json
import math
from pathlib import Path
import re
import sys


from digitizer_units import DigitizerUnits


CHANNELS = ('front', 'back')
SOURCE_CHANNELS = CHANNELS + ('sum',)


def read_points(source, requested_w):
    with (source / 'condition_summary.csv').open() as stream:
        reader = csv.DictReader(stream)
        fields = reader.fieldnames
        rows = list(reader)
    groups, seen = {}, set()
    for row in rows:
        nw = int(row['nw'])
        if requested_w is not None and nw not in requested_w:
            continue
        condition, channel = row['condition_id'], row['channel']
        energy, position = float(row['energy_GeV']), float(row['position'])
        mean, error, n = float(row['mean_charge']), float(row['mean_stderr']), int(row['n'])
        if not math.isfinite(float(row['median'])):
            raise ValueError('Invalid median: ' + repr(row))
        if (not re.fullmatch(r'[A-Za-z0-9_][A-Za-z0-9_.-]*', condition)
                or channel not in SOURCE_CHANNELS or not all(map(math.isfinite, (energy, position, mean)))
                or energy <= 0 or n <= 0 or nw not in (0, 2, 3, 4, 5, 6)
                or not (math.isfinite(error) and error >= 0 or n == 1 and math.isnan(error))):
            raise ValueError('Invalid response point: ' + repr(row))
        key = condition, position, nw, channel, energy
        if key in seen:
            raise ValueError('Duplicate response point: ' + repr(key))
        seen.add(key)
        if nw == 0 or channel not in CHANNELS:
            continue
        groups.setdefault((condition, position), []).append(row)
    if not groups:
        raise ValueError('No response points selected')
    available = {int(row['nw']) for rows in groups.values() for row in rows}
    if requested_w is not None and set(requested_w) - available:
        raise ValueError('W counts absent from summary: ' + str(sorted(set(requested_w) - available)))
    return fields, groups


def read_fits(source, conditions, groups):
    families = {family['family_id']: family for family in conditions['response_families']}
    with (source / 'response_fits.csv').open() as stream:
        reader = csv.DictReader(stream)
        fields = reader.fieldnames
        rows = list(reader)
    fits = {}
    for row in rows:
        family = families[row['family_id']]
        key = family['condition_id'], float(family['position']), int(family['nw']), row['channel']
        if key in fits:
            raise ValueError('Duplicate response fit: ' + repr(key))
        if row['status'] == 'ok' and not all(math.isfinite(float(row[name])) for name in
                                            ('slope_charge_per_GeV', 'intercept_charge')):
            raise ValueError('Non-finite response fit: ' + repr(key))
        fits[key] = row
    selected = {}
    for (condition, position), points in groups.items():
        for point in points:
            key = condition, position, int(point['nw']), point['channel']
            if key not in fits:
                raise ValueError('Missing saved response fit: ' + repr(key))
            selected[key] = fits[key]
    return fields, selected


def upstream_label(total, channel):
    return f'W total = {total}'


def draw(ROOT, output, condition, position, rows, fits, mode='w', statistic='mean', legacy=False, units=None):
    units = units or DigitizerUnits()
    scale = units.coulomb_per_adc_sample
    tag = f'{condition}_position_{position:g}'
    name = tag + f'_response_{statistic}_{mode}_overlay'
    series_field = 'nw' if mode == 'w' else 'energy_GeV'
    x_field = 'energy_GeV' if mode == 'w' else 'nw'
    xlabel = 'Beam energy [GeV]' if mode == 'w' else 'Total W plate count'
    ylabel = ('Mean' if statistic == 'mean' else 'Median') + ' charge [C]'
    value_field = 'mean_charge' if statistic == 'mean' else 'median'
    series_specs = []
    canvas = ROOT.TCanvas(name, name, 1200, 550)
    canvas.Divide(2, 1)
    colors = (ROOT.kBlue + 1, ROOT.kRed + 1, ROOT.kGreen + 2,
              ROOT.kMagenta + 1, ROOT.kOrange + 7, ROOT.kCyan + 2, ROOT.kBlack)
    markers = (20, 21, 22, 23, 33, 34, 29)
    w_counts = sorted({int(row['nw']) for row in rows})
    energies = [float(row[x_field]) for row in rows]
    series_values = sorted({float(row[series_field]) for row in rows})
    x_padding = max(0.2, 0.05 * (max(energies) - min(energies)))
    # Keep graphs, fit lines and legends alive until the canvas has been saved and cleared.
    objects = []
    for panel, channel in enumerate(CHANNELS, 1):
        pad = canvas.cd(panel)
        pad.SetLeftMargin(0.18)
        pad.SetRightMargin(0.05)
        pad.SetBottomMargin(0.14)
        graphs, lines, low, high = [], [], 0.0, 0.0
        legend = ROOT.TLegend(0.22, 0.67, 0.89, 0.89)
        if len(series_values) > 3:
            legend.SetNColumns(2)
        legend.SetBorderSize(0)
        legend.SetFillStyle(0)
        legend.SetTextSize(0.032)
        for index, series in enumerate(series_values):
            points = sorted((r for r in rows if float(r[series_field]) == series and r['channel'] == channel),
                            key=lambda r: float(r[x_field]))
            if not points:
                continue
            graph = ROOT.TGraphErrors(len(points))
            graph.SetName(f'{name}_{channel}_series{index}')
            label = upstream_label(int(series), channel) if mode == 'w' else f'{series:g} GeV'
            graph.SetTitle(f'{label};{xlabel};{ylabel}')
            graph.SetMarkerStyle(markers[index % len(markers)])
            graph.SetMarkerSize(0.9)
            graph.SetMarkerColor(colors[index % len(colors)])
            graph.SetLineColor(colors[index % len(colors)])
            graph.SetLineWidth(2)
            for i, row in enumerate(points):
                mean, error = float(row[value_field]), float(row['mean_stderr'])
                error = error if statistic == 'mean' and math.isfinite(error) else 0.0
                mean, error = mean * scale, error * scale
                graph.SetPoint(i, float(row[x_field]), mean)
                graph.SetPointError(i, 0.0, error)
                low, high = min(low, mean - error), max(high, mean + error)
            series_specs.append(dict(channel=channel, label=label, series=series,
                                     x=[float(r[x_field]) for r in points],
                                     y=[scale * float(r[value_field]) for r in points],
                                     error=[scale * float(r['mean_stderr']) if statistic == 'mean' and math.isfinite(float(r['mean_stderr'])) else 0.0 for r in points],
                                     n=[int(r['n']) for r in points]))
            if mode == 'w' and statistic == 'mean':
                fit = fits[condition, position, int(series), channel]
                if int(fit['n_energy_points']) != len(points):
                    raise ValueError('Saved fit point count differs from summary: ' + graph.GetName())
                if fit['status'] == 'ok':
                    line = ROOT.TF1(graph.GetName() + '_fit', '[0]*x+[1]',
                                   float(points[0]['energy_GeV']), float(points[-1]['energy_GeV']))
                    line.SetParameters(scale * float(fit['slope_charge_per_GeV']), scale * float(fit['intercept_charge']))
                    line.SetLineColor(colors[index % len(colors)])
                    line.SetLineWidth(2)
                    low = min(low, line.Eval(line.GetXmin()), line.Eval(line.GetXmax()))
                    high = max(high, line.Eval(line.GetXmin()), line.Eval(line.GetXmax()))
                    lines.append(line)
            legend.AddEntry(graph, label, 'pe')
            graphs.append(graph)
        # Reserve space above the data for the two-column legend.
        margin = 0.65 * (high - low) if high > low else 1.0
        frame = pad.DrawFrame(0.0, 0.0,
                              max(energies) + x_padding, high + margin)
        frame.SetTitle(f'{channel} (position={position:g});{xlabel};{ylabel}')
        frame.GetXaxis().SetTitleSize(0.035)
        frame.GetYaxis().SetTitleSize(0.035)
        frame.GetYaxis().SetTitleOffset(1.6)
        frame.GetYaxis().CenterTitle()
        for line in lines:
            line.Draw('SAME')
        for graph in graphs:
            graph.Draw('P SAME')
        legend.Draw()
        objects.extend(graphs + lines + [legend])
    canvas.Modified()
    canvas.Update()
    relative = (Path(tag) if legacy else Path('by_' + mode) / tag) / ('response_' + statistic)
    (output / relative).parent.mkdir(parents=True, exist_ok=True)
    for extension in ('.png', '.pdf'):
        path = output / relative.with_suffix(extension)
        canvas.SaveAs(str(path))
        if not path.is_file() or path.stat().st_size == 0:
            raise RuntimeError('Missing figure: ' + str(path))
    if canvas.Write() <= 0:
        raise RuntimeError('Cannot save ROOT canvas: ' + name)
    canvas.Clear()
    canvas.Close()
    return dict(condition_id=condition, position=position, nw=w_counts, mode=mode, statistic=statistic,
                x=xlabel, y=ylabel, series=series_specs,
                files=[str(relative.with_suffix(ext)) for ext in ('.png', '.pdf')],
                root_canvas=name)


def main(default_mode='w'):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', type=Path, help='Existing energy-response result directory')
    parser.add_argument('output', type=Path, help='New or empty output directory')
    parser.add_argument('--nw', type=int, nargs='+', help='W total plate counts (default: all nonzero W counts)')
    parser.add_argument('--mode', choices=('w', 'energy', 'both'), default=default_mode)
    parser.add_argument('--statistic', choices=('mean', 'median'), default='mean')
    parser.add_argument('--full-scale-v', type=float, default=1.0, help='Input FSR in Vpp (standard: 1; customized: 2)')
    parser.add_argument('--sampling-rate-gsps', type=float, default=5.0)
    parser.add_argument('--impedance-ohm', type=float, default=50.0)
    args = parser.parse_args()
    units = DigitizerUnits(args.full_scale_v, args.sampling_rate_gsps, args.impedance_ohm)
    source, output = args.input.resolve(), args.output.resolve()
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        raise ValueError('Output must be new or empty: ' + str(output))
    conditions = json.loads((source / 'conditions.json').read_text())
    fields, groups = read_points(source, args.nw)
    fit_fields, fits = read_fits(source, conditions, groups)
    modes = ('w', 'energy') if args.mode == 'both' else (args.mode,)
    import ROOT
    ROOT.gROOT.SetBatch(True)
    ROOT.gStyle.SetOptStat(0)
    output.mkdir(parents=True, exist_ok=True)
    root_file = ROOT.TFile(str(output / 'analysis.root'), 'CREATE')
    if root_file.IsZombie():
        raise RuntimeError('Cannot create output ROOT file')
    plots = []
    try:
        for (condition, position), rows in sorted(groups.items()):
            if condition not in conditions['condition_groups']:
                raise ValueError('Unknown saved condition: ' + condition)
            for mode in modes:
                root_file.cd()
                plots.append(draw(ROOT, output, condition, position, rows, fits, mode, args.statistic,
                                  legacy=default_mode == 'w' and args.mode == 'w', units=units))
    finally:
        root_file.Close()
    with (output / 'plotted_points.csv').open('w', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=fields)
        writer.writeheader()
        for rows in groups.values():
            writer.writerows(rows)
    with (output / 'plotted_fits.csv').open('w', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=fit_fields)
        writer.writeheader()
        writer.writerows(fits.values())
    report = dict(source_directory=str(source), source_conditions=conditions, command=sys.argv,
                  modes=modes, statistic=args.statistic, unit_conversion=units.metadata(),
                  csv_units='plotted_points.csv and plotted_fits.csv retain source ADC*sample units; plot JSON and ROOT use C',
                  values='Saved mean_charge or median converted to C at drawing time; no reaggregation',
                  error='Mean: saved SEM = sample_stddev/sqrt(N); N=1: no error bar. Median: no error bars.',
                  lines='No polylines. Mean vs energy: saved Q=aE+b fits over measured ranges only. Median and charge vs W: no lines.',
                  fit_source=str(source / 'response_fits.csv'),
                  fit_method='Reuse saved slope, intercept, fit status and weighting without refitting',
                  grouping='Separate saved condition_id and position; overlay W total plate counts',
                  plots=plots)
    (output / 'plot_descriptions.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n')
    guide = ('# 電荷応答の重ね描き\n\n'
             f'統計量：{args.statistic}。平均はSEM付き、中央値は誤差棒なし。\n\n'
             'by_w：横軸エネルギー、系列はW。by_energy：横軸W総枚数、系列はエネルギー。\n'
             'W凡例は両面とも系の総枚数。W=0とsumは非表示。\n'
             f'入力集計：`{source / "condition_summary.csv"}`。\n\n'
             '縦軸は選択した統計量のcharge [C]。'
             'Front・Backを別パネルとし、系列を色とマーカーで区別する。\n'
             '同じ保存条件ID・入射位置の系列を重ねる。母集団・位置選別は入力解析から引き継ぐ。'
             '詳細は`plot_descriptions.json`の`source_conditions`を参照。\n'
             '平均・中央値・SEM・fit係数は描画時にCへ換算する。誤差棒はsample_stddev/√N、横誤差なし。'
             'N=1では平均だけを描く。線は平均のエネルギー依存に限り一次式Q=aE+bの保存fitを描く。'
             '測定点同士を結ぶ線は描かない。\n'
             '係数・成立状況・重み付けは入力の`response_fits.csv`からそのまま引き継ぎ、'
             '各系列の測定エネルギー範囲に描く。未成立のフィットは描かない。\n'
             '入力値（換算前）は`plotted_points.csv`と`plotted_fits.csv`、換算係数と描画点[C]は`plot_descriptions.json`、'
             'ROOT canvasは`analysis.root`に保存。\n\n')
    for plot in plots:
        guide += '\n'.join(f'- [{file}]({file})' for file in plot['files']) + '\n'
    (output / 'PLOTS.md').write_text(guide)
    (output / 'COMPLETE').write_text('energy_response_overlays\n')
    for plot in plots:
        print(output / plot['files'][0])


if __name__ == '__main__':
    main()
