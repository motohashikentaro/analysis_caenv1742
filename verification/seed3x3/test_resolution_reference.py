#!/usr/bin/env python3
"""Exercise the three production apps with external and legacy references."""
import csv
import math
from pathlib import Path
import re
import subprocess
import tempfile

PROJECT = Path(__file__).resolve().parents[2]
DIRECTIONS = ['front_x', 'back_x', 'front_y', 'back_y']
LEGACY = dict(zip(DIRECTIONS, [(0.385919, 0.030263), (0.354746, 0.025924),
                              (0.375240, 0.029639), (0.283033, 0.012860)]))


def reference_text(sigma=0.3, error=0.02):
    return 'Run_number = 05434-05438\n' + ''.join(
        f'[{d}]\nSigma_single = {sigma} +/- {error} mm\nFit_status = 0\nFit_valid = true\n'
        for d in DIRECTIONS)


def main():
    with tempfile.TemporaryDirectory(prefix='caenv1742_reference_test_') as temp:
        root = Path(temp)
        source = root / 'fits.csv'
        with source.open('w') as f:
            w = csv.writer(f)
            w.writerow(['run_number', 'energy', 'nw', 'position', 'side', 'axis', 'sigma_mm', 'sigma_err_mm', 'fit_status', 'fit_valid'])
            for d in DIRECTIONS:
                side, axis = d.split('_')
                # Two same-condition runs must combine variances before subtracting the common reference.
                for run, sigma, error in [(5088, 0.8, 0.04), (5089, 1.0, 0.05)]:
                    w.writerow([run, 2, 2, -1, side, axis, sigma, error, 0, 1])
                # Negative variance difference must be skipped, not replaced by zero.
                w.writerow([5265, 5, 6, -1, side, axis, 0.2, 0.01, 0, 1])
        ref = root / 'reference.txt'
        ref.write_text(reference_text())
        variance_errors = [2 * 0.8 * 0.04, 2 * 1.0 * 0.05]
        weights = [1 / x**2 for x in variance_errors]
        mean = sum(w * q for w, q in zip(weights, [0.8**2, 1.0**2])) / sum(weights)
        mean_error = math.sqrt(1 / sum(weights))
        for app in ['energy', 'tungsten', 'position']:
            binary = PROJECT / 'bin' / f'analysis_{app}_dependence'
            def run(tag, extra):
                return subprocess.run([str(binary), str(source), str(root / f'{app}_{tag}'), *extra],
                                      text=True, capture_output=True)
            r = run('external', ['--reference-fit', str(ref)])
            assert r.returncode == 0, r.stderr
            matches = re.findall(r'^(front_x|back_x|front_y|back_y),.*sigma_diff=([\deE+.-]+) \+/- ([\deE+.-]+)', r.stdout, re.M)
            assert len(matches) == 4, r.stdout
            expected = math.sqrt(mean - 0.3**2)
            err = math.hypot(mean_error, 2 * 0.3 * 0.02) / (2 * expected)
            for _, value, error in matches:
                assert math.isclose(float(value), expected, rel_tol=1e-12)
                assert math.isclose(float(error), err, rel_tol=1e-12)
            assert r.stderr.count('Non-positive mean variance difference') == 4
            used = list(csv.DictReader((root / f'{app}_external/reference_used.csv').open()))
            assert len(used) == 4 and all(float(x['sigma_mm']) == 0.3 for x in used)
            r = run('legacy', [])
            assert r.returncode == 0, r.stderr
            matches = re.findall(r'^(front_x|back_x|front_y|back_y),.*sigma_diff=([\deE+.-]+)', r.stdout, re.M)
            assert len(matches) == 4
            for direction, value in matches:
                assert math.isclose(float(value), math.sqrt(mean - LEGACY[direction][0]**2), rel_tol=2e-6)
            for tag, text in [('missing', reference_text().replace('[back_y]', '[unknown]')),
                              ('failed', reference_text().replace('Fit_status = 0', 'Fit_status = 4', 1)),
                              ('negative', reference_text(error=-0.02)),
                              ('duplicate', reference_text() + '[front_x]\n')]:
                bad = root / f'{tag}.txt'
                bad.write_text(text)
                r = run(tag, ['--reference-fit', str(bad)])
                assert r.returncode != 0, (app, tag)
        # Server data can contain other positions: only the position app should include them.
        extended = root / 'extended.csv'
        extended.write_text(source.read_text())
        with extended.open('a') as f:
            writer = csv.writer(f)
            for direction in DIRECTIONS:
                side, axis = direction.split('_')
                writer.writerow([5298, 2, 6, 0, side, axis, 0.9, 0.04, 0, 1])
        for app in ['energy', 'tungsten', 'position']:
            binary = PROJECT / 'bin' / f'analysis_{app}_dependence'
            r = subprocess.run([str(binary), str(extended), str(root / ('extended_' + app)), '--reference-fit', str(ref)],
                               text=True, capture_output=True)
            assert r.returncode == 0, r.stderr
            lines = [line for line in r.stdout.splitlines() if 'sigma_diff=' in line]
            assert len(lines) == (8 if app == 'position' else 4)
            if app == 'position':
                assert sum(', position=0,' in line for line in lines) == 4
            # Default output follows the same layout as the pipeline.
            canonical = root / ('canonical_' + app) / 'difference/core_test/fit_results.csv'
            canonical.parent.mkdir(parents=True)
            canonical.write_text(source.read_text())
            named_reference = root / 'named_reference.txt'
            named_reference.write_text('Pixel_condition = TestReference\n' + reference_text())
            r = subprocess.run([str(binary), str(canonical), '--reference-fit', str(named_reference)],
                               text=True, capture_output=True)
            assert r.returncode == 0, r.stderr
            assert (root / ('canonical_' + app) / 'reference_TestReference/core_test' / app / 'reference_used.csv').exists()
    print('All three apps: external reference, variance aggregation/error, nonpositive subtraction, legacy constants and invalid references passed')


if __name__ == '__main__':
    main()
