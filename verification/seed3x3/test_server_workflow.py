#!/usr/bin/env python3
"""Check Git-managed metadata and missing-run accounting without ROOT."""
import contextlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest import mock

PROJECT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PROJECT / 'tools'))
import run_position_resolution as pipeline
from position_analysis_paths import FEATURE, HIT, STRIP, SHOWER, SINGLE, metadata_path


def main():
    with tempfile.TemporaryDirectory(prefix='position_server_test_') as tmp:
        root = Path(tmp)
        project = root / 'project'
        data = project / 'data'
        data.mkdir(parents=True)
        metadata = data / 'run_metadata.csv'
        metadata.write_text('run_number,energy,nw,position\n5088,2,2,-1\n5089,2,2,-3\n5090,2,2,1\n5434,2,0,-1\n')
        assert metadata_path(project) == metadata
        config = project / 'config/run_metadata.csv'
        config.parent.mkdir()
        config.write_bytes(metadata.read_bytes())
        metadata.write_text('run_number,energy,nw,position\n9999,5,6,7\n')
        assert metadata_path(project) == config
        metadata = config
        features = data / 'feature' / FEATURE
        features.mkdir(parents=True)
        for run in ['05088', '05434-05438', '09999', '05088-05089']:
            (features / ('feature_' + run + '.root')).touch()
        raw_dir = root / 'external_raw'
        raw_dir.mkdir()
        (raw_dir / 'run_05089.root').touch()
        # Downstream ROOTs alone cannot substitute for feature validation.
        through = data / 'through_event' / FEATURE / HIT / (STRIP + '-' + SHOWER)
        through.mkdir(parents=True)
        (through / 'through_event_05090.root').touch()
        table = pipeline.read_metadata(metadata)
        inventory = pipeline.input_inventory(project, table, '05434-05438', SINGLE, raw_dir=raw_dir)
        assert inventory['summary'] == dict(registered_shower_runs=3, requested_shower_runs=3,
                                             available_shower_runs=1, missing_shower_runs=2, available_positions=[-1.0])
        assert inventory['showers'][2]['root_exists'] and inventory['showers'][2]['state'] == 'missing_feature'
        assert len(inventory['excluded']) == 3
        expanded = pipeline.input_inventory(project, table, '05434-05438', SINGLE,
                                             extract_missing=True, raw_dir=raw_dir)
        assert expanded['summary']['available_shower_runs'] == 2
        assert expanded['summary']['available_positions'] == [-3.0, -1.0]
        assert expanded['showers'][1]['state'] == 'extract_feature'
        report = root / 'inventory.json'
        # A dry run needs no bin/, ROOT libraries or real ROOT content.
        argv = ['run_position_resolution.py', '--dry-run', '--extract-missing-features',
                '--raw-dir', str(raw_dir), '--inventory-json', str(report), '--runs', '5089', '--require-all-runs']
        with mock.patch.object(pipeline, 'PROJECT', project), mock.patch.object(sys, 'argv', argv):
            with contextlib.redirect_stdout(io.StringIO()):
                pipeline.main()
        actual = json.loads(report.read_text())
        assert [r['run'] for r in actual['showers']] == ['05089']
        assert actual['summary']['available_positions'] == [-3.0]
        assert not (project / 'result').exists()
        assert not (project / 'bin').exists()
        (features / 'feature_05434-05438.root').unlink()
        with mock.patch.object(pipeline, 'PROJECT', project), mock.patch.object(sys, 'argv', argv):
            with contextlib.redirect_stdout(io.StringIO()):
                try:
                    pipeline.main()
                except RuntimeError as error:
                    assert 'Missing reference feature' in str(error)
                else:
                    raise AssertionError('Strict dry run accepted a missing reference')
        (features / 'feature_05434-05438.root').touch()
        argv = ['run_position_resolution.py', '--require-all-runs']
        with mock.patch.object(pipeline, 'PROJECT', project), mock.patch.object(sys, 'argv', argv):
            with contextlib.redirect_stdout(io.StringIO()):
                try:
                    pipeline.main()
                except RuntimeError as error:
                    assert 'missing feature inputs' in str(error)
                else:
                    raise AssertionError('Incomplete input must stop before generating any output')
        assert not (project / 'result').exists()
        metadata.write_text(metadata.read_text() + '5088,2,2,0\n')
        try:
            pipeline.read_metadata(metadata)
        except RuntimeError as error:
            assert 'Duplicate run' in str(error)
        else:
            raise AssertionError('Ambiguous run metadata accepted')

        metadata.unlink()
        assert metadata_path(project) == data / 'run_metadata.csv'
        # Inspect a fresh build without requiring ROOT or installed JSON headers.
        build_args = ['make', '--no-print-directory', '-Bn', 'ROOT_CFLAGS=', 'ROOT_LIBS=',
                      'BIN_DIR=' + str(root / 'bin'), 'BUILD_DIR=' + str(root / 'build')]
        plan = subprocess.check_output(build_args + ['position-analysis'], cwd=PROJECT, text=True)
        assert 'correlation_analyzer.cpp' not in plan and 'correlation_analyzer.o' not in plan
        assert 'app/through_event_extractor_jps2026.cpp' in plan
        assert 'app/analysis_position_dependence.cpp' in plan
        # Summary applications retain their own full dependency set.
        summary = subprocess.check_output(build_args + [str(root / 'bin/correlation_summary')], cwd=PROJECT, text=True)
        assert 'src/correlation_analyzer.cpp' in summary
    print('Server workflow: metadata, input coverage and ROOT-free dry run passed; position build excludes correlation/JSON dependencies')


if __name__ == '__main__':
    main()
