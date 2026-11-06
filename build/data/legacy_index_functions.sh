#!/usr/bin/env bash
# Relocated original implementation; not yet repaired for new lifecycle paths.

ensure_objaverse_index() {
  local builder="${SCRIPT_DIR}/indexing/build_objaverse_index.py"
  local index="${BUILDS_ROOT}/Databases/ObjaverseSearch/objaverse_index.db"
  if [[ ! -f "$builder" ]]; then
    echo "[setup] ERROR: Objaverse index builder not found: $builder" >&2
    exit 1
  fi
  if [[ -s "$index" ]]; then
    echo "[setup] Reusing existing Objaverse search index: $index ($(du -h "$index" | awk '{print $1}'))"
    return 0
  fi
  echo "[setup] Objaverse search index is missing; building it once for publication."
  "$VENV_PYTHON" -u "$builder"
  if [[ ! -s "$index" ]]; then
    echo "[setup] ERROR: Objaverse index build did not produce: $index" >&2
    exit 1
  fi
  echo "[setup] Objaverse index ready: $index ($(du -h "$index" | awk '{print $1}'))"
}

ensure_pd12m_metadata_checkout() {
  local checkout="${BUILDS_ROOT}/InteractiveFiction/MaintainerTools/PD12M/repo"
  local revision="cc777e23d7ec85bc1fb62f135b2305427917a88c"
  local snapshot="${SCRIPT_DIR}/dlc/huggingface_snapshot_subset.py"
  [[ -f "$snapshot" ]] || { echo "[setup] ERROR: Hugging Face snapshot helper not found: $snapshot" >&2; exit 1; }
  local count
  # A fresh maintainer machine legitimately has no snapshot directory yet.
  # With set -euo pipefail, running find against that missing directory makes
  # this assignment fail before the acquisition branch can create it.
  if [[ -d "$checkout/metadata" ]]; then
    count=$(find "$checkout/metadata" -maxdepth 1 -type f -name 'pd12m.*.parquet' | wc -l | tr -d ' ')
  else
    count=0
  fi
  if [[ "$count" -ge 124 ]]; then
    echo "[setup] Reusing existing PD12M metadata snapshot: $checkout/metadata ($count parquet shards)"
  else
    rm -rf "$checkout/.git"
    echo "[setup] Ensuring pinned PD12M metadata snapshot through the standard Hugging Face acquisition path."
    "$VENV_PYTHON" -u "$snapshot" \
      --repo-id Spawning/PD12M --repo-type dataset --revision "$revision" --local-dir "$checkout" \
      --allow 'metadata/*.parquet' --min-files 124
    count=$(find "$checkout/metadata" -maxdepth 1 -type f -name 'pd12m.*.parquet' | wc -l | tr -d ' ')
  fi
  [[ "$count" -ge 124 ]] || { echo "[setup] ERROR: PD12M snapshot contains only $count metadata parquet files." >&2; exit 1; }
  "$VENV_PYTHON" - "$checkout/metadata" <<'PYCHECK'
from pathlib import Path
import sys
root = Path(sys.argv[1])
files = sorted(root.glob("pd12m.*.parquet"))
bad = []
for path in files:
    with path.open("rb") as handle:
        if handle.read(4) != b"PAR1":
            bad.append(str(path))
if bad:
    raise SystemExit("[setup] ERROR: PD12M snapshot contains non-parquet payload bytes; first file: " + bad[0])
print(f"[setup] PD12M metadata snapshot ready: {root} ({len(files)} parquet shards)")
PYCHECK
}

