#!/usr/bin/env python3
"""Test output integrity and result migration without ROOT or experimental data."""
import contextlib
import io
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
from run_position_resolution import save_complete, complete_matches
import organize_position_results as migration


def main():
    with tempfile.TemporaryDirectory(prefix='position_pipeline_test_') as tmp:
        root = Path(tmp)
        output = root / 'cache'
        output.mkdir()
        data = output / 'fit_results.csv'
        data.write_text('complete result')
        marker = output / 'complete.json'
        save_complete(marker, {'input': 'original'})
        assert complete_matches(marker, {'input': 'original'})
        assert not complete_matches(marker, {'input': 'changed'})
        data.write_text('changed result')
        assert not complete_matches(marker, {'input': 'original'})
        data.unlink()
        assert not complete_matches(marker, {'input': 'original'})

        raw = root / 'data/raw.root'
        raw.parent.mkdir()
        raw.write_bytes(b'original raw remains untouched')
        etc = root / 'result/etc'
        etc.mkdir(parents=True)
        (etc / 'fit_results.csv').write_text('input_file\n' + str(root / 'data/through_event/correct_threshold/H/R/through_event_05088.root') + '\n')
        (etc / 'run_5088_file_0_single_gaussian.png').write_bytes(b'original plot')
        migration.PROJECT = root
        sys.argv = ['organize_position_results.py', '--apply']
        with contextlib.redirect_stdout(io.StringIO()):
            migration.main()
        target = root / 'result/all_runs/through_event/correct_threshold/H/R/position_resolution/difference/legacy_allrun'
        assert (target / 'fit_results.csv').exists()
        assert (target / 'runs/run_05088/difference.png').read_bytes() == b'original plot'
        assert raw.read_bytes() == b'original raw remains untouched'
        assert not migration.plan(root)
    print('Pipeline cache rejects changed/missing outputs; migration preserves data and is idempotent')


if __name__ == '__main__':
    main()
