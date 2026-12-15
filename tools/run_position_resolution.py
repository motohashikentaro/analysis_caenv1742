#!/usr/bin/env python3
"""Feature -> hit -> ROOT -> common core fit -> position-resolution dependencies.

Only Python's standard library and the project's ROOT C++ binaries are required.
"""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import re
import subprocess
import sys

from position_analysis_paths import FEATURE, HIT, STRIP, SHOWER, SINGLE, aggregate_base, run_base, fit_key, metadata_path

PROJECT = Path(__file__).resolve().parents[1]


def read_metadata(path):
    """Validate the numerical run table before generating any data."""
    metadata = {}
    with Path(path).open() as stream:
        for row in csv.DictReader(stream):
            run = int(row['run_number'])
            if run in metadata:
                raise RuntimeError('Duplicate run in metadata: ' + str(run))
            if run < 0 or int(row['nw']) < 0 or not all(math.isfinite(float(row[k])) for k in ['energy', 'position']):
                raise RuntimeError('Invalid metadata: ' + str(row))
            metadata[run] = row
    if not metadata:
        raise RuntimeError('Empty run metadata')
    return metadata


def input_inventory(project, metadata, reference_run, reference_condition, runs=None,
                    extract_missing=False, raw_dir=None):
    """File availability only: usable without ROOT, with every missing run visible."""
    project = Path(project)
    raw_dir = Path(raw_dir) if raw_dir is not None else project / 'data/root'
    feature_dir = project / 'data/feature' / FEATURE
    def record(run, pixel, row=None):
        feature = feature_dir / ('feature_' + run + '.root')
        raw = raw_dir / ('run_' + run + '.root')
        hit = project / 'data/hit' / FEATURE / HIT / ('hit_' + run + '.root')
        root = project / 'data/through_event' / FEATURE / HIT / (STRIP + '-' + pixel) / ('through_event_' + run + '.root')
        return dict(run=run, energy_GeV=float(row['energy']) if row else None,
                    nw=int(row['nw']) if row else None, position=float(row['position']) if row else None,
                    feature=str(feature), feature_exists=feature.is_file(),
                    raw=str(raw), raw_exists=raw.is_file(), hit=str(hit), hit_exists=hit.is_file(),
                    root=str(root), root_exists=root.is_file(),
                    state='feature_available' if feature.is_file() else
                          'extract_feature' if extract_missing and raw.is_file() else 'missing_feature')
    showers = [record(f'{number:05d}', SHOWER, row) for number, row in sorted(metadata.items())
               if int(row['nw']) > 0 and (runs is None or f'{number:05d}' in runs)]
    excluded = []
    for feature in sorted(feature_dir.glob('feature_*.root')):
        run = feature.stem[8:]
        reason = ('combined run or missing metadata' if not run.isdecimal() or int(run) not in metadata else
                  'single reference' if int(metadata[int(run)]['nw']) <= 0 else
                  'not requested' if runs is not None and run not in runs else None)
        if reason:
            excluded.append(dict(file=str(feature), reason=reason))
    available = [r for r in showers if r['state'] != 'missing_feature']
    missing = [r for r in showers if r['state'] == 'missing_feature']
    return dict(reference=record(reference_run, reference_condition), showers=showers, excluded=excluded,
                summary=dict(registered_shower_runs=sum(int(r['nw']) > 0 for r in metadata.values()),
                             requested_shower_runs=len(showers), available_shower_runs=len(available),
                             missing_shower_runs=len(missing),
                             available_positions=sorted({r['position'] for r in available})),
                availability_only=True)


def print_inventory(inventory):
    summary = inventory['summary']
    print('Registered W>0 runs: {registered_shower_runs}; requested: {requested_shower_runs}; '
          'available: {available_shower_runs}; missing features: {missing_shower_runs}'.format(**summary), flush=True)
    print('Available positions:', summary['available_positions'], flush=True)
    print('Reference:', inventory['reference']['run'], inventory['reference']['state'], flush=True)
    missing = [r['run'] for r in inventory['showers'] if r['state'] == 'missing_feature']
    if missing:
        print('Missing feature runs:', ' '.join(missing), flush=True)


