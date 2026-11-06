#!/usr/bin/env python3
"""Serve the generated CinterForge Data Sources page and search prepared indexes."""
from __future__ import annotations

import argparse
import json
import sqlite3
from http import HTTPStatus
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, quote, urlparse

LOCAL_MEDIA = {
    "openclipart": ("OpenclipartSearch/openclipart_index.db", "assets"),
    "heroicons": ("HeroiconsSearch/heroicons_index.db", "assets"),
    "lucide": ("LucideSearch/lucide_index.db", "assets"),
    "kenney": ("KenneySearch/kenney_index.db", "assets"),
    "incompetech": ("IncompetechSearch/incompetech_index.db", "assets"),
}
PROVIDERS = ("pd12m", "objaverse", "openclipart", "heroicons", "lucide", "kenney", "polyhaven", "incompetech")


def connect_readonly(path: Path) -> sqlite3.Connection:
    connection = sqlite3.connect(f"file:{path.resolve().as_posix()}?mode=ro", uri=True)
    connection.row_factory = sqlite3.Row
    return connection


def search_media(builds: Path, provider: str, query: str, limit: int) -> dict:
    """Resolve media from the index's actual url/local_path fields.

    Index directories hold SQLite catalogs, not the underlying assets. When a
    local asset is unavailable, use a provider-specific public source URL only
    where the indexed repository layout is known.
    """
    relative_index, _ = LOCAL_MEDIA[provider]
    database_path = builds / "Databases" / relative_index
    if not database_path.is_file():
        raise FileNotFoundError(f"Prepared {provider} index is missing: {database_path}")

    escaped_query = query.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_")
    term = f"%{escaped_query}%"
    with connect_readonly(database_path) as connection:
        rows = connection.execute(
            "SELECT id,title,description,mime_type,license,creator,source_url,url,local_path "
            "FROM assets WHERE title LIKE ? ESCAPE '\\' OR description LIKE ? ESCAPE '\\' "
            "ORDER BY title LIMIT ?",
            (term, term, limit),
        ).fetchall()

    repository_roots = {
        "heroicons": "https://raw.githubusercontent.com/tailwindlabs/heroicons/master/",
        "lucide": "https://raw.githubusercontent.com/lucide-icons/lucide/main/",
        "kenney": "https://raw.githubusercontent.com/Calinou/kenney-ui-audio/master/",
    }
    results = []
    for row in rows:
        item = dict(row)
        media_url = str(item.pop("url") or "").strip()
        local_path = str(item.pop("local_path") or "").strip()
        mime_type = str(item.get("mime_type") or "").lower()

        if not media_url and local_path:
            local_relative = Path(local_path)
            if not local_relative.is_absolute() and ".." not in local_relative.parts:
                # Search only explicit dataset roots, never fabricate paths below
                # the *Search index directory.
                candidate_roots = [
                    builds / "Databases" / provider.capitalize(),
                    builds / "Databases" / provider,
                    builds / "Databases",
                ]
                for root in candidate_roots:
                    candidate = (root / local_relative).resolve()
                    if candidate.is_file() and candidate.is_relative_to(builds.resolve()):
                        media_url = "/api/media?path=" + quote(candidate.relative_to(builds.resolve()).as_posix(), safe="/")
                        break
                if not media_url and provider in repository_roots:
                    media_url = repository_roots[provider] + quote(local_relative.as_posix(), safe="/")
                if not media_url and provider == "openclipart":
                    # Openclipart's indexed paths belong to the legacy packaged
                    # SVG archive, not to modern Openclipart numeric asset IDs.
                    # Do not pretend a source homepage is an SVG preview.
                    item["preview_error"] = "Openclipart SVG archive not installed"

        if provider == "openclipart":
            media_url = "/api/openclipart-svg?id=" + quote(str(item["id"]), safe="")
        item["thumbnail_url"] = media_url if mime_type.startswith("image/") else ""
        item["audio_url"] = media_url if mime_type.startswith("audio/") else ""
        results.append(item)
    return {"provider": provider, "results": results}



def read_openclipart_svg(builds: Path, identifier: str) -> bytes:
    database_path = builds / "Databases" / "OpenclipartSearch" / "openclipart_index.db"
    if not database_path.is_file():
        raise FileNotFoundError(f"Prepared openclipart index is missing: {database_path}")
    with connect_readonly(database_path) as connection:
        columns = {row[1] for row in connection.execute("PRAGMA table_info(assets)")}
        if "svg" not in columns:
            raise RuntimeError("Openclipart database predates direct SVG storage; rebuild/download the current database")
        row = connection.execute("SELECT svg FROM assets WHERE id=?", (identifier,)).fetchone()
    if row is None or not str(row[0] or "").strip():
        raise FileNotFoundError(f"Openclipart SVG is missing: {identifier}")
    return str(row[0]).encode("utf-8")

def search_pd12m(builds: Path, query: str, limit: int) -> dict:
    path = builds / "Databases" / "PD12MSearch" / "pd12m_index.db"
    if not path.is_file():
        raise FileNotFoundError(f"Prepared PD12M index is missing: {path}")
    term = "%" + query.replace("%", "\\%").replace("_", "\\_") + "%"
    with connect_readonly(path) as connection:
        rows = connection.execute(
            "SELECT sample_id AS id, caption AS title, source AS description, mime_type, license, '' AS creator, image_url AS source_url, image_url AS thumbnail_url "
            "FROM images WHERE caption LIKE ? ESCAPE '\\' OR source LIKE ? ESCAPE '\\' LIMIT ?",
            (term, term, limit),
        ).fetchall()
    return {"provider": "pd12m", "results": [dict(row) for row in rows]}


