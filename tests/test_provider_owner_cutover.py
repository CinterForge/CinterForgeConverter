from pathlib import Path
import importlib.util
import unittest
from unittest import mock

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

    def test_database_setup_installs_only_missing_modules_and_checks_imports(self):
        spec = importlib.util.spec_from_file_location('converter_build', ROOT / 'build.py')
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        with mock.patch('importlib.util.find_spec', side_effect=lambda name: None if name == 'pyarrow' else object()), \
             mock.patch.object(mod.subprocess, 'run') as run:
            mod.setup_database_dependencies()
            self.assertEqual(run.call_count, 2)
            self.assertEqual(run.call_args_list[0].args[0][-1], 'pyarrow==19.0.1')
            self.assertIn('import pyarrow.parquet', run.call_args_list[1].args[0][-1])
            self.assertTrue(all(call.kwargs['check'] for call in run.call_args_list))
        with mock.patch('importlib.util.find_spec', return_value=object()), \
             mock.patch.object(mod.subprocess, 'run') as run:
            mod.setup_database_dependencies()
            self.assertEqual(run.call_count, 1)
            self.assertIn('import objaverse', run.call_args.args[0][-1])

    def test_mixamo_legacy_upgrade_is_planned_before_validation(self):
        import sqlite3
        import tempfile
        spec = importlib.util.spec_from_file_location('converter_build', ROOT / 'build.py')
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        with tempfile.TemporaryDirectory() as tmp:
            builds = Path(tmp)
            output = builds / 'Databases' / mod.SEARCH_SOURCES['mixamo']
            output.parent.mkdir(parents=True)
            with sqlite3.connect(output) as db:
                db.executescript("CREATE TABLE meta(key TEXT, value TEXT); "
                                 "CREATE TABLE animations(id INT); CREATE TABLE characters(id INT);")
                db.executemany('INSERT INTO meta VALUES(?,?)', [
                    ('schema', 'cinterforge.mixamo-search-index.v3'), ('complete', '1'), ('revision', 'unknown')])
                db.executemany('INSERT INTO animations VALUES(?)', [(i,) for i in range(2001)])
                db.executemany('INSERT INTO characters VALUES(?)', [(i,) for i in range(51)])
            original = output.read_bytes()
            with mock.patch.object(mod, 'SEARCH_SOURCES', {'mixamo': mod.SEARCH_SOURCES['mixamo']}), \
                 mock.patch.object(mod, 'verify_database_dependencies'), \
                 mock.patch.object(mod.subprocess, 'run') as run:
                mod.build_provider_indexes(ROOT, builds)
                self.assertEqual(run.call_count, 3)
                acquire, build, verify = [call.args[0] for call in run.call_args_list]
                self.assertIn('--record-repo-files', acquire)
                self.assertNotIn('animation_motion/*.fbx', acquire)
                self.assertIn('--force', build)
                self.assertIn('--check-ready', verify)
                self.assertEqual(output.read_bytes(), original)
                run.reset_mock()
                mod.build_provider_indexes(ROOT, builds, verify_only=True)
                self.assertEqual(run.call_count, 1)
                self.assertIn('--check-ready', run.call_args.args[0])
            with sqlite3.connect(output) as db:
                db.execute("UPDATE meta SET value='cinterforge.mixamo-search-index.v4' WHERE key='schema'")
            self.assertTrue(mod._mixamo_needs_metadata_upgrade(output))
            with sqlite3.connect(output) as db:
                db.execute("UPDATE meta SET value=? WHERE key='revision'", ('a' * 40,))
            self.assertFalse(mod._mixamo_needs_metadata_upgrade(output))
            with sqlite3.connect(output) as db:
                db.execute("UPDATE meta SET value='0' WHERE key='complete'")
            self.assertFalse(mod._mixamo_needs_metadata_upgrade(output))

if __name__=='__main__': unittest.main()
