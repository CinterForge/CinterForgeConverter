#!/usr/bin/env python3
"""Converter-owned media/provider index acquisition (formerly Server update-data)."""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parent
PROVIDERS=('openclipart','kenney','incompetech','heroicons','lucide','polyhaven','objaverse','pd12m','mixamo')

def plan():
    return [{'provider':p, 'path':str(ROOT/'indexing'/f'build_{p}_index.py'),
             'exists':(ROOT/'indexing'/f'build_{p}_index.py').is_file()} for p in PROVIDERS]

def setup(builds:Path, *, prepared_only:bool=False)->dict:
    tasks=plan()
    if prepared_only:
        return {'owner':'CinterForgeConverter','phase':'setup','providers':tasks,'prepared_only':True}
    completed=[]
    for task in tasks:
        command=[sys.executable,task['path']]
        task['returncode']=subprocess.run(command,cwd=ROOT.parents[2],check=False).returncode if task['exists'] else 127
        completed.append(task)
        if task['returncode']:
            break
    report={'schema':'cinterforge.converter.provider-cutover.v1','ok':len(completed)==len(tasks) and all(t['returncode']==0 for t in completed), 'completed':completed,'remaining':tasks[len(completed):]}
    output=builds/'Intermediates/Converter/OwnerCutover/provider-setup.json'
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_text(json.dumps(report,indent=2)+'\n')
    if not report['ok']:
        raise RuntimeError(f"Converter provider Setup cutover failed at {completed[-1]['provider']}; {output}")
    return report

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('phase',choices=('setup',))
    parser.add_argument('--plan',action='store_true')
    parser.add_argument('--builds',type=Path,default=ROOT.parents[2]/'Builds')
    a=parser.parse_args()
    print(json.dumps({'tasks':plan()} if a.plan else setup(a.builds.resolve()),indent=2))
