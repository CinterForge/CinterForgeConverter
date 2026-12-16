#!/usr/bin/env python3
"""Build the local Mixamo animation + character search index from pinned repository metadata."""
from __future__ import annotations
import argparse,csv,json,sqlite3
from pathlib import Path
import sys

_SERVER_ROOT = Path(__file__).resolve().parents[3]
if str(_SERVER_ROOT) not in sys.path:
    sys.path.insert(0, str(_SERVER_ROOT))
from cf.io.CinterIO import cinterforgeBuildsRootPath
DATASET_ID='Linzhan/Mixamo-Animations-Characters'; SCHEMA='cinterforge.mixamo-search-index.v4'
def root(): return Path(__file__).resolve().parents[4]
def text(v): return str(v or '').strip()
def load_json(p):
    if not p.is_file(): return {}
    v=json.loads(p.read_text(encoding='utf-8')); return v if isinstance(v,dict) else {}

def source_revision(repo):
    marker=repo/'cinterforge_source.json'
    if marker.is_file():
        try:
            data=json.loads(marker.read_text(encoding='utf-8'))
            return text(data.get('resolved_revision') or data.get('requested_revision') or 'unknown')
        except Exception:
            pass
    legacy=repo/'.cinterforge_revision'
    return legacy.read_text(encoding='utf-8').strip() if legacy.is_file() else 'unknown'

def ready(output,repo):
    if not output.is_file() or output.stat().st_size < 4096:
        return False,0,0,source_revision(repo)
    revision=source_revision(repo)
    try:
        db=sqlite3.connect(output)
        meta=dict(db.execute('SELECT key,value FROM meta'))
        animations=int(db.execute('SELECT COUNT(*) FROM animations').fetchone()[0])
        characters=int(db.execute('SELECT COUNT(*) FROM characters').fetchone()[0])
        db.close()
        ok=(meta.get('schema')==SCHEMA and meta.get('complete')=='1' and meta.get('revision')==revision and animations>2000 and characters>50)
        return ok,animations,characters,revision
    except Exception:
        return False,0,0,revision
def repository_files(repo):
    files = json.loads((repo / 'cinterforge_repo_files.json').read_text(encoding='utf-8'))
    if not isinstance(files, list) or any(not isinstance(name, str) for name in files):
        raise RuntimeError('Invalid Mixamo repository file inventory')
    return set(files)

def animation_rows(repo):
    prompts=load_json(repo/'animation_motion_prompts.json'); frames=load_json(repo/'animation_motion_frames.json')
    files=sorted(Path(name) for name in repository_files(repo) if name.startswith('animation_motion/') and name.endswith('.fbx') and len(Path(name).parts)==2)
    if len(files)<2000: raise RuntimeError(f'Mixamo checkout incomplete: only {len(files)} animation FBX files')
    out=[]
    for f in files:
        e=prompts.get(f.name) or prompts.get(f.stem) or {}; e={'text':e} if isinstance(e,str) else (e if isinstance(e,dict) else {})
        fv=frames.get(f.name,frames.get(f.stem,0)); fv=fv.get('frames',fv.get('count',0)) if isinstance(fv,dict) else fv
        try: fv=int(fv or 0)
        except: fv=0
        prompt=text(e.get('prompt') or e.get('label') or e.get('text') or f.stem.replace('_',' ')); desc=text(e.get('description') or e.get('text') or prompt)
        out.append((text(e.get('motion_id') or e.get('id') or f.stem),f'animation_motion/{f.name}',prompt,desc,text(e.get('text') or desc),fv))
    return out
def character_rows(repo):
    csvp=repo/'characters.csv'
    if not csvp.is_file(): raise RuntimeError(f'Mixamo character metadata missing: {csvp}')
    out=[]
    files = repository_files(repo)
    with csvp.open('r',encoding='utf-8-sig',newline='') as h:
        for r in csv.DictReader(h):
            name=text(r.get('name')); uid=text(r.get('uuid') or name); original=text(r.get('file')); glb='character_refined_glb/'+Path(original).stem+'.glb'
            f=glb if glb in files else original
            if f not in files: continue
            if not name or not f: continue
            try: bones=int(r.get('bone_count') or 0)
            except: bones=0
            rig=text(r.get('covers_animation_rig')).casefold() in {'1','true','yes'}
            out.append((uid,f,name,bones,1 if rig else 0))
    if len(out)<50: raise RuntimeError(f'Mixamo checkout incomplete: only {len(out)} characters')
    return out
