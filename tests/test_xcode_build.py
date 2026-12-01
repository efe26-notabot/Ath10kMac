"""Exercise the project's real build phase with isolated make/xcrun stubs.

This checks product staging and error propagation, not native compilation.
"""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / 'Ath10kMac.xcodeproj/project.pbxproj'
PAYLOAD = b'fixture-kext-executable'


class XcodeBuildTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name)
        self.source = self.folder / 'Source with spaces'
        (self.source / 'scripts').mkdir(parents=True)
        shutil.copyfile(ROOT / 'scripts/build-xcode.sh', self.source / 'scripts/build-xcode.sh')
        self.products = self.folder / 'DerivedData Products'
        self.relative = 'Ath10kMac.kext/Contents/MacOS/Ath10kMac'
        self.destination = self.products / self.relative
        self.plist = self.products / 'Ath10kMac.kext/Contents/Info.plist'
        self.plist.parent.mkdir(parents=True)
        self.plist.write_bytes(b'Xcode processed plist')
        self.commands = self.folder / 'commands'
        self.commands.mkdir()
        make = self.commands / 'make'
        make.write_text('#!' + sys.executable + '\n' + '''
import os, pathlib, sys
assert sys.argv[1:] == ['kext']
mode = os.environ.get('MOCK_MAKE_MODE', 'ok')
if mode == 'fail': sys.exit(23)
if mode == 'missing': sys.exit(0)
path = pathlib.Path('build/out/Ath10kMac.kext/Contents/MacOS/Ath10kMac')
path.parent.mkdir(parents=True, exist_ok=True)
path.write_bytes(b'' if mode == 'empty' else b'fixture-kext-executable')
''')
        xcrun = self.commands / 'xcrun'
        xcrun.write_text('#!' + sys.executable + '\n' + '''
import os, pathlib, sys
assert sys.argv[1] == 'lipo'
args = sys.argv[2:]
verify = args.index('-verify_arch')
inputs, architectures = args[:verify], args[verify + 1:]
# Apple lipo consumes the rest of argv as architectures after -verify_arch.
# In particular, a filename there is an invalid architecture, not an input.
for architecture in architectures:
    if architecture not in ('x86_64', 'arm64', 'i386'):
        print('unknown architecture specification flag: ' + architecture, file=sys.stderr)
        sys.exit(2)
if len(inputs) != 1 or not architectures: sys.exit(2)
if os.environ.get('MOCK_BAD_ARCH') == '1': sys.exit(17)
assert pathlib.Path(inputs[0]).read_bytes() == b'fixture-kext-executable'
''')
        make.chmod(0o755)
        xcrun.chmod(0o755)

    def run_phase(self, **changes):
        text = PROJECT.read_text()
        match = re.search(r'shellScript\s*=\s*("(?:\\.|[^"\\])*")\s*;', text)
        self.assertIsNotNone(match)
        phase = json.loads(match.group(1))
        env = dict(os.environ, SRCROOT=str(self.source), TARGET_BUILD_DIR=str(self.products),
                   EXECUTABLE_PATH=self.relative, PATH=str(self.commands) + os.pathsep + os.environ['PATH'])
        env.update(changes)
        return subprocess.run(['sh', '-c', phase], cwd=self.folder, env=env, capture_output=True, text=True)

    def test_native_product_gets_executable_without_overwriting_plist(self):
        result = self.run_phase()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.destination.read_bytes(), PAYLOAD)
        self.assertTrue(os.access(self.destination, os.X_OK))
        self.assertEqual(self.plist.read_bytes(), b'Xcode processed plist')

    def test_failed_make_does_not_copy_stale_binary(self):
        stale = self.source / 'build/out' / self.relative
        stale.parent.mkdir(parents=True)
        stale.write_bytes(PAYLOAD)
        result = self.run_phase(MOCK_MAKE_MODE='fail')
        self.assertEqual(result.returncode, 23)
        self.assertFalse(self.destination.exists())

    def test_missing_or_empty_executable_fails(self):
        for mode in ('missing', 'empty'):
            with self.subTest(mode=mode):
                result = self.run_phase(MOCK_MAKE_MODE=mode)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('did not produce', result.stderr)
                self.assertFalse(self.destination.exists())

    def test_wrong_architecture_fails_before_copy(self):
        result = self.run_phase(MOCK_BAD_ARCH='1')
        self.assertEqual(result.returncode, 17)
        self.assertFalse(self.destination.exists())

    def test_previous_lipo_order_is_rejected(self):
        result = subprocess.run(
            [str(self.commands / 'xcrun'), 'lipo', '-verify_arch', 'x86_64', '/tmp/Ath10kMac'],
            capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn('unknown architecture specification flag: /tmp/Ath10kMac', result.stderr)

    def test_same_source_and_product_path(self):
        result = self.run_phase(TARGET_BUILD_DIR=str(self.source / 'build/out'))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((self.source / 'build/out' / self.relative).read_bytes(), PAYLOAD)

    def test_project_declares_native_product_and_output(self):
        text = PROJECT.read_text()
        self.assertIn('path = Ath10kMac.kext; sourceTree = BUILT_PRODUCTS_DIR;', text)
        self.assertIn('outputPaths = ("$(TARGET_BUILD_DIR)/$(EXECUTABLE_PATH)")', text)
        self.assertEqual(text.count('ENABLE_USER_SCRIPT_SANDBOXING = NO;'), 2)


if __name__ == '__main__':
    unittest.main()
