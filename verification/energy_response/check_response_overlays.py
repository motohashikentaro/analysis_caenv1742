#!/usr/bin/env python3
"""Verify plotted ROOT points/errors and saved fit reuse against source CSVs."""
import csv
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile

PROJECT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PROJECT / 'tools'))
from plot_energy_response_w_overlay import read_points, upstream_label


def main():
    import ROOT
    source = Path(sys.argv[1]).resolve()
    names = ('condition_summary.csv', 'response_fits.csv', 'conditions.json')
    before = {n: (source / n).read_bytes() for n in names}
    rows = list(csv.DictReader((source / names[0]).open()))
    rows = [r for r in rows if int(r['nw']) != 0 and r['channel'] in ('front', 'back')]
    metadata = json.loads(before[names[2]])
    families = {r['family_id']: r for r in metadata['response_families']}
    fits = {(families[r['family_id']]['condition_id'], float(families[r['family_id']]['position']),
             int(families[r['family_id']]['nw']), r['channel']): r
            for r in csv.DictReader((source / names[1]).open())}
    command = [sys.executable, str(PROJECT / 'tools/plot_energy_response_overlays.py')]
    with tempfile.TemporaryDirectory(prefix='charge_overlays_') as temp:
        temp = Path(temp)
        for statistic, fsr in (('mean', 1.0), ('median', 1.0), ('mean', 2.0)):
            output = temp / f'{statistic}_{fsr}'
            subprocess.run(command + [str(source), str(output), '--statistic', statistic, '--full-scale-v', str(fsr)], check=True)
            scale = fsr / 4096 * 0.2e-9 / 50
            report = json.loads((output / 'plot_descriptions.json').read_text())
            assert list(csv.DictReader((output / 'plotted_points.csv').open())) == rows
            assert report['unit_conversion']['charge_unit'] == 'C'
            assert len(report['plots']) == 2 * len({(r['condition_id'], r['position']) for r in rows})
            root = ROOT.TFile(str(output / 'analysis.root'))
            for plot in report['plots']:
                assert plot['y'].endswith('[C]')
                canvas = root.Get(plot['root_canvas'])
                assert canvas
                for panel, channel in enumerate(('front', 'back'), 1):
                    assert not canvas.GetPad(3)
                    frame = canvas.GetPad(panel).GetPrimitive('hframe')
                    assert frame.GetXaxis().GetXmin() == 0.0 and frame.GetMinimum() == 0.0
                    objects = list(canvas.GetPad(panel).GetListOfPrimitives())
                    graphs = [p for p in objects if p.InheritsFrom('TGraphErrors')]
                    lines = [p for p in objects if p.InheritsFrom('TF1')]
                    selected = [r for r in rows if r['condition_id'] == plot['condition_id']
                                and float(r['position']) == plot['position'] and r['channel'] == channel]
                    sf, xf = ('nw', 'energy_GeV') if plot['mode'] == 'w' else ('energy_GeV', 'nw')
                    series = sorted({float(r[sf]) for r in selected})
                    assert len(graphs) == len(series)
                    expected_lines = []
                    for graph, value in zip(graphs, series):
                        expected = sorted([r for r in selected if float(r[sf]) == value], key=lambda r: float(r[xf]))
                        assert graph.GetN() == len(expected)
                        for i, row in enumerate(expected):
                            y = scale * float(row['mean_charge' if statistic == 'mean' else 'median'])
                            sem = float(row['mean_stderr'])
                            error = sem * scale if statistic == 'mean' and math.isfinite(sem) else 0.
                            assert graph.GetPointX(i) == float(row[xf]) and math.isclose(graph.GetPointY(i), y, rel_tol=1e-14)
                            assert graph.GetErrorX(i) == 0. and math.isclose(graph.GetErrorY(i), error, rel_tol=1e-14, abs_tol=1e-30)
                        if plot['mode'] == 'w' and statistic == 'mean':
                            fit = fits[plot['condition_id'], plot['position'], int(value), channel]
                            if fit['status'] == 'ok':
                                expected_lines.append((expected, fit))
                    assert len(lines) == len(expected_lines)
                    for line, (expected, fit) in zip(lines, expected_lines):
                        assert math.isclose(line.GetParameter(0), scale * float(fit['slope_charge_per_GeV']), rel_tol=1e-14)
                        assert math.isclose(line.GetParameter(1), scale * float(fit['intercept_charge']), rel_tol=1e-14, abs_tol=1e-30)
                        assert line.GetXmin() == float(expected[0]['energy_GeV'])
                        assert line.GetXmax() == float(expected[-1]['energy_GeV'])
                assert all((output / f).stat().st_size > 0 for f in plot['files'])
            root.Close()
            assert (output / 'COMPLETE').is_file()
            result = subprocess.run(command + [str(source), str(output)], capture_output=True)
            assert result.returncode != 0 and b'new or empty' in result.stderr
        # Exercise selection, duplicate protection and grouping without drawing.
        fixture = temp / 'fixture'; fixture.mkdir()
        with (fixture / names[0]).open('w', newline='') as f:
            writer = csv.DictWriter(f, fieldnames=list(rows[0])); writer.writeheader()
            writer.writerows(rows)
            writer.writerow(dict(rows[0], condition_id='other', position='2', nw='0', n='1', mean_stderr='nan'))
        _, groups = read_points(fixture, None)
        assert ('other', 2.) not in groups
        _, filtered = read_points(fixture, [2])
        assert all(r['nw'] == '2' for group in filtered.values() for r in group)
        with (fixture / names[0]).open('a', newline='') as f:
            csv.DictWriter(f, fieldnames=list(rows[0])).writerow(rows[0])
        try:
            read_points(fixture, None)
        except ValueError as e:
            assert 'Duplicate' in str(e)
        else:
            raise AssertionError('Duplicate accepted')
    assert upstream_label(0, 'sum') == 'W total = 0'
    assert upstream_label(6, 'front') == 'W total = 6'
    assert upstream_label(6, 'back') == 'W total = 6'
    assert all((source / n).read_bytes() == b for n, b in before.items())
    print('PASS: both modes, mean/median, ROOT points/errors/fits, grouping/filter, N=1, W=0, unchanged input')


if __name__ == '__main__':
    main()
