#!/usr/bin/env python3
"""Independently verify the core-only fits, canonical paths and variance subtraction."""
import csv
import json
import math
from pathlib import Path
import sys

import numpy as np
import ROOT

PROJECT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PROJECT / 'tools'))
from position_analysis_paths import aggregate_base, resolve_result_path


def verify_fits(csv_file, bins=120, half_width=0.5):
    rows = list(csv.DictReader(csv_file.open()))
    by_file = {}
    for row in rows:
        by_file.setdefault(row['input_file'], []).append(row)
    for path, records in by_file.items():
        f = ROOT.TFile.Open(path, 'READ')
        assert f and not f.IsZombie()
        columns = ['dut_position_' + d + '_' + a for d in ['front', 'back'] for a in ['x', 'y']]
        columns += ['extrapolated_' + d + '_' + a for d in ['front', 'back'] for a in ['x', 'y']]
        values = ROOT.RDataFrame(f.Get('tree')).AsNumpy(columns)
        for row in records:
            tag = row['run_number'] + '_' + row['side'] + '_' + row['axis']
            v = np.ascontiguousarray(values['dut_position_' + row['side'] + '_' + row['axis']] - values['extrapolated_' + row['side'] + '_' + row['axis']])
            hist = ROOT.TH1D('h' + tag, '', bins, -3, 3)
            hist.FillN(len(v), v, np.ones(len(v), dtype=np.float64))
            score = [sum(hist.GetBinContent(j) for j in range(max(1, b-1), min(bins, b+1)+1)) for b in range(1, bins+1)]
            center = hist.GetBinCenter(int(np.argmax(score)) + 1)
            assert int(row['histogram_bins']) == bins
            assert float(row['fit_half_width_mm']) == half_width
            assert math.isclose(float(row['fit_min_mm']), center-half_width, abs_tol=1e-12)
            assert math.isclose(float(row['fit_max_mm']), center+half_width, abs_tol=1e-12)
            fn = ROOT.TF1('f' + tag, '[0]*exp(-0.5*((x-[1])/[2])^2)', center-half_width, center+half_width)
            fn.SetParameters(hist.GetMaximum(), center, 0.5)
            upper = 2.0 if int(row['run_number'].split('-')[0]) == 5265 and row['side'] == 'back' and row['axis'] == 'x' else 1.0
            fn.SetParLimits(2, 0.01, upper)
            r = hist.Fit(fn, 'RSQ0N')
            for key, actual in [('mean_mm', fn.GetParameter(1)), ('mean_err_mm', fn.GetParError(1)),
                                ('sigma_mm', fn.GetParameter(2)), ('sigma_err_mm', fn.GetParError(2)),
                                ('fit_status', int(r)), ('ndf', fn.GetNDF())]:
                assert math.isclose(float(row[key]), actual, rel_tol=1e-8, abs_tol=1e-8), (tag, key)
        f.Close()
    return len(rows)


def main():
    ROOT.gROOT.SetBatch(True)
    base = aggregate_base(PROJECT)
    key = 'core_h0p5_b120'
    result = base / 'reference_Seed3x3ChargeJps2026Alignment' / key
    manifest = json.loads((result / 'analysis.json').read_text())
    single = Path(manifest['reference_fit']).parent
    checked = verify_fits(single / 'fit_results.csv')
    checked += verify_fits(base / 'difference' / key / 'fit_results.csv')
    # Independently compare the averaged variance and uncertainty to the CSV and app logs.
    shower = list(csv.DictReader((base / 'difference' / key / 'fit_results.csv').open()))
    reference = {(r['side'], r['axis']): (float(r['sigma_mm']), float(r['sigma_err_mm']))
                 for r in csv.DictReader((single / 'fit_results.csv').open())}
    for row in csv.DictReader((result / 'grouped_resolution.csv').open()):
        source = [r for r in shower if r['side'] == row['side'] and r['axis'] == row['axis']
                  and float(r['energy']) == float(row['energy_GeV']) and int(r['nw']) == int(row['nw'])
                  and float(r['position']) == float(row['position']) and r['fit_status'] == '0' and r['fit_valid'] == '1']
        weights = [1 / (2*float(r['sigma_mm'])*float(r['sigma_err_mm']))**2 for r in source]
        mean = sum(w*float(r['sigma_mm'])**2 for w, r in zip(weights, source)) / sum(weights)
        r, e = reference[(row['side'], row['axis'])]
        d = mean-r*r
        assert math.isclose(float(row['variance_difference_mm2']), d, rel_tol=1e-12, abs_tol=1e-12)
        if d > 0:
            error = math.hypot(math.sqrt(1/sum(weights)), 2*r*e)/(2*math.sqrt(d))
            assert math.isclose(float(row['sigma_diff_mm']), math.sqrt(d), rel_tol=1e-12)
            assert math.isclose(float(row['sigma_diff_err_mm']), error, rel_tol=1e-12)
    migration = PROJECT / 'result/position_result_migrations.json'
    if migration.exists():
        import hashlib
        for move in json.loads(migration.read_text()):
            assert not (PROJECT / move['source']).exists()
            assert hashlib.sha256(resolve_result_path(PROJECT, PROJECT / move['target']).read_bytes()).hexdigest() == move['sha256']
    print('Verified core fits:', checked, '; variance subtraction; canonical paths; migration hashes')


if __name__ == '__main__':
    main()
