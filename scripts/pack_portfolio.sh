#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ $# -lt 3 ]]; then
    echo "Usage: $0 ACT1_RUN RECOVERY_RUN HANG_RUN [package_demo.py options]" >&2
    exit 2
fi
npm run build --prefix host/dashboard
demo_runs=(--act1 "$1" --recovery "$2" --hang "$3")
shift 3
.venv/bin/python scripts/package_demo.py "${demo_runs[@]}" "$@"
.venv/bin/python scripts/render_demo.py
.venv/bin/python - <<'PY'
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

out = Path('submission')
names = ('Guardian-Demo.mp4', 'Guardian-Replay.html', 'Guardian-Evidence.zip',
         'Scorecard.md', 'Submission.md')
with ZipFile(out / 'Guardian-Evidence.zip') as evidence:
    if 'Acceptance.md' in evidence.namelist():
        names += ('Acceptance.md',)
with ZipFile(out / 'Guardian-Portfolio.zip', 'w', ZIP_DEFLATED) as archive:
    for name in names:
        archive.write(out / name, name)
    for path in ('README.md', 'LICENSE', 'docs/devpost-checklist.md',
                 'docs/status.md', 'docs/claims.md', 'docs/judges-guide.md'):
        archive.write(path)
with ZipFile(out / 'Guardian-Portfolio.zip') as archive:
    corrupt = archive.testzip()
    if corrupt is not None:
        raise SystemExit(f'Archive verification failed for {corrupt}')
PY
