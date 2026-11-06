import argparse
import html
import importlib.util
import json
import mimetypes
import os
import re
import shutil
import sqlite3
import subprocess
import sys
import threading
import time
import urllib.parse
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import sys

# Standalone index browsing uses lightweight shared workspace path resolution.
CINTERFORGE_SOURCE_ROOT = Path(__file__).resolve().parents[4]
SERVER_ROOT = CINTERFORGE_SOURCE_ROOT / "CinterForgeServer"
if str(SERVER_ROOT) not in sys.path:
    sys.path.insert(0, str(SERVER_ROOT))
from cf.io.CinterIO import cinterforgeDatabasesRootPath


# ---------------------------------------------------------------------------
# Dependency bootstrap
# ---------------------------------------------------------------------------

def ensure_objaverse_installed():
    if importlib.util.find_spec("objaverse") is not None:
        return

    print("Objaverse package not found.")
    print("Installing Objaverse automatically...")
    subprocess.check_call([
        sys.executable,
        "-m",
        "pip",
        "install",
        "objaverse",
    ])
    print("Objaverse installation complete.")


ensure_objaverse_installed()

import objaverse


# ---------------------------------------------------------------------------
# Paths / globals
# ---------------------------------------------------------------------------

BASE_DIR = Path(__file__).resolve().parent
def find_cinterforge_root():
    for candidate in Path(__file__).resolve().parents:
        if candidate.name.lower() == "cinterforge":
            return candidate

    raise RuntimeError(
        "Could not find the CinterForge repository root from this script path."
    )


CINTERFORGE_ROOT = find_cinterforge_root()

OUTPUT_DIR = cinterforgeDatabasesRootPath(CINTERFORGE_ROOT) / "ObjaverseSearch"
OUTPUT_DIR.mkdir(parents=True, exist_ok=True)

DB_PATH = OUTPUT_DIR / "objaverse_index.db"
DOWNLOADS_DIR = OUTPUT_DIR

TASK_LOCK = threading.RLock()
TASKS = {}
MODEL_CACHE = {}


# ---------------------------------------------------------------------------
# Database helpers
# ---------------------------------------------------------------------------

def safe_filename(text: str) -> str:
    text = re.sub(r"[^A-Za-z0-9._-]+", "_", (text or "").strip())
    return text[:90] or "asset"


def fts_query(text: str) -> str:
    words = re.findall(r"[A-Za-z0-9_]+", text.lower())
    if not words:
        return ""
    return " OR ".join(f'"{w}"' for w in words)


def fmt_int(value):
    if value is None:
        return "â€”"
    try:
        return f"{int(value):,}"
    except Exception:
        return html.escape(str(value))


def db_connect():
    con = sqlite3.connect(DB_PATH)
    con.row_factory = sqlite3.Row
    return con


def fetch_results(query: str, limit: int):
    fq = fts_query(query)
    if not fq:
        return []

    con = db_connect()
    rows = con.execute(
        """
        SELECT
            a.uid,
            a.name,
            a.description,
            a.tags,
            a.categories,
            a.license,
            a.creator,
            a.viewer_url,
            a.source_uri,
            a.thumbnail_url,
            a.face_count,
            a.vertex_count,
            a.animation_count,
            a.like_count,
            a.view_count,
            a.raw_json,
            bm25(assets_fts) AS rank
        FROM assets_fts
        JOIN assets a ON a.uid = assets_fts.uid
        WHERE assets_fts MATCH ?
          AND a.commercial_ok = 1
        ORDER BY rank ASC,
                 COALESCE(a.like_count, 0) DESC,
                 COALESCE(a.view_count, 0) DESC
        LIMIT ?
        """,
        (fq, limit),
    ).fetchall()

    con.close()
    return rows


def get_asset(uid: str):
    con = db_connect()
    row = con.execute(
        """
        SELECT
            uid,
            name,
            license,
            creator,
            viewer_url,
            source_uri,
            raw_json
        FROM assets
        WHERE uid = ?
        """,
        (uid,),
    ).fetchone()
    con.close()
    return row


# ---------------------------------------------------------------------------
# Metadata / license helpers
# ---------------------------------------------------------------------------

def decode_raw_json(asset):
    try:
        value = json.loads(asset["raw_json"] or "{}")
        return value if isinstance(value, dict) else {}
    except Exception:
        return {}


def license_slug(asset, raw):
    lic = raw.get("license")

    if isinstance(lic, dict):
        value = lic.get("slug") or lic.get("label") or ""
    else:
        value = lic or asset["license"] or ""

    value = str(value).strip().lower()

    # Normalize common values.
    if value in {"cc attribution", "creative commons attribution", "cc-by", "cc by"}:
        return "by"
    if value in {"public domain", "creative commons zero", "cc-0"}:
        return "cc0"

    return value


