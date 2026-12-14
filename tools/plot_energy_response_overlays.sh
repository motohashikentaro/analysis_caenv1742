#!/usr/bin/env bash
# Select the Python matching ROOT on he06, independently of conda's PATH.
set -euo pipefail
project_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
setup=${CAEN_ROOT_SETUP:-$HOME/bin/setting_shell/root_for_he06.sh}
if [[ -f "$setup" ]]; then
  set +u
  source "$setup"
  set -u
  python_command=${CAEN_ROOT_PYTHON:-/usr/bin/python3}
else
  python_command=${CAEN_ROOT_PYTHON:-python3}
fi
exec "$python_command" "$project_dir/tools/plot_energy_response_overlays.py" "$@"
