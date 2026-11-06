from pathlib import Path
import importlib.util
import unittest

ROOT = Path(__file__).resolve().parents[1]

class ConverterProviderCutoverTest(unittest.TestCase):
    def test_all_media_provider_sources_owned_by_converter(self):
        path=ROOT/'build/data/lifecycle.py'
        spec=importlib.util.spec_from_file_location('cutover_converter',path)
        mod=importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        records=mod.plan()
        self.assertGreaterEqual(len(records),9)
        self.assertTrue(all(t['exists'] for t in records))

if __name__=='__main__': unittest.main()