def validate_asset_for_download(asset):
    if not asset:
        return False, "Asset not found."

    raw = decode_raw_json(asset)
    slug = license_slug(asset, raw)

    if slug not in {"by", "cc0"}:
        return False, f"License is not in the strict allow-list: {slug or 'unknown'}"

    if raw.get("isDownloadable") is False:
        return False, "Metadata says this model is not downloadable."

    if raw.get("isProtected") is True:
        return False, "Metadata says this model is protected."

    return True, ""


# ---------------------------------------------------------------------------
# Download / preview task manager
# ---------------------------------------------------------------------------

def new_task_state(uid):
    return {
        "uid": uid,
        "stage": "idle",
        "message": "Idle",
        "error": "",
        "started_at": None,
        "updated_at": time.time(),
        "elapsed_seconds": 0.0,
        "permanent_requested": False,
        "cached_path": "",
        "saved_path": "",
        "size_bytes": 0,
        "complete": False,
        "model_ready": False,
    }


def get_task(uid):
    with TASK_LOCK:
        state = TASKS.get(uid)
        if state is None:
            state = new_task_state(uid)
            TASKS[uid] = state

        state["updated_at"] = time.time()
        if state.get("started_at"):
            state["elapsed_seconds"] = max(
                0.0,
                time.time() - float(state["started_at"])
            )
        return dict(state)


def update_task(uid, **changes):
    with TASK_LOCK:
        state = TASKS.setdefault(uid, new_task_state(uid))
        state.update(changes)
        state["updated_at"] = time.time()

        if state.get("started_at"):
            state["elapsed_seconds"] = max(
                0.0,
                time.time() - float(state["started_at"])
            )

        return dict(state)


def find_cached_model(uid):
    path = MODEL_CACHE.get(uid)
    if path:
        p = Path(path)
        if p.exists():
            return p

    state = TASKS.get(uid)
    if state:
        cached = state.get("cached_path")
        if cached and Path(cached).exists():
            MODEL_CACHE[uid] = cached
            return Path(cached)

    return None


def write_selection_files(asset, raw, uid, query, src_path):
    slug = license_slug(asset, raw)

    asset_dir_name = f"{safe_filename(asset['name'] or 'asset')}_{uid[:8]}"
    asset_dir = DOWNLOADS_DIR / asset_dir_name
    asset_dir.mkdir(parents=True, exist_ok=True)

    extension = src_path.suffix or ".glb"
    dest_model_path = asset_dir / f"{safe_filename(asset['name'] or 'model')}{extension}"

    if not dest_model_path.exists() or dest_model_path.stat().st_size != src_path.stat().st_size:
        shutil.copy2(src_path, dest_model_path)

    metadata_path = asset_dir / "metadata.json"
    metadata_path.write_text(
        json.dumps(raw, indent=2, ensure_ascii=False),
        encoding="utf-8",
    )

    license_info = raw.get("license") if isinstance(raw.get("license"), dict) else {}

    info_lines = [
        f"Name: {asset['name'] or '(unnamed)'}",
        f"UID: {uid}",
        f"Creator: {asset['creator'] or 'Unknown'}",
        f"License slug: {slug or 'unknown'}",
        f"License name: {license_info.get('fullName') or license_info.get('label') or ''}",
        f"License requirements: {license_info.get('requirements') or ''}",
        f"License URL: {license_info.get('url') or ''}",
        f"Search query: {query}",
        f"Viewer URL: {asset['viewer_url'] or ''}",
        f"Source URI: {asset['source_uri'] or ''}",
        f"Saved model: {dest_model_path}",
    ]

    (asset_dir / "selection_info.txt").write_text(
        "\n".join(info_lines),
        encoding="utf-8",
    )

    return dest_model_path


