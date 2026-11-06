from __future__ import annotations
import importlib.util
from pathlib import Path
from unittest.mock import patch

HERE=Path(__file__).resolve().parent.parent
spec=importlib.util.spec_from_file_location('cloudflare_r2_sync_resume',HERE/'publishing/cloudflare_r2_sync.py')
mod=importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)

CFG={'bucket':'bucket','endpoint_url':'https://example.invalid','region':'auto','access_key_id':'key','secret_access_key':'secret'}

class Response:
    def __init__(self,payload,status=206): self.payload=payload; self.status=status; self.pos=0; self.headers={}
    def __enter__(self): return self
    def __exit__(self,*args): return False
    def read(self,n=-1):
        if self.pos>=len(self.payload): return b''
        if n<0: n=len(self.payload)-self.pos
        out=self.payload[self.pos:self.pos+n]; self.pos+=len(out); return out

def test_large_download_resumes_part_file_and_uses_timeout(tmp_path):
    target=tmp_path/'pd12m_index.db'; part=tmp_path/'pd12m_index.db.part'; part.write_bytes(b'abcde')
    seen={}
    def open_(req,timeout=None):
        seen['range']=req.get_header('Range'); seen['timeout']=timeout
        return Response(b'fghij',206)
    with patch.object(mod.urllib.request,'urlopen',side_effect=open_):
        mod._get_file(CFG,'search-indexes/PD12MSearch/pd12m_index.db',target,10)
    assert target.read_bytes()==b'abcdefghij'
    assert not part.exists()
    assert seen['range']=='bytes=5-'
    assert seen['timeout'] is not None and seen['timeout']>=15

def test_large_download_restarts_if_server_ignores_range(tmp_path):
    target=tmp_path/'index.db'; (tmp_path/'index.db.part').write_bytes(b'old')
    with patch.object(mod.urllib.request,'urlopen',return_value=Response(b'newdata',200)):
        mod._get_file(CFG,'search-indexes/Test/index.db',target,7)
    assert target.read_bytes()==b'newdata'
