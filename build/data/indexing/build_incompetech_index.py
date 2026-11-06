#!/usr/bin/env python3
"""Build the Incompetech music index from its official machine-readable catalog."""
import argparse,json,sys
from pathlib import Path
from urllib.parse import quote
from urllib.request import urlopen
sys.path.insert(0,str(Path(__file__).resolve().parent))
from media_index_common import write_index,ready

# The source tree is Cinter/CinterForge; generated assets live beside Cinter.
sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
from cf.io.CinterIO import cinterforgeBuildsRootPath
CATALOG='https://incompetech.com/music/royalty-free/pieces.json'; MP3_ROOT='https://incompetech.com/music/royalty-free/mp3-royaltyfree/'
def root(): return cinterforgeBuildsRootPath(Path(__file__).resolve().parents[4])
def main():
 p=argparse.ArgumentParser(); p.add_argument('--output',default='Databases/IncompetechSearch/incompetech_index.db'); p.add_argument('--catalog'); p.add_argument('--check-ready',action='store_true'); a=p.parse_args(); out=Path(a.output); out=out if out.is_absolute() else root()/out
 if a.check_ready: raise SystemExit(0 if ready(out,'incompetech') else 1)
 cache = root() / 'Intermediates/Media/Incompetech/pieces.json'
 if a.catalog:
  data = json.loads(Path(a.catalog).read_text(encoding='utf-8'))
 else:
  cache.parent.mkdir(parents=True, exist_ok=True)
  try:
   from urllib.request import Request
   with urlopen(Request(CATALOG, headers={'User-Agent': 'CinterForge-update-data/1.0'}), timeout=45) as response:
    payload = response.read(20 * 1024 * 1024)
   data = json.loads(payload)
   temporary = cache.with_suffix('.json.partial')
   temporary.write_bytes(payload)
   temporary.replace(cache)
   print(f'[incompetech] catalog refreshed: {cache}', flush=True)
  except Exception as error:
   if not cache.is_file():
    raise RuntimeError(f'Incompetech catalog acquisition failed: {CATALOG}') from error
   print(f'[incompetech] network refresh failed ({error}); using cached catalog {cache}', flush=True)
   data = json.loads(cache.read_text(encoding='utf-8'))
 if isinstance(data,dict): data=data.get('pieces',data.get('data',data)); data=list(data.values()) if isinstance(data,dict) else data
 if not isinstance(data,list): raise ValueError('Incompetech catalog must contain a list of tracks')
 rows=[]
 for e in data:
  if not isinstance(e,dict): continue
  fn=str(e.get('filename') or '').strip(); ident=str(e.get('isrc') or e.get('filename') or '').strip()
  if not fn or not ident or '/' in fn or '\\' in fn: continue
  desc=' '.join(str(e.get(k) or '') for k in ('genre','feel','instruments','description','collection'))
  rows.append((ident,str(e.get('title') or fn),desc,MP3_ROOT+quote(fn),'','audio/mpeg','CC-BY-4.0','Kevin MacLeod','https://incompetech.com/music/royalty-free/music.html'))
 if not rows: raise RuntimeError('Incompetech catalog contained no usable tracks')
 write_index(out,'incompetech',rows)
if __name__=='__main__': main()