def build(output,repo,force):
    rev=source_revision(repo)
    if not rev or rev == 'unknown':
        raise RuntimeError(f'Mixamo source revision is missing: {repo}')
    ar=animation_rows(repo); cr=character_rows(repo)
    if len(ar) <= 2000 or len(cr) <= 50:
        raise RuntimeError(f'Mixamo source inventory incomplete: {len(ar)} animations, {len(cr)} characters')
    output.parent.mkdir(parents=True,exist_ok=True); tmp=output.with_suffix('.db.tmp'); tmp.unlink(missing_ok=True)
    db=sqlite3.connect(tmp); db.executescript("""PRAGMA journal_mode=OFF; PRAGMA synchronous=OFF;
CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT NOT NULL);
CREATE TABLE animations(rowid INTEGER PRIMARY KEY,motion_id TEXT UNIQUE,file TEXT,prompt TEXT,description TEXT,text TEXT,frames INTEGER);
CREATE VIRTUAL TABLE animations_fts USING fts5(prompt,description,text,content='animations',content_rowid='rowid');
CREATE TABLE characters(rowid INTEGER PRIMARY KEY,character_id TEXT UNIQUE,file TEXT,name TEXT,bone_count INTEGER,covers_animation_rig INTEGER);
CREATE VIRTUAL TABLE characters_fts USING fts5(name,content='characters',content_rowid='rowid');""")
    db.executemany('INSERT INTO animations(motion_id,file,prompt,description,text,frames) VALUES(?,?,?,?,?,?)',ar); db.execute("INSERT INTO animations_fts(animations_fts) VALUES('rebuild')")
    db.executemany('INSERT INTO characters(character_id,file,name,bone_count,covers_animation_rig) VALUES(?,?,?,?,?)',cr); db.execute("INSERT INTO characters_fts(characters_fts) VALUES('rebuild')")
    meta={'schema':SCHEMA,'dataset':DATASET_ID,'revision':rev,'complete':'1','animation_count':str(len(ar)),'character_count':str(len(cr))}
    db.executemany('INSERT INTO meta(key,value) VALUES(?,?)',meta.items()); db.commit(); db.close(); tmp.replace(output)
    print(f'[mixamo-index] Ready: {output} ({len(ar):,} animations, {len(cr):,} characters, revision={rev})',flush=True)
def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, help='Search index destination (defaults to external Builds)')
    parser.add_argument('--repo', type=Path, help='Mixamo checkout (defaults to external Builds)')
    parser.add_argument('--force', action='store_true')
    parser.add_argument('--check-ready', action='store_true', help='Exit 0 only when the completed canonical search index is reusable; never build or acquire source data.')
    args = parser.parse_args()
    builds_root = cinterforgeBuildsRootPath(root())
    o = args.output if args.output is not None else builds_root / 'Databases/MixamoSearch/mixamo_index.db'
    r = args.repo if args.repo is not None else builds_root / 'InteractiveFiction/MaintainerTools/Mixamo/repo'
    a = args
    if a.check_ready:
        if not o.is_file() or o.stat().st_size < 4096:
            raise SystemExit(f'[mixamo-index] ERROR: missing or incomplete database: {o}')
        with sqlite3.connect(o.resolve().as_uri() + '?mode=ro', uri=True) as db:
            meta = dict(db.execute('SELECT key,value FROM meta'))
            animations = db.execute('SELECT COUNT(*) FROM animations').fetchone()[0]
            characters = db.execute('SELECT COUNT(*) FROM characters').fetchone()[0]
        revision = meta.get('revision', 'unknown')
        if (meta.get('schema') != SCHEMA or meta.get('complete') != '1'
                or animations <= 2000 or characters <= 50 or revision in ('', 'unknown')):
            raise SystemExit(f'[mixamo-index] ERROR: {o}: schema={meta.get("schema")}, '
                             f'complete={meta.get("complete")}, revision={revision}, '
                             f'animations={animations}, characters={characters}; expected {SCHEMA} '
                             'with pinned source metadata and complete counts')
        print(f'[mixamo-index] Current index already ready: {o} ({animations:,} animations, '
              f'{characters:,} characters, revision={revision})', flush=True)
        return 0
    if not r.is_dir(): raise SystemExit(f'[mixamo-index] ERROR: maintainer checkout missing: {r}')
    ok,animations,characters,revision=ready(o,r)
    if ok and not a.force:
        print(f'[mixamo-index] Current index already ready: {o} ({animations:,} animations, {characters:,} characters, revision={revision})',flush=True)
        return 0
    build(o,r,a.force); return 0
if __name__=='__main__': raise SystemExit(main())
