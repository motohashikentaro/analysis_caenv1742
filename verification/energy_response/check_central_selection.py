#!/usr/bin/env python3
"""Check inclusive selection in all four DUT-centered extrapolated coordinates."""
import csv
import json
import math
from array import array
from pathlib import Path
import subprocess
import sys
import tempfile

import ROOT

ROOT.gROOT.SetBatch(True)
OFFSETS = [-1.69, -2.66, -1.70, -2.74]
POSITIONS = ['extrapolated_front_x', 'extrapolated_front_y', 'extrapolated_back_x', 'extrapolated_back_y']


def make_file(path, number, shift=0, omit=None):
    file = ROOT.TFile(str(path), 'RECREATE')
    tree = ROOT.TTree('tree', 'central box fixture')
    variables = {'total_charge_front': array('d', [0]), 'total_charge_back': array('d', [0]),
                 'n_hit_ch_front': array('i', [2]), 'n_hit_ch_back': array('i', [2])}
    variables.update({name: array('d', [0]) for name in POSITIONS})
    for name, value in variables.items():
        if name != omit:
            tree.Branch(name, value, name + ('/D' if value.typecode == 'd' else '/I'))
    positions = [[0,0,0,0], [1,0,0,0], [-1,0,0,0], [1.01,0,0,0],
                 [0,-1.01,0,0], [0,0,1.01,0], [0,0,0,-1.01], [1,-1,1,-1], [1+1e-10,0,0,0]]
    for i, position in enumerate(positions):
        variables['total_charge_front'][0] = 10*(i+1) + shift
        variables['total_charge_back'][0] = 2*variables['total_charge_front'][0]
        for j, name in enumerate(POSITIONS):
            variables[name][0] = position[j] - OFFSETS[j]
        tree.Fill()
    tree.Write()
    metadata = {
        'run_number': str(number), 'feature_condition': 'saved_charge', 'tracker_condition': 'saved_tracker',
        'dut_condition': 'saved_dut', 'strip_reconstruction_condition': 'Jps2026AlignmentStrip',
        'pixel_reconstruction_condition': 'Shower2HitJps2026Alignment',
        'alignment_constants_mm': json.dumps({'version':'JPS2026', 'unit':'mm',
            'dut_front': {'x':OFFSETS[0], 'y':OFFSETS[1]}, 'dut_back': {'x':OFFSETS[2], 'y':OFFSETS[3]}})
    }
    for name, value in metadata.items():
        if name != omit:
            ROOT.TNamed(name, value).Write()
    file.Close()


def main():
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix='central_response_check_') as temp:
        base = Path(temp)
        inputs = base/'input'
        inputs.mkdir()
        make_file(inputs/'run_1.root', 1)
        make_file(inputs/'run_2.root', 2, shift=10)
        metadata = base/'run_metadata.csv'
        metadata.write_text('run_number,energy,nw,position\n1,1,2,-1\n2,2,2,-1\n')
        output = base/'output'
        result = subprocess.run([str(binary), str(inputs), str(output), str(metadata)], text=True, capture_output=True)
        assert result.returncode == 0, result.stdout+result.stderr
        rows = list(csv.DictReader((output/'selection_summary.csv').open()))
        assert len(rows) == 2
        for row in rows:
            assert row['input_entries']=='9' and row['selected_entries']=='4'
            assert row['rejected_by_position']=='5' and math.isclose(float(row['selected_fraction']),4/9)
        stats = list(csv.DictReader((output/'run_summary.csv').open()))
        front = next(r for r in stats if r['run_number']=='1' and r['channel']=='front')
        assert front['n']=='4' and float(front['mean_charge'])==35
        fits = list(csv.DictReader((output/'response_fits.csv').open()))
        front_fit = next(r for r in fits if r['channel']=='front')
        assert math.isclose(float(front_fit['slope_charge_per_GeV']), 10)
        conditions = json.loads((output/'conditions.json').read_text())
        assert conditions['position_selection']['combine']=='AND across all four coordinates'
        assert conditions['position_selection']['boundaries']=='inclusive'
        assert all(r['input_entries']==9 and r['selected_entries']==4 for r in conditions['input_files'])
        descriptions = json.loads((output/'plot_descriptions.json').read_text())
        assert all('−1' in p['population'] for p in descriptions['plots'])
        assert '−1' in (output/'PLOTS.md').read_text()
        assert (output/'COMPLETE').is_file()
        for missing in ['alignment_constants_mm', 'extrapolated_back_y']:
            bad = base/(missing+'.root')
            make_file(bad, 1, omit=missing)
            result = subprocess.run([str(binary), str(bad), str(base/missing), str(metadata)], text=True, capture_output=True)
            assert result.returncode != 0 and not (base/missing/'COMPLETE').exists()
    print('PASS: correct local-coordinate transform, inclusive boundaries, all four cuts, selected charge statistics, counts and descriptions')


if __name__ == '__main__':
    main()