def sha(path):
    h = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for data in iter(lambda: stream.read(8 * 1024 * 1024), b''):
            h.update(data)
    return h.hexdigest()


def save_json(path, value):
    Path(path).write_text(json.dumps(value, indent=2, allow_nan=False) + '\n')


def save_complete(path, signature):
    fingerprints = {str(p.relative_to(path.parent)): sha(p) for p in path.parent.rglob('*')
                    if p.is_file() and p.suffix in ['.png', '.pdf', '.csv', '.txt', '.log']}
    save_json(path, dict(signature, outputs_sha256=fingerprints))


def complete_matches(path, signature):
    if not path.exists():
        return False
    record = json.loads(path.read_text())
    fingerprints = record.pop('outputs_sha256', {})
    return bool(fingerprints) and record == signature and all(
        (path.parent / name).is_file() and sha(path.parent / name) == value for name, value in fingerprints.items())


def references(path):
    blocks = dict(re.findall(r'\[([^\]]+)\]\n(.*?)(?=\n\[|\Z)', Path(path).read_text(), re.S))
    result = {}
    for key in ['front_x', 'front_y', 'back_x', 'back_y']:
        text = blocks[key]
        if not re.search(r'Fit_status\s*=\s*0\b', text) or not re.search(r'Fit_valid\s*=\s*true\b', text):
            raise RuntimeError('Reference fit failed: ' + key)
        result[key] = tuple(map(float, re.search(r'Sigma_single\s*=\s*([\deE+.-]+)\s*\+/-\s*([\deE+.-]+)', text).groups()))
        if not all(math.isfinite(x) and x > 0 for x in result[key]):
            raise RuntimeError('Invalid reference width/error: ' + key)
    return result


