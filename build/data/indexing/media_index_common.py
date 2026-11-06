#!/usr/bin/env python3
"""Shared schema helpers for provider-owned IFPlayer media search indexes.

Provider acquisition and normalization stay in each provider's build script. This
module only owns the common SQLite contract consumed by IFPlayer.
"""

from __future__ import annotations

import sqlite3
from pathlib import Path
from typing import Iterable, Mapping, Sequence

SCHEMA = "cinterforge.media-search-index.v2"


def write_index(
    output_path: Path,
    provider: str,
    rows: Iterable[Sequence[str]],
    *,
    svg_content: Mapping[str, str] | None = None,
) -> None:
    """Write one complete provider index atomically enough for update-data use."""
    output_path = Path(output_path)
    output_path.parent.mkdir(parents=True, exist_ok=True)

    temporary_path = output_path.with_suffix(output_path.suffix + ".tmp")
    temporary_path.unlink(missing_ok=True)

    try:
        connection = sqlite3.connect(temporary_path)
    except sqlite3.Error:
        temporary_path.unlink(missing_ok=True)
        raise
    try:
        connection.executescript(
            """
            CREATE TABLE meta (
                key TEXT PRIMARY KEY,
                value TEXT NOT NULL
            );

            CREATE TABLE assets (
                id TEXT PRIMARY KEY,
                title TEXT NOT NULL,
                description TEXT NOT NULL,
                url TEXT NOT NULL,
                local_path TEXT NOT NULL,
                mime_type TEXT NOT NULL,
                license TEXT NOT NULL,
                creator TEXT NOT NULL,
                source_url TEXT NOT NULL
            );

            CREATE INDEX assets_title_index ON assets(title);
            """
        )

        normalized_rows = [tuple(str(value or "") for value in row) for row in rows]
        for row in normalized_rows:
            if len(row) != 9:
                raise ValueError(
                    f"Media index row must contain 9 fields; received {len(row)} for provider {provider}"
                )

        connection.executemany(
            """
            INSERT INTO assets (
                id, title, description, url, local_path,
                mime_type, license, creator, source_url
            ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
            """,
            normalized_rows,
        )

        metadata = {
            "schema": SCHEMA,
            "provider": str(provider),
            "complete": "1",
            "count": str(len(normalized_rows)),
        }
        connection.executemany(
            "INSERT INTO meta(key, value) VALUES (?, ?)",
            metadata.items(),
        )
        if svg_content is not None:
            # Do not publish an index that will immediately fail Openclipart's
            # readiness check. Preserve the last usable database on bad input.
            if not normalized_rows or any(not content.strip() for content in svg_content.values()):
                raise ValueError(f"SVG content is empty or missing for {provider}")
            # Openclipart embeds SVG source in its index. Finish this extension
            # on the temporary database, before exposing it to readiness checks
            # or runtime readers. An interrupted update must leave the previous
            # complete database in place.
            indexed_ids = {row[0] for row in normalized_rows}
            if set(svg_content) != indexed_ids:
                raise ValueError(
                    f"SVG content does not match indexed assets for {provider}"
                )
            connection.execute("ALTER TABLE assets ADD COLUMN svg TEXT NOT NULL DEFAULT ''")
            connection.executemany(
                "UPDATE assets SET svg = ? WHERE id = ?",
                ((content, asset_id) for asset_id, content in svg_content.items()),
            )
        connection.commit()
    except BaseException:
        connection.close()
        temporary_path.unlink(missing_ok=True)
        raise
    else:
        connection.close()

    try:
        temporary_path.replace(output_path)
    except OSError:
        temporary_path.unlink(missing_ok=True)
        raise
    print(f"[media-index] provider={provider} assets={len(normalized_rows)} output={output_path}")


def ready(index_path: Path, provider: str) -> bool:
    """Return True only for a complete index matching the expected provider/schema."""
    index_path = Path(index_path)
    if not index_path.is_file():
        return False

    try:
        connection = sqlite3.connect(f"file:{index_path.resolve().as_posix()}?mode=ro", uri=True)
        try:
            metadata = dict(connection.execute("SELECT key, value FROM meta"))
            if metadata.get("schema") != SCHEMA:
                return False
            if metadata.get("provider") != str(provider):
                return False
            if metadata.get("complete") != "1":
                return False

            actual_count = int(connection.execute("SELECT COUNT(*) FROM assets").fetchone()[0])
            expected_count = int(metadata.get("count", "-1"))
            return actual_count == expected_count
        finally:
            connection.close()
    except (OSError, sqlite3.Error, TypeError, ValueError):
        return False
