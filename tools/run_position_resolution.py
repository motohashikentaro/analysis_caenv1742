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

from position_analysis_paths import FEATURE, HIT, STRIP, SHOWER, SINGLE, aggregate_base, run_base, fit_key

PROJECT = Path(__file__).resolve().parents[1]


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
    parser.add_argument('--reference-run', default='05434-05438')
    parser.add_argument('--reference-condition', choices=[SINGLE, SHOWER], default=SINGLE)
    parser.add_argument('--fit-half-width', type=float, default=0.5)
    parser.add_argument('--bins', type=int, default=120)
    parser.add_argument('--label', default='', help='Optional new output revision, e.g. review2')
    parser.add_argument('--runs', nargs='+', help='Optional subset of shower run numbers; default: all registered W>0 features')
    args = parser.parse_args()
    if args.label and not re.fullmatch(r'[A-Za-z0-9_]+', args.label):
        parser.error('Label must contain only letters, digits and underscores')
    key = fit_key(args.fit_half_width, args.bins, args.label)
    base = aggregate_base(PROJECT)
    fit_dir = base / 'difference' / key
    result = base / ('reference_' + args.reference_condition) / key
    result.mkdir(parents=True, exist_ok=True)
    logs = result / 'logs'
    logs.mkdir(exist_ok=True)
    metadata_file = PROJECT / 'data/run_metadata.csv'
    metadata = {int(r['run_number']): r for r in csv.DictReader(metadata_file.open())}
    def execute(name, command, cwd=PROJECT):
        with (logs / (name + '.log')).open('w') as log:
            subprocess.run(list(map(str, command)), cwd=cwd, stdout=log, stderr=subprocess.STDOUT, check=True)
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
        for raw in sorted((PROJECT / 'data/root').glob('run_*.root')):
            run = raw.stem[4:]
            if (run == args.reference_run or (run.isdecimal() and int(run) in metadata)) and not feature_path(run).exists():
                execute('feature_' + run, [PROJECT / 'bin/feature_extractor', raw], PROJECT / 'bin')
    if not feature_path(args.reference_run).exists():
        raise RuntimeError('Missing reference feature: ' + str(feature_path(args.reference_run)))
    selected, excluded = [], []
    for f in sorted((PROJECT / 'data/feature' / FEATURE).glob('feature_*.root')):
        run = f.stem[8:]
        if not run.isdecimal() or int(run) not in metadata:
            excluded.append(dict(file=str(f), reason='combined run or missing metadata'))
        elif int(metadata[int(run)]['nw']) <= 0:
            excluded.append(dict(file=str(f), reason='single reference'))
        elif args.runs and run not in args.runs:
            excluded.append(dict(file=str(f), reason='not requested'))
        else:
            selected.append(run)
    if not selected or (args.runs and set(selected) != set(args.runs)):
        raise RuntimeError('No shower features or missing requested run(s)')
    def prepare(run, pixel):
        feature = feature_path(run)
        require_metadata(feature, dict(run_number=run, feature_condition=FEATURE))
        hit = PROJECT / 'data/hit' / FEATURE / HIT / ('hit_' + run + '.root')
        if hit.exists():
            if not args.reuse_existing:
                raise RuntimeError('Existing hit; use --reuse-existing: ' + str(hit))
            execute('check_hit_' + run, [PROJECT / 'bin/analysis_input_info', '--check-hit', feature, hit])
        else:
            execute('hit_' + run, [PROJECT / 'bin/hit_extractor', feature], PROJECT / 'bin')
        hit_info = require_metadata(hit, dict(run_number=run, feature_condition=FEATURE,
                                            tracker_condition='CorrectThresTracker', dut_condition='CorrectThresDut'))
        root = PROJECT / 'data/through_event' / FEATURE / HIT / (STRIP + '-' + pixel) / ('through_event_' + run + '.root')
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
                    hit_rows=hit_info['entries'], through_events=root_info['entries'])
    reference = prepare(args.reference_run, args.reference_condition)
    showers = []
    for run in selected:
        showers.append(prepare(run, SHOWER))
        print('ROOT ready:', run, flush=True)
    def fitted(source, output, roots):
        signature = dict(inputs={str(x): sha(x) for x in roots}, metadata_sha256=sha(metadata_file),
                         half_width=args.fit_half_width, bins=args.bins,
                         engine_sha256=sha(PROJECT / 'bin/analysis_allrun_extra_data'))
        manifest = output / 'complete.json'
        if (output / 'fit_results.csv').exists():
            if not args.reuse_existing or not complete_matches(manifest, signature):
                raise RuntimeError('Existing/unverified fit output; choose a new --label: ' + str(output))
            return
        execute('fit_' + ('single' if len(roots) == 1 and Path(source).is_file() else 'shower'),
                [PROJECT / 'bin/analysis_allrun_extra_data', source, output, '--fit-half-width', args.fit_half_width, '--bins', args.bins])
        save_complete(manifest, signature)
    ref_dir = run_base(PROJECT, args.reference_run, args.reference_condition) / 'difference' / key
    fitted(Path(reference['root']), ref_dir, [Path(reference['root'])])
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
    fitted(inputs, fit_dir, [Path(x['root']) for x in showers])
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
        fit_half_width_mm=args.fit_half_width, histogram_bins=args.bins,
        fit_peak_rule='maximum sum of three adjacent bins',
        fit_at_limit=[r for r in rows if r['fit_at_limit'] == '1'],
        invalid_fits=[r for r in rows if r['fit_status'] != '0' or r['fit_valid'] != '1'],
        positions=sorted({float(r['position']) for r in rows}),
        numerical_plot_validation_passed=True,
        reuse_policy='pre-existing hits/ROOTs fully recomputed and compared by row/branch plus metadata; fit reuse requires matching input/binary manifests'))
    print('Finished:', result)
    print('Runs:', len(showers), 'fits:', len(rows), 'grouped directions:', len(grouped), flush=True)


if __name__ == '__main__':
    main()
