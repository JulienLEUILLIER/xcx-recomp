"""host.native_ui.register through the production Lua runtime."""
from pathlib import Path
import os, re, shutil, subprocess, tempfile, unittest

REGISTER = 'host.native_ui.register{version=1,online_entry=true}'
ROOT = Path(__file__).resolve().parents[2]


class Registration(unittest.TestCase):
    def run_mod(self, code, steps=(), unsupported=False, event='', second=''):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp); mods = root / 'mods'; settings = root / 'settings'; mods.mkdir(); settings.mkdir()
            (mods / 'enabled.txt').write_text('alpha\n' + ('beta\n' if second else ''))
            for owner, extra in [('alpha', code), ('beta', second)]:
                if owner == 'beta' and not second:
                    continue
                p = mods / owner; p.mkdir()
                (p / 'mod.ini').write_text(f'id={owner}\nname={owner}\nversion=0.1.0\napi=1\nlanguage=lua55-basic-v1\nrequires=\n')
                (p / 'main.lua').write_text(
                    "return {init=function() host.settings.register{version=1,id='page',title='Page',fields={{id='flag',label='Flag',type='bool',default=false}},"
                    "actions={{id='host',label='Host'}}};" + extra + " end,"
                    "events={['host.started']=function() " + event + " end,['ui.action']=function() end},shutdown=function() end}")
            env = os.environ.copy()
            if unsupported:
                env['NATIVE_TEST_UNSUPPORTED'] = '1'
            r = subprocess.run([os.environ['NATIVE_TEST_EXE'], str(mods), str(settings), *steps], env=env, capture_output=True, text=True, timeout=6)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr); self.assertEqual(r.stderr, '')
            return r.stdout

    def test_online_entry(self):
        out = self.run_mod('assert(' + REGISTER + ')')
        self.assertIn('features 1', out); self.assertNotIn(' error ', out)

    def test_unknown_version_and_empty_request(self):
        out = self.run_mod('local ok,why=host.native_ui.register{version=2,online_entry=true};assert(not ok and why=="unsupported")')
        self.assertIn('features 0', out); self.assertNotIn(' error ', out)
        out = self.run_mod('host.native_ui.register{version=1}')
        self.assertIn('alpha error init', out); self.assertIn('features 0', out)
        out = self.run_mod('host.native_ui.register{version=1,online_entry=false}')
        self.assertIn('alpha error init', out); self.assertIn('features 0', out)

    def test_invalid_values(self):
        for call in ('online_entry="yes"', 'online_entry=1'):
            out = self.run_mod('host.native_ui.register{version=1,' + call + '}')
            self.assertIn('alpha error init', out, call); self.assertIn('features 0', out, call)

    def test_unsupported_build(self):
        out = self.run_mod('local ok,why=' + REGISTER + ';assert(not ok and why=="unsupported")', unsupported=True)
        self.assertNotIn(' error ', out); self.assertIn('features 0', out)

    def test_only_one_owner(self):
        out = self.run_mod('assert(' + REGISTER + ')', second='local ok,why=' + REGISTER + ';assert(not ok and why=="full")')
        self.assertNotIn(' error ', out); self.assertIn('features 1', out)

    def test_registration_after_init_unavailable(self):
        out = self.run_mod('', event='local ok,why=' + REGISTER + ';assert(not ok and why=="unavailable")')
        self.assertNotIn(' error ', out); self.assertIn('features 0', out)

    def test_documented_snippet_registers(self):
        with tempfile.TemporaryDirectory() as tmp:
            t = Path(tmp); mods = t / 'mods'; shutil.copytree(ROOT / 'examples/mods/hello', mods / 'hello'); (mods / 'enabled.txt').write_text('hello\n'); settings = t / 'settings'; settings.mkdir()
            snippet = re.search(r'```lua\n(.*?)```', (ROOT / 'docs/mods/05-native-ui-hooks.md').read_text(), re.S)[1]
            source = mods / 'hello/main.lua'
            self.assertIn("host.ui.status('Choose Say hello.')", source.read_text())
            source.write_text(source.read_text().replace("host.ui.status('Choose Say hello.')", snippet + "\n  host.ui.status('Choose Say hello.')"))
            r = subprocess.run([os.environ['NATIVE_TEST_EXE'], str(mods), str(settings)], capture_output=True, text=True, timeout=6)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr); self.assertEqual(r.stderr, ''); self.assertNotIn(' error ', r.stdout); self.assertIn('features 1', r.stdout)


if __name__ == '__main__':
    unittest.main()
