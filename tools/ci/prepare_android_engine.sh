#!/usr/bin/env bash
set -euo pipefail

engine=$1
python tools/native/apply_android_port.py "$engine"
python tools/reframed/apply_native_port.py "$engine"
python tools/reframed/apply_renderer_port.py "$engine"
python tools/native/apply_audio_port.py "$engine"
python tools/frontend/apply_frontend_port.py "$engine"
python tools/native/prepare_android_app.py "$engine"
python tools/native/android/apply_dual_screen_probe.py "$engine"
PYTHONPATH=tools/native:tools/reframed:tools/frontend python - "$engine" <<'PY'
from pathlib import Path
import sys

from apply_mobile_frontend import apply

apply(Path(sys.argv[1]))
PY
