import importlib.util
import pathlib
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('assets', pathlib.Path(__file__).parents[1] / 'tools/gen_store_admin_assets.py')
assets = importlib.util.module_from_spec(spec)
spec.loader.exec_module(assets)


class AdminAssetsTest(unittest.TestCase):
    def test_exact_routes_bytes_and_determinism(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory) / 'web'
            root.mkdir()
            (root / 'assets').mkdir()
            (root / 'index.html').write_bytes(b'<html>admin</html>')
            (root / 'assets/a.js').write_bytes(b'"\x00\\')
            output = pathlib.Path(directory) / 'output.h'
            assets.generate(root, output)
            first = output.read_bytes()
            self.assertIn(b'"/admin/assets/a.js"', first)
            self.assertIn(b'34,0,92,', first)
            self.assertIn(b'store_admin_data_0, 3}', first)
            assets.generate(root, output)
            self.assertEqual(first, output.read_bytes())

    def test_missing_index_or_unexpected_files_fail(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory) / 'web'
            root.mkdir()
            output = pathlib.Path(directory) / 'output.h'
            with self.assertRaises(ValueError):
                assets.generate(root, output)
            (root / 'index.html').write_text('admin')
            (root / 'accidental.env').write_text('not an asset')
            with self.assertRaises(ValueError):
                assets.generate(root, output)


if __name__ == '__main__':
    unittest.main()
