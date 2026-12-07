#!/usr/bin/env python3
"""Check centered histograms against every stored event and recorded alignment."""
import json
from pathlib import Path

import numpy as np
import ROOT

ROOT.gROOT.SetBatch(True)
project = Path(__file__).resolve().parents[2]
condition = 'Jps2026AlignmentStrip-Shower2HitJps2026Alignment'
input_directory = project / 'data/through_event/correct_threshold/CorrectThresTracker-CorrectThresDut' / condition
records = []
for path in sorted(input_directory.glob('*.root')):
    file = ROOT.TFile.Open(str(path), 'READ')
    tree = file.Get('tree')
    run = file.Get('run_number').GetTitle()
    directory = project / ('result/run_' + run) / 'through_event/correct_threshold/CorrectThresTracker-CorrectThresDut' / condition
    settings = json.loads((directory / 'conditions.json').read_text())
    arrays = ROOT.RDataFrame(tree).AsNumpy()
    output = ROOT.TFile.Open(str(directory/'dut_extrapolated_track_correlation.root'), 'READ')
    half_ranges = []
    max_difference_change = 0.
    for panel, (side, axis) in zip(settings['panels'], [('front','x'), ('back','x'), ('front','y'), ('back','y')]):
        hist = output.Get(panel['histogram'])
        offset = settings['alignment_constants_mm']['dut_' + side][axis]
        extrapolated = arrays['extrapolated_' + side + '_' + axis]
        reconstructed = arrays['dut_position_' + side + '_' + axis]
        shifted_x, shifted_y = extrapolated + offset, reconstructed + offset
        delta = (shifted_y-shifted_x) - (reconstructed-extrapolated)
        max_difference_change = max(max_difference_change, float(np.max(np.abs(delta))))
        assert np.allclose(delta, 0, rtol=0, atol=2e-15)
        assert hist.GetEntries() == tree.GetEntries() == hist.Integral()
        half = hist.GetXaxis().GetXmax()
        half_ranges.append(half)
        assert hist.GetXaxis().GetXmin() == hist.GetYaxis().GetXmin() == -half
        assert hist.GetYaxis().GetXmax() == half
        assert hist.GetXaxis().GetBinWidth(1) == hist.GetYaxis().GetBinWidth(1) == .125
        counts, _, _ = np.histogram2d(shifted_x, shifted_y, bins=hist.GetNbinsX(), range=[[-half, half],[-half, half]])
        for i in range(hist.GetNbinsX()):
            for j in range(hist.GetNbinsY()):
                assert counts[i,j] == hist.GetBinContent(i+1,j+1)
    assert len(set(half_ranges)) == 1
    for name in ['dut_extrapolated_track_correlation.png', 'dut_extrapolated_track_correlation.pdf', 'PLOTS.md', 'plot_descriptions.json']:
        assert (directory/name).is_file()
    output.Close()
    file.Close()
    records.append({'run': run, 'all_events_in_all_four_pads': True,
                    'histograms_match_event_coordinates': True, 'common_half_range_mm': half_ranges[0],
                    'max_unbinned_difference_change_mm': max_difference_change})
Path(__file__).with_name('centered_correlations_validation.json').write_text(json.dumps(records, indent=2)+'\n')
print('PASS:',len(records),'files: all events visible; histograms exact; difference unchanged within rounding')