def search_objaverse(builds: Path, query: str, limit: int) -> dict:
    path = builds / "Databases" / "ObjaverseSearch" / "objaverse_index.db"
    if not path.is_file():
        raise FileNotFoundError(f"Prepared Objaverse index is missing: {path}")
    with connect_readonly(path) as connection:
        columns = {row[1] for row in connection.execute("PRAGMA table_info(assets)")}
        title_column = "name" if "name" in columns else "title"
        description_columns = [column for column in ("description", "categories", "tags") if column in columns]
        searchable = [title_column, *description_columns]
        where = " OR ".join(f"{column} LIKE ?" for column in searchable)
        values = [f"%{query}%"] * len(searchable)
        selected = ["uid AS id" if "uid" in columns else "rowid AS id", f"{title_column} AS title"]
        selected.append((description_columns[0] if description_columns else "''") + " AS description")
        selected.extend(["'' AS mime_type", ("license" if "license" in columns else "''") + " AS license", ("creator" if "creator" in columns else "''") + " AS creator"])
        if "source_url" in columns:
            selected.append("source_url")
        elif "url" in columns:
            selected.append("url AS source_url")
        else:
            selected.append("'' AS source_url")
        thumbnail_column = next((column for column in ("thumbnail_url", "preview_url", "image_url", "thumb_url") if column in columns), None)
        selected.append((thumbnail_column if thumbnail_column else "''") + " AS thumbnail_url")
        commercial = " AND commercial_ok=1" if "commercial_ok" in columns else ""
        rows = connection.execute(f"SELECT {','.join(selected)} FROM assets WHERE ({where}){commercial} LIMIT ?", (*values, limit)).fetchall()
    return {"provider": "objaverse", "results": [dict(row) for row in rows]}


def search_polyhaven(builds: Path, query: str, limit: int) -> dict:
    database_path = builds / "Databases" / "PolyhavenSearch" / "polyhaven_index.db"
    if not database_path.is_file():
        raise FileNotFoundError(f"Prepared Poly Haven index is missing: {database_path}")
    escaped = query.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_")
    term = f"%{escaped}%"
    with connect_readonly(database_path) as connection:
        rows = connection.execute(
            "SELECT id, title, description, category, asset_type, thumbnail_url, source_url, license, creator "
            "FROM assets WHERE title LIKE ? ESCAPE '\\' OR description LIKE ? ESCAPE '\\' "
            "OR category LIKE ? ESCAPE '\\' OR tags LIKE ? ESCAPE '\\' "
            "ORDER BY downloads DESC LIMIT ?",
            (term, term, term, term, limit),
        ).fetchall()
    results = []
    for row in rows:
        item = dict(row)
        item["mime_type"] = "image/png"
        item["description"] = f"{item['asset_type']} · {item['category']} · {item['description']}"
        results.append(item)
    return {"provider": "polyhaven", "results": results}


def search_provider(builds: Path, provider: str, query: str, limit: int) -> dict:
    if provider == "pd12m":
        return search_pd12m(builds, query, limit)
    if provider == "objaverse":
        return search_objaverse(builds, query, limit)
    if provider == "polyhaven":
        return search_polyhaven(builds, query, limit)
    return search_media(builds, provider, query, limit)


class Handler(SimpleHTTPRequestHandler):
    builds: Path
    page_root: Path

    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(self.page_root), **kwargs)

    def send_json(self, payload: object, status: HTTPStatus = HTTPStatus.OK) -> None:
        encoded = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(encoded)))
        self.end_headers()
        self.wfile.write(encoded)

    def do_GET(self) -> None:
        parsed = urlparse(self.path)
        if parsed.path == "/api/openclipart-svg":
            identifier = str(parse_qs(parsed.query).get("id", [""])[0]).strip()
            if not identifier:
                return self.send_error(400, "Missing Openclipart id")
            try:
                payload = read_openclipart_svg(self.builds, identifier)
            except FileNotFoundError as error:
                return self.send_error(404, str(error))
            except Exception as error:
                return self.send_error(500, str(error))
            self.send_response(200)
            self.send_header("Content-Type", "image/svg+xml; charset=utf-8")
            self.send_header("Content-Length", str(len(payload)))
            self.send_header("Cache-Control", "public, max-age=3600")
            self.end_headers()
            self.wfile.write(payload)
            return
        if parsed.path != "/api/search":
            return super().do_GET()
        parameters = parse_qs(parsed.query)
        query = str(parameters.get("q", [""])[0]).strip()
        provider = str(parameters.get("source", [""])[0]).strip().lower()
        limit = max(1, min(50, int(parameters.get("limit", [12])[0])))
        if not query:
            self.send_json({"query": "", "sources": []})
            return
        requested = (provider,) if provider else PROVIDERS
        if any(item not in PROVIDERS for item in requested):
            self.send_json({"error": f"Unknown source: {provider}"}, HTTPStatus.BAD_REQUEST)
            return
        sources = []
        for item in requested:
            try:
                sources.append(search_provider(self.builds, item, query, limit))
            except Exception as error:
                sources.append({"provider": item, "results": [], "error": str(error)})
        self.send_json({"query": query, "sources": sources})


def main() -> int:
    parser = argparse.ArgumentParser(description="Serve and search CinterForge prepared Data Sources")
    parser.add_argument("--builds", type=Path, default=Path(__file__).resolve().parent.parent)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8090)
    args = parser.parse_args()
    builds = args.builds.expanduser().resolve()
    page_root = builds / "DataSources"
    if not (page_root / "index.html").is_file():
        raise FileNotFoundError(f"Generated Data Sources page is missing: {page_root / 'index.html'}")
    Handler.builds = builds
    Handler.page_root = page_root
    server = ThreadingHTTPServer((args.host, args.port), Handler)
    print(f"[data-sources] http://{args.host}:{args.port}/", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