def task_worker(uid, query):
    try:
        asset = get_asset(uid)
        ok, reason = validate_asset_for_download(asset)
        if not ok:
            update_task(
                uid,
                stage="error",
                message=reason,
                error=reason,
                complete=True,
            )
            print(f"[{uid}] ERROR: {reason}")
            return

        raw = decode_raw_json(asset)

        cached_path = find_cached_model(uid)

        if cached_path is None:
            update_task(
                uid,
                stage="downloading",
                message="Downloading model from Objaverse...",
                error="",
                complete=False,
                model_ready=False,
            )

            print(f"[{uid}] Downloading from Objaverse...")
            print(f"[{uid}] The Objaverse package may also show its own object progress below.")

            result = objaverse.load_objects(
                uids=[uid],
                download_processes=1,
            )

            returned = result.get(uid)
            if not returned:
                raise RuntimeError(
                    "Objaverse did not return a local model path for this UID."
                )

            cached_path = Path(returned)

            if not cached_path.exists():
                raise RuntimeError(
                    f"Objaverse returned a path that does not exist: {cached_path}"
                )

            MODEL_CACHE[uid] = str(cached_path)

        size_bytes = cached_path.stat().st_size

        update_task(
            uid,
            cached_path=str(cached_path),
            size_bytes=size_bytes,
            model_ready=True,
            stage="preview_ready",
            message=f"3D model ready ({size_bytes / 1024 / 1024:.1f} MB)",
        )

        # Re-check the flag because the user may have pressed Download while
        # the preview was still loading.
        with TASK_LOCK:
            permanent = bool(TASKS[uid].get("permanent_requested"))

        saved_path = ""
        if permanent:
            update_task(
                uid,
                stage="saving",
                message="Model downloaded. Saving selected copy + metadata...",
            )

            saved = write_selection_files(
                asset=asset,
                raw=raw,
                uid=uid,
                query=query,
                src_path=cached_path,
            )
            saved_path = str(saved)

            update_task(
                uid,
                saved_path=saved_path,
                stage="downloaded",
                message=f"Download complete â€” {size_bytes / 1024 / 1024:.1f} MB",
                complete=True,
                model_ready=True,
            )

            print(f"[{uid}] COMPLETE")
            print(f"[{uid}] Size: {size_bytes / 1024 / 1024:.1f} MB")
            print(f"[{uid}] Saved: {saved_path}")
        else:
            update_task(
                uid,
                stage="preview_ready",
                message=f"Interactive 3D preview ready â€” {size_bytes / 1024 / 1024:.1f} MB",
                complete=True,
                model_ready=True,
            )

            print(f"[{uid}] Preview ready ({size_bytes / 1024 / 1024:.1f} MB)")

    except Exception as exc:
        message = f"{type(exc).__name__}: {exc}"
        update_task(
            uid,
            stage="error",
            message=message,
            error=message,
            complete=True,
        )
        print(f"[{uid}] ERROR: {message}")


def start_task(uid, query, permanent):
    asset = get_asset(uid)
    ok, reason = validate_asset_for_download(asset)

    if not ok:
        return update_task(
            uid,
            stage="error",
            message=reason,
            error=reason,
            complete=True,
        )

    with TASK_LOCK:
        state = TASKS.setdefault(uid, new_task_state(uid))

        if permanent:
            state["permanent_requested"] = True

        cached_path = find_cached_model(uid)

        # If already cached and the user just asked for preview, there is
        # nothing else to do.
        if cached_path and not permanent:
            size_bytes = cached_path.stat().st_size
            state.update({
                "cached_path": str(cached_path),
                "size_bytes": size_bytes,
                "model_ready": True,
                "complete": True,
                "stage": "preview_ready",
                "message": f"Interactive 3D preview ready â€” {size_bytes / 1024 / 1024:.1f} MB",
                "updated_at": time.time(),
            })
            return dict(state)

        # Already permanently saved.
        if permanent and state.get("saved_path") and Path(state["saved_path"]).exists():
            state.update({
                "complete": True,
                "model_ready": True,
                "stage": "downloaded",
                "message": "Already downloaded.",
                "updated_at": time.time(),
            })
            return dict(state)

        # A worker is already running.
        if state.get("stage") in {"starting", "downloading", "saving"}:
            state["updated_at"] = time.time()
            return dict(state)

        state.update({
            "stage": "starting",
            "message": "Starting...",
            "error": "",
            "complete": False,
            "started_at": time.time(),
            "updated_at": time.time(),
        })

        thread = threading.Thread(
            target=task_worker,
            args=(uid, query),
            daemon=True,
            name=f"objaverse-{uid[:8]}",
        )
        thread.start()

        return dict(state)


# ---------------------------------------------------------------------------
# HTML
# ---------------------------------------------------------------------------

