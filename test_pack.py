import json
from pathlib import Path
import tempfile
import unittest

from pack import pack


class PackTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / 'files'
        self.root.mkdir()
        self.output = self.root.parent / 'app.pack'

    def test_binary_offsets_and_web_index(self):
        (self.root / 'é').mkdir()
        (self.root / 'é/icon.png').write_bytes(b'\0\xff\n')
        (self.root / 'a').write_bytes(b'x')
        entries = pack(self.root, self.output)
        data = self.output.read_bytes()
        index, body = data.split(b'\n', 1)
        self.assertEqual(json.loads(index), [['assets/a', 1], ['assets/é/icon.png', 3]])
        self.assertEqual(body, b'x\0\xff\n')
        self.assertIsNone(entries['é'])
        for name in ('a', 'é/icon.png'):
            self.assertEqual(data[slice(*entries[name])], (self.root / name).read_bytes())
        pack(self.root, self.output)
        self.assertEqual(data, self.output.read_bytes())

    def test_invalid_files_leave_existing_output_intact(self):
        self.output.write_bytes(b'old')
        for name in ['empty', 'link', 'bad\\name', 'bad\nname']:
            path = self.root / name
            if name == 'link':
                path.symlink_to(self.output)
            else:
                path.write_bytes(b'' if name == 'empty' else b'x')
            with self.assertRaises(ValueError):
                pack(self.root, self.output)
            path.unlink()
        self.assertEqual(self.output.read_bytes(), b'old')
        with self.assertRaises(ValueError):
            pack(self.root, self.root / 'app.pack')
