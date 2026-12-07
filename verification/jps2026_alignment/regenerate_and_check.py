#!/usr/bin/env python3
"""Generate the local JPS2026 ROOT set and verify all branches against legacy files."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np
import ROOT


def sha256(path):
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check-only', action='store_true')
    args = parser.parse_args()
    project = Path(__file__).resolve().parents[2]
    hit = project / 'data/hit/correct_threshold/CorrectThresTracker-CorrectThresDut'
    parent = project / 'data/through_event/correct_threshold/CorrectThresTracker-CorrectThresDut'
    old = parent / 'NewAlignmentStrip-Shower2HitNewAlignment'
    new = parent / 'Jps2026AlignmentStrip-Shower2HitJps2026Alignment'
    inputs = sorted(hit.glob('hit_*.root'))
    assert inputs, 'No input files'
    originals = list(inputs) + sorted(old.glob('*.root'))
    historical = project / 'result/run_05265/through_event/correct_threshold/CorrectThresTracker-CorrectThresDut/NewAlignmentStrip-Shower2HitNewAlignment'
    if historical.is_dir():
        originals += sorted(p for p in historical.iterdir() if p.is_file())
    hashes = {str(p.relative_to(project)): sha256(p) for p in originals}
    log_path = Path(__file__).with_name('generation.log')
    if not args.check_only:
        with log_path.open('w') as log:
            subprocess.run(['bash', str(project / 'script/throuevt_extra_jps2026.sh'), str(hit)],
                           cwd=project, stdout=log, stderr=subprocess.STDOUT, check=True)
    records = []
    for source in inputs:
        name = source.name.replace('hit_', 'through_event_', 1)
        old_path, new_path = old / name, new / name
        assert new_path.is_file(), new_path
        a_file = ROOT.TFile.Open(str(old_path), 'READ')
        b_file = ROOT.TFile.Open(str(new_path), 'READ')
        assert a_file and b_file and not a_file.IsZombie() and not b_file.IsZombie()
        a_tree, b_tree = a_file.Get('tree'), b_file.Get('tree')
        branches = sorted(branch.GetName() for branch in a_tree.GetListOfBranches())
        assert branches == sorted(branch.GetName() for branch in b_tree.GetListOfBranches())
        a = ROOT.RDataFrame(a_tree).AsNumpy(branches)
        b = ROOT.RDataFrame(b_tree).AsNumpy(branches)
        # Compare by event ID, and independently check the saved event ordering.
        assert np.array_equal(a['evt'], b['evt']), name
        assert len(np.unique(a['evt'])) == len(a['evt']), 'Duplicate event IDs: ' + name
        ia, ib = np.argsort(a['evt']), np.argsort(b['evt'])
        for branch in branches:
            assert np.array_equal(a[branch][ia], b[branch][ib], equal_nan=True), (name, branch)
        assert b_file.Get('strip_reconstruction_condition').GetTitle() == 'Jps2026AlignmentStrip'
        assert b_file.Get('pixel_reconstruction_condition').GetTitle() == 'Shower2HitJps2026Alignment'
        assert b_file.Get('alignment_version').GetTitle() == 'JPS2026'
        snapshot = json.loads(b_file.Get('alignment_constants_mm').GetTitle())
        assert snapshot['strip'] == {'x': -1.07, 'y': -1.92}
        assert snapshot['dut_front'] == {'x': -1.69, 'y': -2.66}
        assert snapshot['dut_back'] == {'x': -1.70, 'y': -2.74}
        for metadata in ['run_number', 'feature_condition', 'tracker_condition', 'dut_condition']:
            assert a_file.Get(metadata).GetTitle() == b_file.Get(metadata).GetTitle()
        records.append({'file': name, 'entries': int(a_tree.GetEntries()),
                        'all_branches_equal_by_event_id': True, 'branches': branches,
                        'alignment_snapshot': snapshot, 'output_sha256': sha256(new_path)})
        print(name, a_tree.GetEntries(), 'events: all branches identical', flush=True)
        a_file.Close()
        b_file.Close()
    # Refusal to overwrite is tested against a real output; no data is modified.
    first = inputs[0]
    output = new / first.name.replace('hit_', 'through_event_', 1)
    before = sha256(output)
    result = subprocess.run([str(project/'bin/through_event_extractor_jps2026'), str(first)],
                            cwd=project, text=True, capture_output=True)
    assert result.returncode != 0 and 'Output already exists' in result.stderr
    assert sha256(output) == before
    assert all(sha256(project / name) == digest for name, digest in hashes.items())
    report = {'input_directory': str(hit), 'output_directory': str(new), 'files': records,
              'original_files_unchanged': hashes, 'overwrite_refused': True}
    Path(__file__).with_name('validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS:', len(records), 'files; original files unchanged; overwrite refused')


if __name__ == '__main__':
    main()
