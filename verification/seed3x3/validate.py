#!/usr/bin/env python3
"""Independently check selection, all reconstructed branches, fits and preservation."""
import argparse
import hashlib
import json
import sys
import re
from pathlib import Path

import numpy as np
import ROOT

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from position_analysis_paths import run_base, resolve_result_path


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(8 * 1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def read(path, columns=None):
    f = ROOT.TFile.Open(str(path), 'READ')
    assert f and not f.IsZombie(), path
    t = f.Get('tree')
    if columns is None:
        columns = [b.GetName() for b in t.GetListOfBranches()]
    a = ROOT.RDataFrame(t).AsNumpy(columns)
    f.Close()
    return a


def first_two(evt, ch, charge):
    order = np.lexsort((ch, -charge, evt))
    starts = np.r_[0, np.flatnonzero(np.diff(evt[order])) + 1]
    counts = np.diff(np.r_[starts, len(order)])
    starts = starts[counts >= 2]
    return order[starts], order[starts + 1]


def stats(v):
    return dict(n=len(v), mean_mm=float(np.mean(v)),
                sample_stddev_mm=float(np.std(v, ddof=1)), rms_mm=float(np.sqrt(np.mean(v * v))))


def fit(v, name):
    hist = ROOT.TH1D('h_' + name, '', 32, -3, 3)
    v = np.ascontiguousarray(v, dtype=np.float64)
    hist.FillN(len(v), v, np.ones(len(v), dtype=np.float64))
    center = hist.GetBinCenter(hist.GetMaximumBin())
    fn = ROOT.TF1('f_' + name, '[0]*exp(-0.5*((x-[1])/[2])^2)', center - 0.7, center + 0.7)
    fn.SetParameters(hist.GetMaximum(), center, 0.5)
    fn.SetParLimits(2, 0.01, 1.0)
    r = hist.Fit(fn, 'RSQ0N')
    return dict(n=len(v), mean_mm=fn.GetParameter(1), mean_error_mm=fn.GetParError(1),
                sigma_mm=fn.GetParameter(2), sigma_error_mm=fn.GetParError(2),
                fit_status=int(r), fit_valid=bool(r.IsValid()), covariance_status=r.CovMatrixStatus(),
                fit_range_mm=[center - 0.7, center + 0.7], histogram_bins=32,
                underflow=hist.GetBinContent(0), overflow=hist.GetBinContent(33))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--run', default='05434-05438')
    parser.add_argument('--result', type=Path)
    args = parser.parse_args()
    assert args.run == '05434-05438', 'The fit reproduction here uses the reference-run +/-0.7 mm window'
    ROOT.gROOT.SetBatch(True)
    project = Path(__file__).resolve().parents[2]
    result = args.result or run_base(project, args.run) / 'difference/legacy_jps/verification'
    feature = project / 'data/feature/correct_charge' / f'feature_{args.run}.root'
    hit = project / 'data/hit/correct_charge/CorrectThresTracker-CorrectThresDut' / f'hit_{args.run}.root'
    parent = project / 'data/through_event/correct_charge/CorrectThresTracker-CorrectThresDut'
    names = dict(seed='Seed3x3ChargeJps2026Alignment', full='Shower2HitJps2026Alignment')
    report = dict(run=args.run, feature=str(feature), hit=str(hit), root_version=ROOT.gROOT.GetVersion())

    # Reproduce hit selection from feature, independently of the C++ selection functions.
    f = ROOT.TFile.Open(str(feature), 'READ')
    assert f.Get('feature_condition').GetTitle() == 'correct_charge'
    frame = ROOT.RDataFrame(f.Get('tree'))
    selection = ('(board==0 && peak_adc < -40 && !(tot_th40 < 5 && -raise_slope_th40 > 30) && !(tot_th40 < 0))'
                 ' || (board==1 && peak_adc < -20 && !(tot_th20 < 4 && -raise_slope_th20 > 30) && !(tot_th20 < 0))')
    selected = frame.Filter(selection)
    cols = ['evt', 'board', 'ch', 'pedestal', 'peak_adc', 'peak_time']
    for out, branch in [('raise_time', 'raise_time'), ('fall_time', 'fall_time'), ('charge', 'charge'),
                        ('tot', 'tot'), ('raise_slope', 'raise_slope')]:
        selected = selected.Define('expected_' + out, f'board==0 ? {branch}_th40 : {branch}_th20')
        cols.append('expected_' + out)
    expected = selected.AsNumpy(cols)
    f.Close()
    h = read(hit)
    for key in h:
        np.testing.assert_array_equal(h[key], expected[key if key in expected else 'expected_' + key])
    assert np.all(np.isfinite(h['charge'])) and np.all(h['charge'] > 0)
    assert np.all(np.diff(h['evt']) >= 0)
    assert len(np.unique(np.stack([h[k] for k in ['evt', 'board', 'ch']], axis=1), axis=0)) == len(h['evt'])
    report['hit_rows_checked'] = len(h['evt'])
    del expected

    events = np.unique(h['evt'])
    index = np.searchsorted(events, h['evt'])
    n = len(events)
    strip = []
    for layer in range(4):
        m = (h['board'] == 0) & (h['ch'] // 8 == layer)
        e, ch, q = h['evt'][m], h['ch'][m] % 8, h['charge'][m]
        a, b = first_two(e, ch, q)
        good = (np.abs(ch[a] - ch[b]) == 1) & (q[a] + q[b] > 0)
        a, b = a[good], b[good]
        values = np.full(n, np.nan)
        offset = -1.07 if layer == 2 else -1.92 if layer == 3 else 0.0
        values[np.searchsorted(events, e[a])] = ((ch[a] * q[a] + ch[b] * q[b]) / (q[a] + q[b]) - 3.5) * 0.5 - offset
        strip.append(values)

    # Explicit physical mapping, not inferred from numeric channel adjacency.
    xy = np.array([(2, 0), (3, 0), (2, 1), (3, 1), (2, 2), (3, 2), (2, 3), (3, 3),
                   (0, 3), (1, 3), (0, 2), (1, 2), (0, 1), (1, 1), (0, 0), (1, 0)])
    pixels = dict(seed=[], full=[])
    region_counts, total_counts, total_charges, edge_seeds = [], [], [], []
    for layer in range(2):
        m = (h['board'] == 1) & (h['ch'] // 16 == layer)
        e, ch, q = h['evt'][m], h['ch'][m], h['charge'][m]
        ix = index[m]
        pos = xy[ch % 16]
        order = np.lexsort((ch, -q, e))
        starts = np.r_[0, np.flatnonzero(np.diff(e[order])) + 1]
        seeds = order[starts]
        seed_pos = np.full((n, 2), -100)
        seed_pos[ix[seeds]] = pos[seeds]
        near = np.all(np.abs(pos - seed_pos[ix]) <= 1, axis=1)
        region_counts.append(np.bincount(ix[near], minlength=n))
        total_counts.append(np.bincount(ix, minlength=n))
        total_charges.append(np.bincount(ix, weights=q, minlength=n))
        edge_seeds.append(np.any((seed_pos == 0) | (seed_pos == 3), axis=1))
        for method, use in [('seed', near), ('full', np.ones(len(q), dtype=bool))]:
            count = np.bincount(ix[use], minlength=n)
            weight = np.bincount(ix[use], weights=q[use], minlength=n)
            valid = (count >= 2) & (weight > 0)
            values = []
            for axis in range(2):
                weighted = np.bincount(ix[use], weights=q[use] * pos[use, axis], minlength=n)
                v = np.full(n, np.nan)
                offset = [[-1.69, -2.66], [-1.70, -2.74]][layer][axis]
                v[valid] = (weighted[valid] / weight[valid] - 1.5) * 0.5 - offset
                values.append(v)
            pixels[method].append(values)

    tracks = dict(slope_x=(strip[2] - strip[0]) / 375.0, slope_y=(strip[3] - strip[1]) / 375.0)
    for layer, z in [('front', 468.5), ('back', 488.0)]:
        tracks['extrapolated_' + layer + '_x'] = strip[0] + tracks['slope_x'] * (z + 22.0)
        tracks['extrapolated_' + layer + '_y'] = strip[1] + tracks['slope_y'] * (z - 2.0)
    output = {}
    report['methods'] = {}
    for method, condition in names.items():
        values = dict(evt=events, **tracks)
        for key, v in zip(['strip_position_front_x', 'strip_position_front_y', 'strip_position_back_x', 'strip_position_back_y'], strip):
            values[key] = v
        for layer, side in enumerate(['front', 'back']):
            for axis, a in enumerate(['x', 'y']):
                values[f'dut_position_{side}_{a}'] = pixels[method][layer][axis]
            values['n_hit_ch_' + side] = total_counts[layer]
            values['total_charge_' + side] = total_charges[layer]
        good = np.all(np.array([np.isfinite(v) for v in values.values()]), axis=0)
        path = parent / ('Jps2026AlignmentStrip-' + condition) / f'through_event_{args.run}.root'
        f = ROOT.TFile.Open(str(path), 'READ')
        for key, value in [('feature_condition', 'correct_charge'), ('tracker_condition', 'CorrectThresTracker'),
                           ('dut_condition', 'CorrectThresDut'), ('strip_reconstruction_condition', 'Jps2026AlignmentStrip'),
                           ('pixel_reconstruction_condition', condition), ('alignment_version', 'JPS2026'),
                           ('source_hit_file', str(hit))]:
            assert f.Get(key) and f.Get(key).GetTitle() == value, key
        alignment = json.loads(f.Get('alignment_constants_mm').GetTitle())
        assert alignment['strip'] == dict(x=-1.07, y=-1.92)
        assert alignment['dut_front'] == dict(x=-1.69, y=-2.66)
        assert alignment['dut_back'] == dict(x=-1.70, y=-2.74)
        if method == 'seed':
            assert json.loads(f.Get('pixel_reconstruction_definition').GetTitle())['minimum_region_hits'] == 2
        f.Close()
        actual = read(path)
        assert set(actual) == set(values)
        for key in actual:
            np.testing.assert_allclose(actual[key], values[key][good], rtol=1e-12, atol=1e-12, err_msg=key)
        output[method] = actual
        info = dict(path=str(path), entries=len(actual['evt']), all_branches_checked=sorted(actual), fits={})
        plot_dir = project / f'result/run_{args.run}/through_event/correct_charge/CorrectThresTracker-CorrectThresDut' / ('Jps2026AlignmentStrip-' + condition)
        text = (plot_dir / 'difference/legacy_jps/fit_results.txt').read_text()
        blocks = dict(re.findall(r'\[(\w+)\]\n(.*?)(?=\n\[|\Z)', text, re.S))
        for side in ['front', 'back']:
            for axis in ['x', 'y']:
                key = side + '_' + axis
                v = actual['dut_position_' + key] - actual['extrapolated_' + key]
                info['fits'][key] = fit(v, method + '_' + key)
                block = blocks[key]
                for label, field in [('Mean_single', 'mean_mm'), ('Sigma_single', 'sigma_mm')]:
                    saved = float(re.search(label + r'\s*=\s*([-+\d.eE]+)', block).group(1))
                    assert abs(saved - info['fits'][key][field]) < 1e-6, (key, label)
                assert re.search(r'Fit_status\s*=\s*0\b', block), block
                assert re.search(r'Fit_valid\s*=\s*true\b', block), block
        info['region_hit_counts'] = {side: {str(int(k)): int(v) for k, v in zip(*np.unique(region_counts[l][good], return_counts=True))}
                                     for l, side in enumerate(['front', 'back'])}
        info['edge_seed_events'] = {side: int(np.sum(edge_seeds[l][good])) for l, side in enumerate(['front', 'back'])}
        report['methods'][method] = info

    common, ia, ib = np.intersect1d(output['seed']['evt'], output['full']['evt'], return_indices=True)
    report['common_events'] = len(common)
    report['common_comparison'] = {}
    for side in ['front', 'back']:
        for axis in ['x', 'y']:
            key = side + '_' + axis
            report['common_comparison'][key] = {}
            for method, indices in [('seed', ia), ('full', ib)]:
                a = output[method]
                v = (a['dut_position_' + key] - a['extrapolated_' + key])[indices]
                report['common_comparison'][key][method] = dict(statistics=stats(v), fit=fit(v, 'common_' + method + '_' + key))
    preserved = json.loads((result / 'preserved_inputs_sha256.json').read_text())
    for path, expected_digest in preserved.items():
        assert digest(resolve_result_path(project, project / path)) == expected_digest, 'Modified original: ' + path
    report['preserved_files_checked'] = len(preserved)
    report['input_sha256'] = dict(feature=digest(feature), hit=digest(hit))
    report['implementation_sha256'] = {str(p.relative_to(project)): digest(p) for p in [
        project / 'src/reconstruction_conditions.cpp', project / 'app/through_event_extractor_jps2026.cpp',
        project / 'src/selection_conditions.cpp', Path(__file__).resolve()]}
    report['validation_passed'] = True
    (result / 'validation.json').write_text(json.dumps(report, indent=2, allow_nan=False) + '\n')
    print(json.dumps(dict(hit_rows=report['hit_rows_checked'],
                          entries={k: v['entries'] for k, v in report['methods'].items()},
                          common_events=len(common), preserved_files=len(preserved), validation_passed=True)))


if __name__ == '__main__':
    main()