def build_page(query: str, rows):
    cards = []

    for i, r in enumerate(rows, start=1):
        raw = {}
        try:
            raw = json.loads(r["raw_json"] or "{}")
        except Exception:
            raw = {}

        lic = raw.get("license") if isinstance(raw.get("license"), dict) else {}
        license_name = (
            lic.get("slug")
            or r["license"]
            or "unknown"
        )
        license_name = str(license_name).upper()

        is_downloadable = raw.get("isDownloadable")
        is_protected = raw.get("isProtected")
        texture_count = raw.get("textureCount")
        material_count = raw.get("materialCount")
        download_count = raw.get("downloadCount")

        name = html.escape(r["name"] or "(unnamed)")
        uid_raw = r["uid"] or ""
        uid = html.escape(uid_raw)
        creator = html.escape(r["creator"] or "Unknown")
        description = html.escape(r["description"] or "")
        tags = html.escape(r["tags"] or "")
        categories = html.escape(r["categories"] or "")
        viewer_url = html.escape(r["viewer_url"] or "")
        source_uri = html.escape(r["source_uri"] or "")
        thumb = html.escape(r["thumbnail_url"] or "")

        image_html = (
            f'<img class="poster" loading="lazy" src="{thumb}" alt="{name}">'
            if thumb
            else '<div class="placeholder poster">No thumbnail</div>'
        )

        disabled = is_downloadable is False or is_protected is True

        cards.append(f"""
        <article class="card"
                 data-uid="{uid}"
                 data-name="{name}"
                 data-search="{html.escape(((r['name'] or '') + ' ' + (r['creator'] or '') + ' ' + (r['tags'] or '') + ' ' + (r['categories'] or '')).lower())}">
          <div class="viewer-shell">
            {image_html}
            <canvas class="model-canvas" aria-label="Interactive 3D preview for {name}"></canvas>

            <div class="rank">#{i}</div>

            <button type="button"
                    class="load-3d-btn"
                    {"disabled" if disabled else ""}>
              {"3D unavailable" if disabled else "Load interactive 3D"}
            </button>

            <div class="viewer-hint">Drag to rotate Â· wheel to zoom</div>
          </div>

          <div class="body">
            <div class="title-row">
              <h2>{name}</h2>
              <span class="license">{html.escape(license_name)}</span>
            </div>

            <div class="meta-grid">
              <div><span>Creator</span><strong>{creator}</strong></div>
              <div><span>Faces</span><strong>{fmt_int(r["face_count"])}</strong></div>
              <div><span>Vertices</span><strong>{fmt_int(r["vertex_count"])}</strong></div>
              <div><span>Animations</span><strong>{fmt_int(r["animation_count"])}</strong></div>
              <div><span>Textures</span><strong>{fmt_int(texture_count)}</strong></div>
              <div><span>Materials</span><strong>{fmt_int(material_count)}</strong></div>
              <div><span>Likes</span><strong>{fmt_int(r["like_count"])}</strong></div>
              <div><span>Views</span><strong>{fmt_int(r["view_count"])}</strong></div>
              <div><span>Downloads</span><strong>{fmt_int(download_count)}</strong></div>
            </div>

            <details>
              <summary>Metadata</summary>
              <p>
                <b>UID:</b>
                <code>{uid}</code>
                <button type="button" class="copy-btn" data-copy="{uid}">Copy UID</button>
              </p>
              <p><b>Downloadable:</b> {"Yes" if is_downloadable is not False else "No"}</p>
              <p><b>Protected:</b> {"Yes" if is_protected else "No"}</p>
              {f"<p><b>License:</b> {html.escape(str(lic.get('fullName') or ''))}</p>" if lic.get("fullName") else ""}
              {f"<p><b>Requirements:</b> {html.escape(str(lic.get('requirements') or ''))}</p>" if lic.get("requirements") else ""}
              {f"<p><b>Description:</b> {description}</p>" if description else ""}
              {f"<p><b>Tags:</b> {tags}</p>" if tags else ""}
              {f"<p><b>Categories:</b> {categories}</p>" if categories else ""}
            </details>

            <div class="button-row">
              {f'<a class="btn" href="{viewer_url}" target="_blank" rel="noopener">Open source page</a>' if viewer_url else ''}
              {f'<a class="btn" href="{source_uri}" target="_blank" rel="noopener">Source URI</a>' if source_uri else ''}
              <button type="button"
                      class="btn btn-download"
                      {"disabled" if disabled else ""}>
                {"Not downloadable" if disabled else "Download model"}
              </button>
            </div>

            <div class="progress-box" aria-live="polite">
              <div class="progress-track">
                <div class="progress-fill"></div>
              </div>
              <div class="progress-text">Ready</div>
              <div class="saved-path"></div>
            </div>
          </div>
        </article>
        """)

    query_escaped = html.escape(query)

    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Objaverse Search â€” {query_escaped}</title>

<script src="https://cdn.babylonjs.com/babylon.js"></script>
<script src="https://cdn.babylonjs.com/loaders/babylonjs.loaders.min.js"></script>