def write_resolution_tables(fit_csv, reference_file, output):
    ref = references(reference_file)
    rows = list(csv.DictReader(Path(fit_csv).open()))
    groups, per_run = {}, []
    def difference(variance, error, direction):
        r, e = ref[direction]
        d = variance - r * r
        de = math.hypot(error, 2 * r * e)
        return dict(variance_difference_mm2=d, variance_error_mm2=de,
                    sigma_diff_mm=math.sqrt(d) if d > 0 else None,
                    sigma_diff_err_mm=de / (2 * math.sqrt(d)) if d > 0 else None,
                    status='valid' if d > 0 else 'nonpositive_variance_difference')
    for row in rows:
        direction = row['side'] + '_' + row['axis']
        s, e = float(row['sigma_mm']), float(row['sigma_err_mm'])
        good = row['fit_status'] == '0' and row['fit_valid'] == '1' and all(math.isfinite(x) and x > 0 for x in [s, e])
        data = dict(run=row['run_number'], side=row['side'], axis=row['axis'], energy_GeV=float(row['energy']),
                    nw=int(row['nw']), position=float(row['position']), shower_sigma_mm=s, shower_sigma_err_mm=e,
                    reference_sigma_mm=ref[direction][0], reference_sigma_err_mm=ref[direction][1],
                    fit_at_limit=row['fit_at_limit'] == '1')
        if good:
            data.update(difference(s*s, 2*s*e, direction))
            key = direction, data['energy_GeV'], data['nw'], data['position']
            groups.setdefault(key, []).append((s*s, 2*s*e))
        else:
            data.update(variance_difference_mm2=None, variance_error_mm2=None, sigma_diff_mm=None,
                        sigma_diff_err_mm=None, status='invalid_fit')
        per_run.append(data)
    grouped = []
    for (direction, energy, nw, position), values in sorted(groups.items()):
        weight = [1 / e**2 for _, e in values]
        mean = sum(w*v for w, (v, _) in zip(weight, values)) / sum(weight)
        error = math.sqrt(1 / sum(weight))
        side, axis = direction.split('_')
        grouped.append(dict(side=side, axis=axis, energy_GeV=energy, nw=nw, position=position, n_runs=len(values),
                            mean_variance_mm2=mean, mean_variance_err_mm2=error, **difference(mean, error, direction)))
    for name, data in [('per_run_resolution.csv', per_run), ('grouped_resolution.csv', grouped)]:
        if not data:
            raise RuntimeError('No valid resolution data: ' + name)
        with (output / name).open('w') as f:
            writer = csv.DictWriter(f, fieldnames=list(data[0]))
            writer.writeheader()
            writer.writerows(data)
    # Check all numerical plot values printed by the three C++ production apps.
    for kind in ['energy', 'tungsten', 'position']:
        values = {}
        for line in (output / kind / 'execution.log').read_text().splitlines():
            if not re.match(r'^(front|back)_[xy],', line) or 'sigma_diff=' not in line:
                continue
            direction, rest = line.split(', ', 1)
            props, number = rest.split(', sigma_diff=')
            props = dict(x.split('=') for x in props.split(', '))
            s, e = number[:-3].split(' +/- ')
            key = direction, float(props['energy']), int(props['nw']), float(props.get('position', -1))
            if key in values:
                raise RuntimeError('Duplicate plot point')
            values[key] = float(s), float(e), int(props['n_runs'])
        for row in grouped:
            if row['status'] != 'valid' or (kind != 'position' and abs(row['position'] + 1) > 1e-6):
                continue
            key = row['side'] + '_' + row['axis'], row['energy_GeV'], row['nw'], row['position']
            s, e, n = values.pop(key)
            if not math.isclose(s, row['sigma_diff_mm'], rel_tol=1e-12) or not math.isclose(e, row['sigma_diff_err_mm'], rel_tol=1e-12) or n != row['n_runs']:
                raise RuntimeError('Plot numerical check failed: ' + str(key))
        if values:
            raise RuntimeError('Unexpected plot points')
    return rows, grouped


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reuse-existing', action='store_true', help='Reuse ROOTs after metadata checks; fits require matching manifests')
    parser.add_argument('--extract-missing-features', action='store_true', help='Generate missing correct_charge feature from data/root; never overwrite')
    parser.add_argument('--raw-dir', type=Path, help='Raw waveform directory on the server (default: project/data/root)')
    parser.add_argument('--dry-run', action='store_true', help='Report input coverage without ROOT, binaries or data/result changes')
    parser.add_argument('--inventory-json', type=Path, help='Write the availability report, including missing runs and positions')
    parser.add_argument('--require-all-runs', action='store_true', help='Stop before processing if any requested metadata run lacks feature/raw input')
    parser.add_argument('--fits-only', action='store_true', help='Refit existing through-event ROOTs after metadata/alignment checks; do not regenerate or revalidate upstream hit arrays')
    parser.add_argument('--roots-only', action='store_true', help='Generate/check hit and new-condition through-event ROOTs; skip fits and plots')
    parser.add_argument('--reference-run', default='05434-05438')
    parser.add_argument('--reference-condition', choices=[SINGLE, SHOWER], default=SINGLE)
    parser.add_argument('--fit-half-width', type=float, default=0.9, help='Shower fit half-width in mm (default: 0.9)')
    parser.add_argument('--single-fit-half-width', type=float, default=0.5, help='Single reference fit half-width in mm (default: 0.5)')
    parser.add_argument('--bins', type=int, default=60, help='Difference histogram bins over [-3, 3] mm (default: 60, width 0.10 mm)')
    parser.add_argument('--label', default='', help='Optional new output revision, e.g. review2')
    parser.add_argument('--runs', nargs='+', help='Optional subset of shower run numbers; default: all registered W>0 features')
    args = parser.parse_args()
    if args.fits_only and (args.roots_only or args.extract_missing_features):
        parser.error('--fits-only cannot be combined with ROOT/feature generation')
    if not re.fullmatch(r'\d+(?:-\d+)?', args.reference_run):
        parser.error('Invalid reference run')
    args.reference_run = '-'.join(f'{int(r):05d}' for r in args.reference_run.split('-'))
    if args.runs:
        if any(not r.isdecimal() for r in args.runs):
            parser.error('--runs accepts single run numbers only')
        args.runs = sorted({f'{int(r):05d}' for r in args.runs})
    if args.label and not re.fullmatch(r'[A-Za-z0-9_]+', args.label):
        parser.error('Label must contain only letters, digits and underscores')
    if (not math.isfinite(args.fit_half_width) or not 0 < args.fit_half_width <= 1.5
            or not 32 <= args.bins <= 1200 or 2 * args.fit_half_width / (6 / args.bins) < 5):
        parser.error('Invalid fit range/binning; require at least five bins in the fit window')
    if (not math.isfinite(args.single_fit_half_width) or not 0 < args.single_fit_half_width <= 1.5
            or 2 * args.single_fit_half_width / (6 / args.bins) < 5):
        parser.error('Invalid single fit half-width; require at least five bins in the fit window')
    metadata_file = metadata_path(PROJECT)
    metadata = read_metadata(metadata_file)
    print('Run metadata:', metadata_file, flush=True)
    if args.runs and any(int(r) not in metadata or int(metadata[int(r)]['nw']) <= 0 for r in args.runs):
        parser.error('--runs must be registered W>0 runs')
    raw_dir = (args.raw_dir or PROJECT / 'data/root').resolve()
    inventory = input_inventory(PROJECT, metadata, args.reference_run, args.reference_condition,
                                args.runs, args.extract_missing_features, raw_dir)
    print_inventory(inventory)
    if args.inventory_json:
        save_json(args.inventory_json, inventory)
    if args.require_all_runs and inventory['summary']['missing_shower_runs']:
        raise RuntimeError('Requested runs are missing feature inputs; see inventory. '
                           'Use --extract-missing-features if raw waveform ROOTs are available.')
    if args.require_all_runs and inventory['reference']['state'] == 'missing_feature':
        raise RuntimeError('Missing reference feature: ' + inventory['reference']['feature'])
    if args.dry_run:
        print('Availability only; ROOT metadata and cached data will be checked during execution.')
        return
    if inventory['reference']['state'] == 'missing_feature':
        raise RuntimeError('Missing reference feature: ' + inventory['reference']['feature'] +
                           '; provide its correct_charge feature or merged raw waveform ROOT')
    selected = [r['run'] for r in inventory['showers'] if r['state'] != 'missing_feature']
    excluded = inventory['excluded']
    if not selected or (args.runs and set(selected) != set(args.runs)):
        raise RuntimeError('No shower features or missing requested run(s); see inventory')
    required = ['hit_extractor', 'through_event_extractor_jps2026', 'analysis_input_info']
    if args.extract_missing_features:
        required.append('feature_extractor')
    if not args.roots_only:
        required += ['analysis_allrun_extra_data'] + ['analysis_' + k + '_dependence' for k in ['energy', 'tungsten', 'position']]
    missing_binaries = [name for name in required if not (PROJECT / 'bin' / name).is_file()]
    if missing_binaries:
        raise RuntimeError('Build with make -j2 position-analysis; missing binaries: ' + ', '.join(missing_binaries))
    key = fit_key(args.fit_half_width, args.bins, args.label)
    base = aggregate_base(PROJECT)
    fit_dir = base / 'difference' / key
    result = base / ('reference_' + args.reference_condition) / key
    result.mkdir(parents=True, exist_ok=True)
    logs = result / 'logs'
    logs.mkdir(exist_ok=True)
    def execute(name, command, cwd=PROJECT):
        log_path = logs / (name + '.log')
        print('Running:', name, '(log:', str(log_path) + ')', flush=True)
        with log_path.open('w') as log:
            try:
                subprocess.run(list(map(str, command)), cwd=cwd, stdout=log, stderr=subprocess.STDOUT, check=True)
            except subprocess.CalledProcessError as error:
                raise RuntimeError('Command failed; see ' + str(log_path)) from error
    def info(path):
        r = subprocess.run([str(PROJECT / 'bin/analysis_input_info'), str(path)], text=True, capture_output=True, check=True)
        return json.loads(r.stdout)
    def require_metadata(path, expected):
        actual = info(path)
        for k, v in expected.items():
            if actual.get(k) != v:
                raise RuntimeError('Metadata mismatch in {}: {} expected {} got {}'.format(path, k, v, actual.get(k)))
        return actual
    def feature_path(run):
        return PROJECT / 'data/feature' / FEATURE / ('feature_' + run + '.root')
    if args.extract_missing_features:
        for run in [args.reference_run] + selected:
            if not feature_path(run).exists():
                execute('feature_' + run, [PROJECT / 'bin/feature_extractor', raw_dir / ('run_' + run + '.root')], PROJECT / 'bin')
    def prepare(run, pixel):
        feature = feature_path(run)
        require_metadata(feature, dict(run_number=run, feature_condition=FEATURE))
        hit = PROJECT / 'data/hit' / FEATURE / HIT / ('hit_' + run + '.root')
        root = PROJECT / 'data/through_event' / FEATURE / HIT / (STRIP + '-' + pixel) / ('through_event_' + run + '.root')
        if args.fits_only:
            if not root.is_file():
                raise RuntimeError('Missing existing through-event ROOT: ' + str(root))
            hit_info = None
        else:
            if hit.exists():
                if not args.reuse_existing:
                    raise RuntimeError('Existing hit; use --reuse-existing: ' + str(hit))
                execute('check_hit_' + run, [PROJECT / 'bin/analysis_input_info', '--check-hit', feature, hit])
            else:
                execute('hit_' + run, [PROJECT / 'bin/hit_extractor', feature], PROJECT / 'bin')
            hit_info = require_metadata(hit, dict(run_number=run, feature_condition=FEATURE,
                                                tracker_condition='CorrectThresTracker', dut_condition='CorrectThresDut'))
            if root.exists():
                if not args.reuse_existing:
                    raise RuntimeError('Existing through-event; use --reuse-existing: ' + str(root))
                execute('check_root_' + run + '_' + pixel, [PROJECT / 'bin/analysis_input_info', '--check-through', hit, root])
            else:
                command = [PROJECT / 'bin/through_event_extractor_jps2026', hit]
                if pixel == SINGLE:
                    command += ['--pixel-condition', SINGLE]
                execute('root_' + run + '_' + pixel, command)
        root_info = require_metadata(root, dict(run_number=run, feature_condition=FEATURE,
            tracker_condition='CorrectThresTracker', dut_condition='CorrectThresDut',
            strip_reconstruction_condition=STRIP, pixel_reconstruction_condition=pixel, alignment_version='JPS2026'))
        alignment = json.loads(root_info['alignment_constants_mm'])
        if alignment['strip'] != dict(x=-1.07, y=-1.92) or alignment['dut_front'] != dict(x=-1.69, y=-2.66) or alignment['dut_back'] != dict(x=-1.70, y=-2.74):
            raise RuntimeError('Unexpected JPS alignment: ' + str(root))
        return dict(run=run, feature=str(feature), hit=str(hit), root=str(root),
                    hit_rows=hit_info['entries'] if hit_info else None, through_events=root_info['entries'])
    reference = prepare(args.reference_run, args.reference_condition)
    showers = []
    for run in selected:
        showers.append(prepare(run, SHOWER))
        print('ROOT ready:', run, flush=True)
    if args.roots_only:
        save_json(result / 'roots.json', dict(reference=reference, showers=showers, inventory=inventory))
        print('ROOT preparation finished:', result / 'roots.json', flush=True)
        return
    def fitted(source, output, roots, half_width):
        signature = dict(inputs={str(x): sha(x) for x in roots}, metadata_sha256=sha(metadata_file),
                         half_width=half_width, bins=args.bins,
                         engine_sha256=sha(PROJECT / 'bin/analysis_allrun_extra_data'))
        manifest = output / 'complete.json'
        if (output / 'fit_results.csv').exists():
            if not args.reuse_existing or not complete_matches(manifest, signature):
                raise RuntimeError('Existing/unverified fit output; choose a new --label: ' + str(output))
            return
        execute('fit_' + ('single' if len(roots) == 1 and Path(source).is_file() else 'shower'),
                [PROJECT / 'bin/analysis_allrun_extra_data', source, output, '--fit-half-width', half_width, '--bins', args.bins])
        save_complete(manifest, signature)
    ref_key = fit_key(args.single_fit_half_width, args.bins, args.label)
    ref_dir = run_base(PROJECT, args.reference_run, args.reference_condition) / 'difference' / ref_key
    fitted(Path(reference['root']), ref_dir, [Path(reference['root'])], args.single_fit_half_width)
    ref_file = ref_dir / 'fit_results.txt'
    references(ref_file)  # Stop before using a failed reference.
    inputs = fit_dir / '.inputs'
    inputs.mkdir(parents=True, exist_ok=True)
    expected_links = set()
    for item in showers:
        source = Path(item['root'])
        link = inputs / source.name
        expected_links.add(link.name)
        if link.exists():
            if link.resolve() != source.resolve():
                raise RuntimeError('Input link mismatch')
        else:
            link.symlink_to(source)
    if {x.name for x in inputs.iterdir()} != expected_links:
        raise RuntimeError('Input run selection changed; use a new --label')
    fitted(inputs, fit_dir, [Path(x['root']) for x in showers], args.fit_half_width)
    fit_csv = fit_dir / 'fit_results.csv'
    for kind in ['energy', 'tungsten', 'position']:
        output = result / kind
        output.mkdir(exist_ok=True)
        signature = dict(fits_sha256=sha(fit_csv), reference_sha256=sha(ref_file),
                         binary_sha256=sha(PROJECT / 'bin' / ('analysis_' + kind + '_dependence')))
        complete = output / 'complete.json'
        if complete.exists():
            if not args.reuse_existing or not complete_matches(complete, signature):
                raise RuntimeError('Existing dependency output differs; use a new --label')
        else:
            execute(kind, [PROJECT / 'bin' / ('analysis_' + kind + '_dependence'), fit_csv, output, '--reference-fit', ref_file])
            (output / 'execution.log').write_text((logs / (kind + '.log')).read_text())
            save_complete(complete, signature)
    rows, grouped = write_resolution_tables(fit_csv, ref_file, result)
    save_json(result / 'analysis.json', dict(feature_condition=FEATURE, hit_condition=HIT, strip=STRIP,
        shower_condition=SHOWER, reference_condition=args.reference_condition, reference=reference,
        reference_fit=str(ref_file), reference_fit_sha256=sha(ref_file), showers=showers, excluded=excluded,
        input_inventory=inventory, run_metadata=str(metadata_file), run_metadata_sha256=sha(metadata_file),
        fit_half_width_mm=args.fit_half_width, single_fit_half_width_mm=args.single_fit_half_width, histogram_bins=args.bins,
        fit_peak_rule='maximum sum of three adjacent bins',
        fit_at_limit=[r for r in rows if r['fit_at_limit'] == '1'],
        invalid_fits=[r for r in rows if r['fit_status'] != '0' or r['fit_valid'] != '1'],
        positions=sorted({float(r['position']) for r in rows}),
        numerical_plot_validation_passed=True,
        fits_only=args.fits_only,
        reuse_policy=('existing through-event metadata/alignment checked; upstream arrays not recomputed' if args.fits_only else 'pre-existing hits/ROOTs fully recomputed and compared by row/branch plus metadata; fit reuse requires matching input/binary manifests')))
    print('Finished:', result)
    print('Runs:', len(showers), 'fits:', len(rows), 'grouped directions:', len(grouped), flush=True)


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, OSError, ValueError, subprocess.CalledProcessError) as error:
        print('Error:', error, file=sys.stderr)
        sys.exit(1)
