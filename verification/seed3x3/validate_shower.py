#!/usr/bin/env python3
"""Validate correct_charge shower ROOTs and resolutions using the new single reference."""
import csv
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import subprocess
import sys

import numpy as np
import ROOT

PROJECT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PROJECT / "tools"))
from position_analysis_paths import aggregate_base, run_base, resolve_result_path
BASE = aggregate_base(PROJECT)
OUTPUT = BASE / 'reference_Seed3x3ChargeJps2026Alignment/legacy_allrun'
REF = run_base(PROJECT, '05434-05438') / 'difference/legacy_jps/fit_results.txt'
XY = np.array([(2, 0), (3, 0), (2, 1), (3, 1), (2, 2), (3, 2), (2, 3), (3, 3),
               (0, 3), (1, 3), (0, 2), (1, 2), (0, 1), (1, 1), (0, 0), (1, 0)])


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for c in iter(lambda: f.read(8 * 1024 * 1024), b''):
            h.update(c)
    return h.hexdigest()


def read(path):
    f = ROOT.TFile.Open(str(path), 'READ')
    assert f and not f.IsZombie()
    a = ROOT.RDataFrame(f.Get('tree')).AsNumpy()
    f.Close()
    return a


def read_reference():
    blocks = dict(re.findall(r'\[(\w+)\]\n(.*?)(?=\n\[|\Z)', REF.read_text(), re.S))
    return {key: tuple(map(float, re.search(r'Sigma_single\s*=\s*([\d.eE+-]+)\s*\+/-\s*([\d.eE+-]+)', v).groups()))
            for key, v in blocks.items()}