ensure_mixamo_checkout() {
  local checkout="${BUILDS_ROOT}/InteractiveFiction/MaintainerTools/Mixamo/repo"
  local snapshot="${SCRIPT_DIR}/dlc/huggingface_snapshot_subset.py"
  [[ -f "$snapshot" ]] || { echo "[setup] ERROR: Hugging Face snapshot helper not found: $snapshot" >&2; exit 1; }
  mkdir -p "$checkout"
  local animations characters
  # Missing snapshot directories mean "not acquired yet", not setup failure.
  # Guard find explicitly so pipefail cannot terminate setup before download.
  if [[ -d "$checkout/animation_motion" ]]; then
    animations=$(find "$checkout/animation_motion" -type f -name '*.fbx' | wc -l | tr -d ' ')
  else
    animations=0
  fi
  if [[ -d "$checkout/character_refined_glb" ]]; then
    characters=$(find "$checkout/character_refined_glb" -type f -name '*.glb' | wc -l | tr -d ' ')
  else
    characters=0
  fi
  if [[ "$animations" -ge 2000 && "$characters" -ge 50 \
        && -s "$checkout/characters.csv" \
        && -s "$checkout/animation_motion_frames.json" \
        && -s "$checkout/animation_motion_prompts.json" ]]; then
    echo "[setup] Reusing existing Mixamo snapshot: $animations animations, $characters characters."
  else
    rm -rf "$checkout/.git" 2>/dev/null || true
    echo "[setup] Ensuring Mixamo animation + character snapshot through the standard Hugging Face acquisition path."
    "$VENV_PYTHON" -u "$snapshot" \
      --repo-id Linzhan/Mixamo-Animations-Characters --repo-type dataset \
      --revision 7f134bc734557b1d9516cb476d25ea1f577e45c1 --local-dir "$checkout" \
      --allow 'animation_motion/*.fbx' \
      --allow 'character_refined_glb/*.glb' \
      --allow 'characters.csv' \
      --allow 'animation_motion_frames.json' \
      --allow 'animation_motion_prompts.json' \
      --min-files 2400 --max-workers 3
    animations=$(find "$checkout/animation_motion" -type f -name '*.fbx' | wc -l | tr -d ' ')
    characters=$(find "$checkout/character_refined_glb" -type f -name '*.glb' | wc -l | tr -d ' ')
  fi
  [[ "$animations" -ge 2000 ]] || { echo "[setup] ERROR: Mixamo snapshot has only $animations animations." >&2; exit 1; }
  [[ "$characters" -ge 50 ]] || { echo "[setup] ERROR: Mixamo snapshot has only $characters characters." >&2; exit 1; }
  echo "[setup] Mixamo snapshot ready: $animations animations, $characters characters."
}

ensure_ifplayer_asset_indexes() {
  local pd12m_builder="${SCRIPT_DIR}/indexing/build_pd12m_index.py"
  local pd12m_index="${BUILDS_ROOT}/Databases/PD12MSearch/pd12m_index.db"
  local mixamo_builder="${SCRIPT_DIR}/indexing/build_mixamo_index.py"
  local mixamo_index="${BUILDS_ROOT}/Databases/MixamoSearch/mixamo_index.db"
  [[ -f "$pd12m_builder" ]] || { echo "[setup] ERROR: PD12M search-index builder not found: $pd12m_builder" >&2; exit 1; }
  [[ -f "$mixamo_builder" ]] || { echo "[setup] ERROR: Mixamo search-index builder not found: $mixamo_builder" >&2; exit 1; }
  local pd12m_help
  if ! pd12m_help=$("$VENV_PYTHON" "$pd12m_builder" --help 2>&1); then
    echo "[setup] ERROR: PD12M index builder could not start: $pd12m_builder" >&2
    echo "$pd12m_help" >&2
    exit 1
  fi
  if ! grep -q -- "--metadata-root" <<< "$pd12m_help"; then
    echo "[setup] ERROR: PD12M index builder does not support --metadata-root: $pd12m_builder" >&2
    exit 1
  fi
  if [[ -s "$pd12m_index" ]]; then
    echo "[setup] Reusing completed PD12M image index: $pd12m_index ($(du -h "$pd12m_index" | awk '{print $1}'))"
  else
    if "$VENV_PYTHON" -u "$pd12m_builder" --has-training-source; then
      echo "[setup] PD12M index needs rebuild; using existing Cinter ELLA-PD12M ingestion database (no metadata download)."
    else
      ensure_pd12m_metadata_checkout
      echo "[setup] PD12M index needs rebuild; using pinned local metadata snapshot."
    fi
    "$VENV_PYTHON" -u "$pd12m_builder" --metadata-root "${BUILDS_ROOT}/InteractiveFiction/MaintainerTools/PD12M/repo/metadata"
    "$VENV_PYTHON" -u "$pd12m_builder" --check-ready || { echo "[setup] ERROR: PD12M index build did not produce a complete reusable index: $pd12m_index" >&2; exit 1; }
    echo "[setup] PD12M image index ready: $pd12m_index ($(du -h "$pd12m_index" | awk '{print $1}'))"
  fi
  if [[ -s "$mixamo_index" ]]; then
    echo "[setup] Reusing completed Mixamo animation + character index: $mixamo_index ($(du -h "$mixamo_index" | awk '{print $1}'))"
  else
    ensure_mixamo_checkout
    echo "[setup] Mixamo index needs rebuild; using pinned local snapshot."
    "$VENV_PYTHON" -u "$mixamo_builder" --repo "${BUILDS_ROOT}/InteractiveFiction/MaintainerTools/Mixamo/repo"
    "$VENV_PYTHON" -u "$mixamo_builder" --check-ready || { echo "[setup] ERROR: Mixamo index build did not produce a complete reusable index: $mixamo_index" >&2; exit 1; }
    echo "[setup] Mixamo animation + character index ready: $mixamo_index ($(du -h "$mixamo_index" | awk '{print $1}'))"
  fi
}
