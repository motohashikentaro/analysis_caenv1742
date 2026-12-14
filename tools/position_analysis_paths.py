"""Shared, condition-based locations for position analyses (no date-based result roots)."""
from pathlib import Path
import json

FEATURE = 'correct_charge'
HIT = 'CorrectThresTracker-CorrectThresDut'
STRIP = 'Jps2026AlignmentStrip'
SHOWER = 'Shower2HitJps2026Alignment'
SINGLE = 'Seed3x3ChargeJps2026Alignment'


def metadata_path(project):
    """Prefer the Git-managed run table; retain the historical data/ fallback."""
    project = Path(project)
    canonical = project / 'config/run_metadata.csv'
    return canonical if canonical.is_file() else project / 'data/run_metadata.csv'


def aggregate_base(project, feature=FEATURE, hit=HIT, reco=STRIP + '-' + SHOWER):
    return Path(project) / 'result/all_runs/through_event' / feature / hit / reco / 'position_resolution'


def run_base(project, run, pixel=SINGLE, feature=FEATURE, hit=HIT, strip=STRIP):
    return Path(project) / ('result/run_' + run + '/through_event') / feature / hit / (strip + '-' + pixel)


def fit_key(half_width, bins, label=''):
    key = 'core_h' + format(half_width, 'g').replace('.', 'p') + '_b' + str(bins)
    return key + ('_' + label if label else '')


def resolve_result_path(project, path):
    """Resolve paths in historical verification records through the migration manifest."""
    project, path = Path(project), Path(path)
    manifest = project / 'result/position_result_migrations.json'
    if not manifest.exists():
        return path
    mapping = {r['source']: r['target'] for r in json.loads(manifest.read_text())}
    seen = set()
    while not path.exists():
        try:
            key = str(path.relative_to(project))
        except ValueError:
            return path
        if key not in mapping or key in seen:
            return path
        seen.add(key)
        path = project / mapping[key]
    return path