<style>
  :root {{
    color-scheme: dark;
    font-family: Inter, Segoe UI, Arial, sans-serif;
  }}

  * {{
    box-sizing: border-box;
  }}

  body {{
    margin: 0;
    background: #111317;
    color: #f2f4f7;
  }}

  header {{
    position: sticky;
    top: 0;
    z-index: 20;
    padding: 14px 18px;
    background: rgba(17,19,23,.97);
    border-bottom: 1px solid #2b3038;
    backdrop-filter: blur(10px);
  }}

  header h1 {{
    margin: 0 0 8px;
    font-size: 20px;
  }}

  .sub {{
    color: #aeb6c2;
    font-size: 13px;
    margin-bottom: 10px;
  }}

  .search-row {{
    display: grid;
    grid-template-columns: minmax(180px, 1fr) auto;
    gap: 8px;
  }}

  .search-row input {{
    width: 100%;
    padding: 10px 12px;
    border: 1px solid #343b46;
    border-radius: 8px;
    background: #1a1e24;
    color: #fff;
    font-size: 15px;
  }}

  .search-row button {{
    border-radius: 8px;
    border: 1px solid #3b4553;
    background: #242c36;
    color: #fff;
    padding: 8px 14px;
    cursor: pointer;
  }}

  #filter {{
    width: 100%;
    margin-top: 8px;
    padding: 10px 12px;
    border: 1px solid #343b46;
    border-radius: 8px;
    background: #1a1e24;
    color: #fff;
    font-size: 15px;
  }}

  main {{
    max-width: 1550px;
    margin: 0 auto;
    padding: 18px;
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(340px, 1fr));
    gap: 16px;
  }}

  .card {{
    min-width: 0;
    overflow: hidden;
    background: #191d23;
    border: 1px solid #2b313a;
    border-radius: 12px;
  }}

  .viewer-shell {{
    height: 290px;
    background: #090b0e;
    position: relative;
    overflow: hidden;
  }}

  .poster,
  .model-canvas {{
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
  }}

  .poster {{
    object-fit: contain;
    background: #090b0e;
  }}

  .model-canvas {{
    display: none;
    touch-action: none;
    outline: none;
  }}

  .card.viewer-active .poster {{
    display: none;
  }}

  .card.viewer-active .model-canvas {{
    display: block;
  }}

  .placeholder {{
    display: flex;
    align-items: center;
    justify-content: center;
    color: #737d8b;
  }}

  .rank {{
    position: absolute;
    top: 10px;
    left: 10px;
    z-index: 4;
    background: rgba(0,0,0,.76);
    padding: 5px 8px;
    border-radius: 7px;
    font-size: 12px;
  }}

  .load-3d-btn {{
    position: absolute;
    z-index: 5;
    left: 50%;
    bottom: 14px;
    transform: translateX(-50%);
    border: 1px solid rgba(255,255,255,.25);
    background: rgba(10,13,17,.88);
    color: #fff;
    border-radius: 8px;
    padding: 9px 12px;
    cursor: pointer;
    white-space: nowrap;
  }}

  .load-3d-btn:disabled {{
    opacity: .55;
    cursor: not-allowed;
  }}

  .viewer-hint {{
    display: none;
    position: absolute;
    z-index: 4;
    right: 9px;
    bottom: 8px;
    padding: 4px 7px;
    border-radius: 6px;
    background: rgba(0,0,0,.62);
    color: #c7ced8;
    font-size: 10px;
  }}

  .card.viewer-active .viewer-hint {{
    display: block;
  }}

  .card.viewer-active .load-3d-btn {{
    display: none;
  }}

  .body {{
    padding: 14px;
  }}

  .title-row {{
    display: flex;
    align-items: flex-start;
    justify-content: space-between;
    gap: 8px;
  }}

  h2 {{
    margin: 0 0 10px;
    font-size: 18px;
    line-height: 1.25;
  }}

  .license {{
    flex: 0 0 auto;
    padding: 4px 7px;
    border-radius: 999px;
    background: #223128;
    border: 1px solid #365441;
    font-size: 11px;
    font-weight: 700;
  }}

  .meta-grid {{
    display: grid;
    grid-template-columns: repeat(3, 1fr);
    gap: 8px;
    margin-bottom: 12px;
  }}

  .meta-grid div {{
    min-width: 0;
    padding: 8px;
    border-radius: 7px;
    background: #13171c;
  }}

  .meta-grid span {{
    display: block;
    color: #8f99a7;
    font-size: 10px;
    text-transform: uppercase;
    letter-spacing: .05em;
  }}

  .meta-grid strong {{
    display: block;
    margin-top: 3px;
    font-size: 12px;
    overflow-wrap: anywhere;
  }}

  details {{
    margin: 8px 0 12px;
    color: #cbd2dc;
    font-size: 12px;
  }}

  summary {{
    cursor: pointer;
    color: #e8ebef;
  }}

  details p {{
    overflow-wrap: anywhere;
  }}

  code {{
    font-family: Consolas, monospace;
    font-size: 11px;
  }}

  .copy-btn {{
    margin-left: 6px;
    padding: 3px 7px;
    border-radius: 6px;
    border: 1px solid #3b4553;
    background: #242a32;
    color: #fff;
    cursor: pointer;
  }}

  .button-row {{
    display: flex;
    flex-wrap: wrap;
    gap: 8px;
  }}

  .btn {{
    display: inline-block;
    padding: 8px 10px;
    border-radius: 8px;
    background: #212834;
    border: 1px solid #3b4553;
    color: #cfe1ff;
    text-decoration: none;
    font-size: 12px;
    cursor: pointer;
  }}

  .btn:hover {{
    background: #283140;
  }}

  .btn-download {{
    background: #1e3a2a;
    border-color: #366448;
    color: #dbffe7;
  }}

  .btn-download:hover {{
    background: #274936;
  }}

  .btn:disabled {{
    opacity: .55;
    cursor: not-allowed;
  }}

  .progress-box {{
    display: none;
    margin-top: 11px;
    padding: 9px;
    border: 1px solid #303844;
    background: #12161b;
    border-radius: 8px;
  }}

  .progress-box.active {{
    display: block;
  }}

  .progress-track {{
    height: 6px;
    overflow: hidden;
    background: #262c34;
    border-radius: 999px;
  }}

  .progress-fill {{
    width: 35%;
    height: 100%;
    border-radius: 999px;
    background: #7ea8e8;
    animation: indeterminate 1.1s ease-in-out infinite alternate;
  }}

  .progress-box.done .progress-fill {{
    width: 100%;
    animation: none;
    background: #7bc493;
  }}

  .progress-box.error .progress-fill {{
    width: 100%;
    animation: none;
    background: #d27474;
  }}

  .progress-text {{
    margin-top: 7px;
    font-size: 12px;
    color: #d7dde6;
  }}

  .saved-path {{
    margin-top: 5px;
    font-family: Consolas, monospace;
    font-size: 10px;
    color: #93a0b0;
    overflow-wrap: anywhere;
  }}

  .hidden {{
    display: none !important;
  }}

  @keyframes indeterminate {{
    from {{
      transform: translateX(-60%);
    }}
    to {{
      transform: translateX(185%);
    }}
  }}

  @media (prefers-reduced-motion: reduce) {{
    .progress-fill {{
      animation: none;
      width: 70%;
    }}
  }}
