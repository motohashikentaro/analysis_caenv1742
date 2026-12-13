#!/usr/bin/env python3
"""Move legacy position-analysis results to the common layout, checking every hash.

No files under data/ are touched. Default is a dry run; --apply performs the moves.
"""
import argparse
import csv
import hashlib
import json
import re
from pathlib import Path

from position_analysis_paths import SINGLE, aggregate_base, run_base

PROJECT = Path(__file__).resolve().parents[1]


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for c in iter(lambda: f.read(8 * 1024 * 1024), b''):
            h.update(c)
    return h.hexdigest()


def plan(project):
    moves = {}
    base = aggregate_base(project)
    old = project / 'result/shower_resolution/seed3x3_reference_20261214'
    for src in old.rglob('*') if old.exists() else []:
        if src.is_file():
            relative = src.relative_to(old)
            if relative.parts[0] == 'fits':
                dst = base / 'difference/legacy_allrun' / Path(*relative.parts[1:])
            else:
                dst = base / ('reference_' + SINGLE) / 'legacy_allrun' / relative
            moves[src] = dst
    old = project / 'result/reconstruction/seed3x3_20261214_run05434-05438'
    for src in old.rglob('*') if old.exists() else []:
        if src.is_file():
            moves[src] = run_base(project, '05434-05438') / 'difference/legacy_jps/verification' / src.relative_to(old)
    # Keep the run/feature/hit/reconstruction hierarchy; use one difference subdirectory.
    for src in (project / 'result').glob('run_*/through_event/**/slide_*single_gaussian.*'):
        if src.name == 'slide_difference_histograms_single_gaussian.png':
            moves[src] = src.parent / 'difference/legacy_jps/difference.png'
        elif src.name == 'slide_fit_results_single_gaussian.txt':
            moves[src] = src.parent / 'difference/legacy_jps/fit_results.txt'
    etc = project / 'result/etc'
    for folder in [etc, etc / 'dependence_20261206']:
        if not folder.exists():
            continue
        feature, hit, reco = 'unrecorded', 'unrecorded', 'unrecorded'
        csv_path = folder / 'fit_results.csv'
        if csv_path.exists():
            for row in csv.DictReader(csv_path.open()):
                parts = Path(row.get('input_file', '')).parts
                if 'through_event' in parts:
                    i = parts.index('through_event')
                    feature, hit, reco = parts[i + 1:i + 4]
                    break
        legacy = aggregate_base(project, feature, hit, reco)
        revision = 'legacy_allrun' if folder == etc else 'legacy_20261206'
        for src in folder.iterdir():
            if not src.is_file():
                continue
            name = src.name
            if name == 'fit_results.csv' or (name.startswith('run_') and name.endswith('_single_gaussian.png')):
                moves[src] = legacy / 'difference' / revision / name
            elif name.startswith(('energy_dependence_', 'tungsten_dependence_', 'position_dependence_')):
                kind = name.split('_')[0]
                moves[src] = legacy / 'reference_legacy_jps2026' / revision / kind / name
            elif folder != etc and name.endswith('.log'):
                moves[src] = legacy / 'reference_legacy_jps2026' / revision / 'logs' / name
            elif folder == etc and name in ['sigma1.txt', 'sigma2.txt', 'sigma3.txt']:
                moves[src] = legacy / 'reference_legacy_jps2026' / 'legacy_jps' / name
    for src in (project / 'result/all_runs').glob('**/difference/legacy*/run_*_file_*_single_gaussian.png'):
        moves[src] = src
    for source, target in list(moves.items()):
        match = re.fullmatch(r'run_(\d+)_file_\d+_single_gaussian.png', target.name)
        if match:
            moves[source] = target.parent / 'runs' / ('run_' + match.group(1).zfill(5)) / 'difference.png'
    return moves


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--apply', action='store_true')
    args = parser.parse_args()
    moves = plan(PROJECT)
    if len(set(moves.values())) != len(moves):
        raise RuntimeError('Duplicate migration destination')
    for source, target in moves.items():
        if source.is_symlink() or target.exists():
            raise RuntimeError('Migration conflict: {} -> {}'.format(source, target))
    print('{} files; mode={}'.format(len(moves), 'apply' if args.apply else 'dry-run'))
    if not args.apply:
        return
    manifest_path = PROJECT / 'result/position_result_migrations.json'
    records = json.loads(manifest_path.read_text()) if manifest_path.exists() else []
    for source, target in moves.items():
        before = digest(source)
        target.parent.mkdir(parents=True, exist_ok=True)
        source.rename(target)
        if digest(target) != before:
            raise RuntimeError('Migration hash mismatch: ' + str(target))
        records.append(dict(source=str(source.relative_to(PROJECT)), target=str(target.relative_to(PROJECT)), sha256=before))
        manifest_path.write_text(json.dumps(records, indent=2) + '\n')
    # Remove only empty old result directories, bottom up.
    directories = set()
    for source in moves:
        directories.update(p for p in source.parents if p != PROJECT / 'result' and PROJECT / 'result' in p.parents)
    for directory in sorted(directories, key=lambda p: len(p.parts), reverse=True):
        if directory.is_dir() and not any(directory.iterdir()):
            directory.rmdir()
    print('Moved and hash-verified:', len(moves))
    print('Manifest:', manifest_path)


if __name__ == '__main__':
    main()
