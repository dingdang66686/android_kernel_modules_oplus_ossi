# SPDX-License-Identifier: GPL-2.0-only
"""Exercise restoration against a temporary, two-file Git tree."""
from pathlib import Path
import hashlib
import shutil
import subprocess
import sys
import tempfile
import unittest


class RestoreTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.out = self.root / 'kernel_ossi_mainline/ossi-7.3'
        self.upstream = self.root / 'source'
        self.upstream.mkdir()
        self.write('source/one.h', b'header\n')
        self.write('source/test.c', b'one\r\ntwo\r\n')
        self.git('init', '-q')
        self.git('config', 'core.autocrlf', 'false')
        self.git('add', 'one.h', 'test.c')
        self.git('-c', 'user.name=fixture', '-c', 'user.email=test@example.invalid',
                 '-c', 'commit.gpgsign=false', 'commit', '-qm', 'fixture')
        self.rev = self.git('rev-parse', 'HEAD')
        self.hid = self.git('rev-parse', 'HEAD:one.h')
        self.cid = self.git('rev-parse', 'HEAD:test.c')
        self.write('sources.tsv', f'source\t{self.rev}\tfile:///source\n')
        self.write('headers.tsv', f'source\tone.h\t{self.hid}\n')
        self.write('modules/local.c', 'local\n')
        self.write('midgard/local.c', 'local\n')
        self.imports = (f'modules/one.h\tsource\tone.h\t{self.hid}\n'
                        f'midgard/test.c\tsource\ttest.c\t{self.cid}\n')
        self.write('imports.tsv', self.imports)
        digest = hashlib.sha256(b'one\nthree\n').hexdigest()
        self.write('transforms.tsv', f'midgard/test.c\tlf+patch\t{digest}\n')
        self.write('patches/midgard/test.c.diff',
                   '--- a/test.c\n+++ b/test.c\n@@ -2 +2 @@\n-two\n+three\n')
        shutil.copyfile(Path(__file__).resolve().parents[1] / 'restore.py',
                        self.root / 'restore.py')

    def write(self, rel, content):
        path = self.root / rel
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_bytes(content.encode() if isinstance(content, str) else content)

    def git(self, *args):
        return subprocess.check_output(['git', *args], cwd=self.upstream, text=True).strip()

    def run_tool(self, *args, error=None):
        cmd = [sys.executable, self.root / 'restore.py', *args]
        if '--check' not in args:
            cmd.append(self.root)
        proc = subprocess.run(cmd, cwd=self.root, capture_output=True, text=True)
        if error:
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn(error, proc.stderr)
        else:
            self.assertEqual(proc.returncode, 0, proc.stderr)

    def test_replay(self):
        self.run_tool('--check')
        self.run_tool('--headers')
        self.write('source/one.h', 'local edit')
        self.run_tool('--headers', error='header differs')
        self.run_tool()
        self.assertEqual((self.out / 'modules/one.h').read_bytes(), b'header\n')
        self.assertEqual((self.out / 'midgard/test.c').read_bytes(), b'one\nthree\n')
        self.run_tool('--verify')
        self.run_tool(error='already exists')
        (self.out / 'modules/local.c').write_text('changed')
        self.run_tool('--verify', error='changed file')

    def test_reject_manifest_collisions(self):
        cases = {
            '../escape': 'Invalid path',
            '/absolute': 'Invalid path',
            'modules/../escape': 'Invalid path',
            'modules/local.c': 'duplicate target',
            'modules/local.c/child': 'directory',
            'midgard/test.c': 'duplicate target',
            'wrong/file': 'Invalid or duplicate target',
        }
        for path, message in cases.items():
            with self.subTest(path=path):
                self.write('imports.tsv', self.imports.replace('modules/one.h', path))
                self.run_tool('--check', error=message)

    def test_incomplete_input_leaves_no_modules(self):
        self.write('imports.tsv', self.imports.replace(self.cid, self.hid))
        self.run_tool(error='unexpected Git object')
        self.write('imports.tsv', self.imports)
        self.write('patches/midgard/test.c.diff',
                   '--- a/test.c\n+++ b/test.c\n@@ -2 +2 @@\n-two\n+four\n')
        self.run_tool(error='Unexpected result')
        self.assertFalse((self.out / 'modules').exists())
        self.assertFalse((self.out / 'midgard').exists())

    def test_existing_output_kept(self):
        self.out.mkdir(parents=True)
        (self.out / 'midgard').symlink_to(self.root / 'absent')
        self.run_tool(error='already exists')
        self.assertFalse((self.out / 'modules').exists())

    def test_wrong_revision(self):
        self.write('sources.tsv', f'source\t{"0" * 40}\tfile:///source\n')
        self.run_tool(error='expected')


if __name__ == '__main__':
    unittest.main()