</style>
</head>

<body>

<header>
  <h1>Objaverse results: â€œ{query_escaped}â€</h1>

  <div class="sub">
    {len(rows):,} local-index results Â· CC0 / CC-BY only Â· click a thumbnail's
    3D button to load that model into Babylon.js
  </div>

  <form class="search-row" method="get" action="/">
    <input name="q" value="{query_escaped}" aria-label="New Objaverse search">
    <button type="submit">New search</button>
  </form>

  <input id="filter"
         type="search"
         placeholder="Filter these loaded results by name, creator, tags, or category...">
</header>

<main id="grid">
  {''.join(cards) if cards else '<p>No results found.</p>'}
</main>

<script>
(() => {{
  const query = {json.dumps(query)};
  const engines = new Map();
  const scenes = new Map();
  const pollers = new Map();

  const filter = document.getElementById('filter');

  filter.addEventListener('input', () => {{
    const q = filter.value.trim().toLowerCase();

    document.querySelectorAll('.card').forEach(card => {{
      card.classList.toggle(
        'hidden',
        q && !card.dataset.search.includes(q)
      );
    }});
  }});

  document.querySelectorAll('.copy-btn').forEach(btn => {{
    btn.addEventListener('click', async () => {{
      const value = btn.dataset.copy;

      try {{
        await navigator.clipboard.writeText(value);
        const old = btn.textContent;
        btn.textContent = 'Copied';
        setTimeout(() => btn.textContent = old, 900);
      }} catch (e) {{
        prompt('Copy UID:', value);
      }}
    }});
  }});

  function progressBox(card) {{
    return card.querySelector('.progress-box');
  }}

  function setProgress(card, message, kind = 'working', savedPath = '') {{
    const box = progressBox(card);
    box.classList.add('active');
    box.classList.toggle('done', kind === 'done');
    box.classList.toggle('error', kind === 'error');

    card.querySelector('.progress-text').textContent = message;
    card.querySelector('.saved-path').textContent = savedPath || '';
  }}

  async function startTask(card, mode) {{
    const uid = card.dataset.uid;

    setProgress(
      card,
      mode === 'download'
        ? 'Starting download...'
        : 'Preparing interactive 3D preview...'
    );

    const params = new URLSearchParams({{
      uid,
      mode,
      q: query
    }});

    const response = await fetch('/api/start?' + params.toString());

    if (!response.ok) {{
      throw new Error(await response.text());
    }}

    await response.json();

    return waitForTask(card, mode);
  }}

  function waitForTask(card, mode) {{
    const uid = card.dataset.uid;

    if (pollers.has(uid)) {{
      clearInterval(pollers.get(uid));
    }}

    return new Promise((resolve, reject) => {{
      const check = async () => {{
        try {{
          const response = await fetch('/api/status?uid=' + encodeURIComponent(uid));
          const state = await response.json();

          let text = state.message || state.stage || 'Working...';

          if (state.elapsed_seconds && !state.complete) {{
            text += ' Â· ' + state.elapsed_seconds.toFixed(1) + 's';
          }}

          setProgress(
            card,
            text,
            state.error
              ? 'error'
              : state.complete
                ? 'done'
                : 'working',
            state.saved_path || ''
          );

          if (state.error) {{
            clearInterval(pollers.get(uid));
            pollers.delete(uid);
            reject(new Error(state.error));
            return;
          }}

          const previewReady = Boolean(state.model_ready);
          const downloadReady = Boolean(state.saved_path);

          if (
            (mode === 'preview' && previewReady) ||
            (mode === 'download' && downloadReady)
          ) {{
            clearInterval(pollers.get(uid));
            pollers.delete(uid);
            resolve(state);
          }}
        }} catch (error) {{
          clearInterval(pollers.get(uid));
          pollers.delete(uid);
          reject(error);
        }}
      }};

      check();
      const timer = setInterval(check, 550);
      pollers.set(uid, timer);
    }});
  }}

  async function loadBabylonViewer(card) {{
    const uid = card.dataset.uid;
    const canvas = card.querySelector('.model-canvas');
    const button = card.querySelector('.load-3d-btn');

    if (!window.BABYLON) {{
      throw new Error('Babylon.js failed to load from the CDN.');
    }}

    if (engines.has(uid)) {{
      card.classList.add('viewer-active');
      return;
    }}

    button.disabled = true;
    button.textContent = 'Loading 3D...';

    const state = await startTask(card, 'preview');

    card.classList.add('viewer-active');

    const engine = new BABYLON.Engine(
      canvas,
      true,
      {{
        preserveDrawingBuffer: false,
        stencil: true,
        adaptToDeviceRatio: true
      }}
    );

    engines.set(uid, engine);

    const scene = new BABYLON.Scene(engine);
    scenes.set(uid, scene);

    scene.clearColor = new BABYLON.Color4(0.035, 0.04, 0.05, 1);

    const camera = new BABYLON.ArcRotateCamera(
      'camera-' + uid,
      Math.PI / 4,
      Math.PI / 3,
      3,
      BABYLON.Vector3.Zero(),
      scene
    );

    camera.lowerRadiusLimit = 0.05;
    camera.upperRadiusLimit = 100000;
    camera.wheelPrecision = 40;
    camera.panningSensibility = 80;
    camera.attachControl(canvas, true);

    const hemi = new BABYLON.HemisphericLight(
      'hemi-' + uid,
      new BABYLON.Vector3(0, 1, 0),
      scene
    );
    hemi.intensity = 1.2;

    const dir = new BABYLON.DirectionalLight(
      'dir-' + uid,
      new BABYLON.Vector3(-0.5, -1, -0.5),
      scene
    );
    dir.intensity = 0.9;

    const modelUrl = '/model/' + encodeURIComponent(uid) + '.glb';

    const result = await BABYLON.SceneLoader.ImportMeshAsync(
      '',
      '',
      modelUrl,
      scene,
      undefined,
      '.glb'
    );

    const meshes = result.meshes.filter(mesh => {{
      try {{
        return mesh.getTotalVertices() > 0;
      }} catch (e) {{
        return false;
      }}
    }});

    if (meshes.length) {{
      let min = new BABYLON.Vector3(
        Number.POSITIVE_INFINITY,
        Number.POSITIVE_INFINITY,
        Number.POSITIVE_INFINITY
      );

      let max = new BABYLON.Vector3(
        Number.NEGATIVE_INFINITY,
        Number.NEGATIVE_INFINITY,
        Number.NEGATIVE_INFINITY
      );

      meshes.forEach(mesh => {{
        const box = mesh.getBoundingInfo().boundingBox;
        min = BABYLON.Vector3.Minimize(min, box.minimumWorld);
        max = BABYLON.Vector3.Maximize(max, box.maximumWorld);
      }});

      const center = min.add(max).scale(0.5);
      const diagonal = max.subtract(min).length();

      camera.setTarget(center);
      camera.radius = Math.max(diagonal * 1.25, 0.5);
      camera.lowerRadiusLimit = Math.max(diagonal * 0.03, 0.01);
      camera.upperRadiusLimit = Math.max(diagonal * 12, 10);
      camera.minZ = Math.max(diagonal / 10000, 0.001);
      camera.maxZ = Math.max(diagonal * 100, 1000);
    }}

    engine.runRenderLoop(() => {{
      scene.render();
    }});

    const resizeObserver = new ResizeObserver(() => {{
      engine.resize();
    }});

    resizeObserver.observe(canvas);

    button.textContent = '3D loaded';

    setProgress(
      card,
      state.message || 'Interactive 3D preview ready',
      'done'
    );
  }}

  document.querySelectorAll('.load-3d-btn').forEach(button => {{
    button.addEventListener('click', async () => {{
      const card = button.closest('.card');

      try {{
        await loadBabylonViewer(card);
      }} catch (error) {{
        button.disabled = false;
        button.textContent = 'Retry 3D';
        setProgress(
          card,
          '3D preview failed: ' + error.message,
          'error'
        );
      }}
    }});
  }});

  document.querySelectorAll('.btn-download').forEach(button => {{
    button.addEventListener('click', async () => {{
      const card = button.closest('.card');

      button.disabled = true;
      const old = button.textContent;
      button.textContent = 'Downloading...';

      try {{
        const state = await startTask(card, 'download');

        button.textContent = 'Downloaded âœ“';

        setProgress(
          card,
          state.message || 'Download complete',
          'done',
          state.saved_path || ''
        );
      }} catch (error) {{
        button.disabled = false;
        button.textContent = old;

        setProgress(
          card,
          'Download failed: ' + error.message,
          'error'
        );
      }}
    }});
  }});
}})();
</script>