def expected_full(h):
    events = np.unique(h['evt'])
    index = np.searchsorted(events, h['evt'])
    n = len(events)
    result = dict(evt=events)
    strips = []
    for layer, key in enumerate(['front_x', 'front_y', 'back_x', 'back_y']):
        m = (h['board'] == 0) & (h['ch'] // 8 == layer)
        e, ch, q = h['evt'][m], h['ch'][m] % 8, h['charge'][m]
        order = np.lexsort((ch, -q, e))
        starts = np.r_[0, np.flatnonzero(np.diff(e[order])) + 1]
        counts = np.diff(np.r_[starts, len(order)])
        starts = starts[counts >= 2]
        a, b = order[starts], order[starts + 1]
        good = (np.abs(ch[a] - ch[b]) == 1) & (q[a] + q[b] > 0)
        a, b = a[good], b[good]
        v = np.full(n, np.nan)
        offset = -1.07 if layer == 2 else -1.92 if layer == 3 else 0.0
        v[np.searchsorted(events, e[a])] = ((ch[a] * q[a] + ch[b] * q[b]) / (q[a] + q[b]) - 3.5) * 0.5 - offset
        result['strip_position_' + key] = v
        strips.append(v)
    for layer, side in enumerate(['front', 'back']):
        m = (h['board'] == 1) & (h['ch'] // 16 == layer)
        ix, q, pos = index[m], h['charge'][m], XY[h['ch'][m] % 16]
        count = np.bincount(ix, minlength=n)
        weight = np.bincount(ix, weights=q, minlength=n)
        good = (count >= 2) & (weight > 0)
        result['n_hit_ch_' + side] = count
        result['total_charge_' + side] = weight
        for axis, a in enumerate(['x', 'y']):
            v = np.full(n, np.nan)
            w = np.bincount(ix, weights=q * pos[:, axis], minlength=n)
            offset = [[-1.69, -2.66], [-1.70, -2.74]][layer][axis]
            v[good] = (w[good] / weight[good] - 1.5) * 0.5 - offset
            result[f'dut_position_{side}_{a}'] = v
    result['slope_x'] = (strips[2] - strips[0]) / 375
    result['slope_y'] = (strips[3] - strips[1]) / 375
    for side, z in [('front', 468.5), ('back', 488.0)]:
        result[f'extrapolated_{side}_x'] = strips[0] + result['slope_x'] * (z + 22)
        result[f'extrapolated_{side}_y'] = strips[1] + result['slope_y'] * (z - 2)
    good = np.all([np.isfinite(x) for x in result.values()], axis=0)
    return {k: v[good] for k, v in result.items()}


def refit(v, row):
    name = row['run_number'] + '_' + row['side'] + '_' + row['axis']
    hist = ROOT.TH1D('h_' + name, '', 32, -3, 3)
    v = np.ascontiguousarray(v, dtype=np.float64)
    hist.FillN(len(v), v, np.ones(len(v), dtype=np.float64))
    center = hist.GetBinCenter(hist.GetMaximumBin())
    maximum = 2.0 if name == '5265_back_x' else 1.0
    fn = ROOT.TF1('fit_' + name, '[0]*exp(-0.5*((x-[1])/[2])^2)', center - 1.5, center + 1.5)
    fn.SetParameters(hist.GetMaximum(), center, 0.5)
    fn.SetParLimits(2, 0.01, maximum)
    r = hist.Fit(fn, 'RSQ0N')
    for key, value in [('entries', len(v)), ('underflow', hist.GetBinContent(0)), ('overflow', hist.GetBinContent(33)),
                       ('peak_bin_center_mm', center), ('fit_min_mm', center - 1.5), ('fit_max_mm', center + 1.5),
                       ('mean_mm', fn.GetParameter(1)), ('mean_err_mm', fn.GetParError(1)),
                       ('sigma_mm', fn.GetParameter(2)), ('sigma_err_mm', fn.GetParError(2)),
                       ('chi2', fn.GetChisquare()), ('ndf', fn.GetNDF()), ('fit_status', int(r))]:
        assert math.isclose(float(row[key]), value, rel_tol=1e-8, abs_tol=1e-8), (name, key, row[key], value)
    assert bool(r.IsValid()) == (row['fit_valid'] == '1')


def subtract(variance, error, reference):
    sigma, sigma_error = reference
    d = variance - sigma**2
    de = math.hypot(error, 2 * sigma * sigma_error)
    return dict(variance_difference_mm2=d, variance_error_mm2=de,
                sigma_diff_mm=math.sqrt(d) if d > 0 else None,
                sigma_diff_err_mm=de / (2 * math.sqrt(d)) if d > 0 else None,
                status='valid' if d > 0 else 'nonpositive_variance_difference')


def write_csv(path, rows):
    with path.open('w') as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--run')
    parser.add_argument('--aggregate', action='store_true')
    args = parser.parse_args()
    ROOT.gROOT.SetBatch(True)
    sources = json.loads((OUTPUT / 'generation.json').read_text())
    checks = OUTPUT / 'checks'
    checks.mkdir(exist_ok=True)
    if not args.run and not args.aggregate:
        # Bound ROOT/RDataFrame interpreter memory by running each input in a fresh process.
        for item in sources:
            subprocess.run([sys.executable, __file__, '--run', item['run']], check=True)
        subprocess.run([sys.executable, __file__, '--aggregate'], check=True)
        return
    fit_rows = list(csv.DictReader((BASE / 'difference/legacy_allrun/fit_results.csv').open()))
    assert len(fit_rows) == 4 * len(sources) == 72
    references = read_reference()
    checked = []
    for item in sources if args.run else []:
        run = item['run']
        if run != args.run:
            continue
        # Verify every saved hit value, not just event counts.
        f = ROOT.TFile.Open(item['feature'], 'READ')
        frame = ROOT.RDataFrame(f.Get('tree'))
        selection = ('(board==0 && peak_adc < -40 && !(tot_th40 < 5 && -raise_slope_th40 > 30) && !(tot_th40 < 0))'
                     ' || (board==1 && peak_adc < -20 && !(tot_th20 < 4 && -raise_slope_th20 > 30) && !(tot_th20 < 0))')
        selected = frame.Filter(selection)
        cols = ['evt', 'board', 'ch', 'pedestal', 'peak_adc', 'peak_time']
        for key in ['raise_time', 'fall_time', 'charge', 'tot', 'raise_slope']:
            selected = selected.Define('expected_' + key, f'board==0 ? {key}_th40 : {key}_th20')
            cols.append('expected_' + key)
        a = selected.AsNumpy(cols)
        f.Close()
        h = read(item['hit'])
        for key in h:
            np.testing.assert_array_equal(h[key], a[key if key in a else 'expected_' + key])
        assert np.all(h['charge'] > 0) and np.all(np.isfinite(h['charge']))
        del a
        expected = expected_full(h)
        actual = read(item['through_event'])
        assert set(actual) == set(expected)
        for key in expected:
            np.testing.assert_allclose(actual[key], expected[key], rtol=1e-12, atol=1e-12, err_msg=(run, key))
        f = ROOT.TFile.Open(item['through_event'], 'READ')
        for key, value in [('feature_condition', 'correct_charge'), ('pixel_reconstruction_condition', 'Shower2HitJps2026Alignment'),
                           ('strip_reconstruction_condition', 'Jps2026AlignmentStrip'), ('source_hit_file', item['hit'])]:
            assert f.Get(key).GetTitle() == value
        f.Close()
        for row in [r for r in fit_rows if int(r['run_number']) == int(run)]:
            key = row['side'] + '_' + row['axis']
            refit(actual['dut_position_' + key] - actual['extrapolated_' + key], row)
        record = dict(run=run, hit_rows=len(h['evt']), through_events=len(actual['evt']),
                      code_sha256=digest(Path(__file__)),
                      inputs_sha256={item[k]: digest(Path(item[k])) for k in ['feature', 'hit', 'through_event']})
        checked.append(record)
        (checks / f'{run}.json').write_text(json.dumps(record, indent=2) + '\n')
        print('Verified selection, full reconstruction and four fits:', run, flush=True)

    if args.run:
        assert len(checked) == 1, 'Unknown run'
        return
    for item in sources:
        record = json.loads((checks / (item['run'] + '.json')).read_text())
        assert record['code_sha256'] == digest(Path(__file__))
        for path, expected_hash in record['inputs_sha256'].items():
            assert digest(Path(path)) == expected_hash
        checked.append(record)

    per_run, groups, bounded = [], {}, []
    for row in fit_rows:
        key = row['side'] + '_' + row['axis']
        sigma, error = float(row['sigma_mm']), float(row['sigma_err_mm'])
        at_limit = sigma >= float(row['sigma_max_mm']) * 0.9999 or sigma <= float(row['sigma_min_mm']) * 1.0001
        if at_limit:
            bounded.append(dict(run=row['run_number'], direction=key, sigma_mm=sigma, maximum_mm=float(row['sigma_max_mm'])))
        good = row['fit_status'] == '0' and row['fit_valid'] == '1' and sigma > 0 and error > 0
        value = subtract(sigma**2, 2 * sigma * error, references[key])
        record = dict(run=row['run_number'], side=row['side'], axis=row['axis'], energy_GeV=float(row['energy']),
                      nw=int(row['nw']), position=float(row['position']), shower_sigma_mm=sigma,
                      shower_sigma_err_mm=error, reference_sigma_mm=references[key][0], reference_sigma_err_mm=references[key][1],
                      fit_accepted=good, fit_at_limit=at_limit, **value)
        if not good:
            record.update(sigma_diff_mm=None, sigma_diff_err_mm=None, status='invalid_fit')
        per_run.append(record)
        if good:
            group = (key, float(row['energy']), int(row['nw']), float(row['position']))
            groups.setdefault(group, []).append((sigma**2, 2 * sigma * error))
    grouped = []
    for (key, energy, nw, position), values in sorted(groups.items()):
        weights = [1 / error**2 for _, error in values]
        mean = sum(w * v for w, (v, _) in zip(weights, values)) / sum(weights)
        error = math.sqrt(1 / sum(weights))
        side, axis = key.split('_')
        grouped.append(dict(side=side, axis=axis, energy_GeV=energy, nw=nw, position=position, n_runs=len(values),
                            mean_variance_mm2=mean, mean_variance_err_mm2=error, **subtract(mean, error, references[key])))
    write_csv(OUTPUT / 'per_run_resolution.csv', per_run)
    write_csv(OUTPUT / 'grouped_resolution.csv', grouped)

    plotted_counts = {}
    for app in ['energy', 'tungsten', 'position']:
        text = (OUTPUT / 'logs' / f'{app}.log').read_text()
        lines = [x for x in text.splitlines() if re.match(r'^(front|back)_[xy],', x) and 'sigma_diff=' in x]
        plotted = {}
        for line in lines:
            head, values = line.split(', ', 1)
            prefix, numbers = values.split(', sigma_diff=')
            props = dict(x.split('=') for x in prefix.split(', '))
            value, error = numbers.removesuffix(' mm').split(' +/- ')
            key = (head, float(props['energy']), int(props['nw']), float(props.get('position', -1)))
            assert key not in plotted
            plotted[key] = (float(value), float(error), int(props['n_runs']))
        for g in grouped:
            key = (g['side'] + '_' + g['axis'], g['energy_GeV'], g['nw'], g['position'])
            if g['status'] == 'valid':
                value, error, n = plotted.pop(key)
                assert math.isclose(value, g['sigma_diff_mm'], rel_tol=1e-12)
                assert math.isclose(error, g['sigma_diff_err_mm'], rel_tol=1e-12)
                assert n == g['n_runs']
            else:
                assert key not in plotted
        assert not plotted
        used = list(csv.DictReader((OUTPUT / app / 'reference_used.csv').open()))
        assert len(used) == 4
        for r in used:
            assert (float(r['sigma_mm']), float(r['sigma_err_mm'])) == references[r['side'] + '_' + r['axis']]
        plotted_counts[app] = len(lines)

    preserved = json.loads((OUTPUT / 'preserved_sha256.json').read_text())
    for path, expected_hash in preserved.items():
        assert digest(resolve_result_path(PROJECT, PROJECT / path)) == expected_hash, 'Changed original: ' + path
    report = dict(validation_passed=True, checked_runs=checked, fits_checked=len(fit_rows),
                  grouped_points_checked=plotted_counts, reference_file=str(REF), reference_sha256=digest(REF),
                  fit_at_limit=bounded, preserved_files=len(preserved),
                  energy_GeV=sorted({g['energy_GeV'] for g in grouped}), nw=sorted({g['nw'] for g in grouped}),
                  positions=sorted({g['position'] for g in grouped}),
                  nonpositive_variance_differences=[g for g in grouped if g['status'] != 'valid'],
                  implementation_sha256={str(p.relative_to(PROJECT)): digest(p) for p in [
                      PROJECT / 'include/position_resolution_reference.h', PROJECT / 'app/analysis_allrun_extra_data.cpp',
                      *[PROJECT / 'app' / f'analysis_{a}_dependence.cpp' for a in ['energy', 'tungsten', 'position']],
                      Path(__file__).resolve()]})
    (OUTPUT / 'validation.json').write_text(json.dumps(report, indent=2, allow_nan=False) + '\n')
    print(json.dumps(dict(validation_passed=True, runs=len(checked), fits=len(fit_rows),
                          plotted_points=plotted_counts, fit_at_limit=len(bounded), preserved_files=len(preserved))))


if __name__ == '__main__':
    main()