</body>
</html>
"""


# ---------------------------------------------------------------------------
# HTTP server
# ---------------------------------------------------------------------------

class BrowserHandler(BaseHTTPRequestHandler):
    default_query = "lantern"
    default_limit = 200

    def log_message(self, fmt, *args):
        # Keep the terminal useful instead of printing every status poll.
        if self.path.startswith("/api/status"):
            return
        super().log_message(fmt, *args)

    def send_bytes(self, data, content_type, code=200):
        self.send_response(code)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def send_text(self, text, code=200, content_type="text/plain; charset=utf-8"):
        self.send_bytes(text.encode("utf-8"), content_type, code)

    def send_json(self, obj, code=200):
        payload = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def send_html(self, body, code=200):
        self.send_text(body, code, "text/html; charset=utf-8")

    def do_GET(self):
        parsed = urllib.parse.urlparse(self.path)
        path = parsed.path
        params = urllib.parse.parse_qs(parsed.query)

        if path == "/favicon.ico":
            self.send_response(204)
            self.end_headers()
            return

        if path == "/api/start":
            uid = (params.get("uid") or [""])[0].strip()
            mode = (params.get("mode") or ["preview"])[0].strip().lower()
            query = (params.get("q") or [self.default_query])[0].strip()

            if not uid:
                self.send_json({"error": "Missing uid"}, 400)
                return

            permanent = mode == "download"
            state = start_task(uid, query, permanent)
            self.send_json(state)
            return

        if path == "/api/status":
            uid = (params.get("uid") or [""])[0].strip()

            if not uid:
                self.send_json({"error": "Missing uid"}, 400)
                return

            self.send_json(get_task(uid))
            return

        model_match = re.fullmatch(r"/model/([A-Za-z0-9_-]+)\.glb", path)

        if model_match:
            uid = model_match.group(1)
            cached = find_cached_model(uid)

            if cached is None:
                self.send_text(
                    "Model is not ready yet. Click Load interactive 3D first.",
                    404,
                )
                return

            try:
                size = cached.stat().st_size

                self.send_response(200)
                self.send_header("Content-Type", "model/gltf-binary")
                self.send_header("Content-Length", str(size))
                self.send_header("Cache-Control", "private, max-age=3600")
                self.end_headers()

                with cached.open("rb") as fh:
                    shutil.copyfileobj(fh, self.wfile, length=1024 * 1024)
            except (BrokenPipeError, ConnectionResetError):
                pass
            return

        query = (params.get("q") or [self.default_query])[0].strip()
        query = query or self.default_query

        try:
            limit = int((params.get("limit") or [self.default_limit])[0])
        except Exception:
            limit = self.default_limit

        limit = max(1, min(limit, 2000))

        rows = fetch_results(query, limit)
        self.send_html(build_page(query, rows))


def main():
    parser = argparse.ArgumentParser(
        description=(
            "Run a local Objaverse asset browser with Babylon.js previews "
            "and visible download status."
        )
    )

    parser.add_argument(
        "query",
        nargs="*",
        default=["lantern"],
        help="Search words, e.g. brass lantern",
    )

    parser.add_argument(
        "--limit",
        type=int,
        default=200,
        help="Maximum cards on the page (default: 200)",
    )

    parser.add_argument(
        "--host",
        default="127.0.0.1",
        help="Host to bind (default: 127.0.0.1)",
    )

    parser.add_argument(
        "--port",
        type=int,
        default=8765,
        help="Port to bind (default: 8765)",
    )

    parser.add_argument(
        "--no-open",
        action="store_true",
        help="Start server without opening the browser automatically",
    )

    args = parser.parse_args()

    if not DB_PATH.exists():
        print(f"Database not found: {DB_PATH}")
        print("Run build_objaverse_index.py first.")
        raise SystemExit(1)

    query = " ".join(args.query).strip() or "lantern"
    limit = max(1, min(args.limit, 2000))

    BrowserHandler.default_query = query
    BrowserHandler.default_limit = limit

    DOWNLOADS_DIR.mkdir(parents=True, exist_ok=True)

    server = ThreadingHTTPServer(
        (args.host, args.port),
        BrowserHandler,
    )

    url = (
        f"http://{args.host}:{args.port}/"
        f"?q={urllib.parse.quote(query)}&limit={limit}"
    )

    print()
    print("Objaverse browser server running.")
    print(f"Search query: {query}")
    print(f"URL: {url}")
    print(f"Permanent downloads: {DOWNLOADS_DIR}")
    print()
    print("3D previews are loaded ON CLICK so scrolling through 200 results")
    print("does not automatically download 200 GLB files.")
    print()
    print("Download status will appear both in the browser and this terminal.")
    print("Press Ctrl+C to stop.")
    print()

    if not args.no_open:
        threading.Timer(
            0.6,
            lambda: webbrowser.open(url),
        ).start()

    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nStopping server...")
    finally:
        server.server_close()


if __name__ == "__main__":
    main()

