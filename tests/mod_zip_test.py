"""The F1 Mods tab's library install, runtime/mod_zip.c mod_zip_unpack_romfs, through tests/mod_zip_check.c on zips
built here: game files below the romfs folder go to romfs/, the mod's own files (MOD_ROOT: mod.json, cheats/) from the
folder that holds the romfs folder go beside it in the game's spelling, as Setup's planner (installer/mod_layout.py)
places them; a zip with several romfs folders keeps none; root files alone are no mod; the same file twice in any case,
unsafe names and links refuse the zip. Each case that installs is checked against installer/mod_layout.py's plan of
the same names. No game files.

    python tests/mod_zip_test.py -v       (needs clang: MSYS2 UCRT64, or XCX_CLANG=<path to clang>; it skips without
                                           one, unless XCX_REQUIRE_CLANG=1 makes that a failure)
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from installer import mod_layout  # noqa: E402
from installer.archive import Member  # noqa: E402


def clang():
    # XCX_CLANG may be a path or a name on PATH (CI's Linux job gives just 'clang')
    found = (shutil.which(os.environ.get('XCX_CLANG', '')) or os.environ.get('XCX_CLANG') or shutil.which('clang')
             or ('C:/msys64/ucrt64/bin/clang.exe' if os.name == 'nt' else None))
    return found if found and Path(found).is_file() else None


class ModZip(unittest.TestCase):
    exe = None

    @classmethod
    def setUpClass(cls):
        cc = clang()
        if not cc:
            return
        work = ROOT / 'build' / 'test' / 'mod_zip'
        work.mkdir(parents=True, exist_ok=True)
        exe = work / ('mod_zip_check.exe' if os.name == 'nt' else 'mod_zip_check')
        cls.env = dict(os.environ)
        if os.name == 'nt':
            cls.env['PATH'] = str(Path(cc).parent) + os.pathsep + cls.env.get('PATH', '')
        subprocess.run([cc, '-O1', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT / 'runtime'),
                        str(ROOT / 'tests' / 'mod_zip_check.c'), str(ROOT / 'runtime' / 'mod_zip.c'),
                        '-o', str(exe)], check=True, env=cls.env)
        cls.exe = exe

    def setUp(self):
        if self.exe is None:
            if os.environ.get('XCX_REQUIRE_CLANG'):   # CI: a skip would be a pass that tested nothing
                self.fail('no clang (XCX_CLANG)')
            self.skipTest('no clang')
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, True)

    def unpack(self, entries):
        """entries: names (a file holding its own name; a name ending in '/' a folder entry) or (name, data, how)
        with how 'deflate', 'stored', 'link' or 'raw' (the name kept as given, backslashes too). Returns (output of
        the unpacker, {path below the mod folder: bytes})."""
        z = self.tmp / 'mod.zip'
        with zipfile.ZipFile(z, 'w') as f:
            for e in entries:
                name, data, how = (e, e.encode(), 'deflate') if isinstance(e, str) else e
                info = zipfile.ZipInfo(name)
                if how == 'raw':
                    info.filename = name   # ZipInfo turns os.sep into '/' on Windows
                info.compress_type = zipfile.ZIP_STORED if how == 'stored' else zipfile.ZIP_DEFLATED
                if how == 'link':
                    info.external_attr = 0o120777 << 16
                if name.endswith('/'):
                    info.external_attr = 0o40755 << 16 | 0x10
                    data = b''
                f.writestr(info, data)
        out = self.tmp / 'out'
        if out.exists():
            shutil.rmtree(out)
        out.mkdir()
        r = subprocess.run([str(self.exe), str(z), str(out)], capture_output=True, text=True, env=self.env)
        self.assertEqual(r.returncode, 0, r.stderr)
        got = {p.relative_to(out).as_posix(): p.read_bytes() for p in out.rglob('*') if p.is_file()}
        return r.stdout.strip(), got

    def installs(self, names, want):
        """names unpack to exactly want ({path: the member name whose data it holds}), as Setup would place them."""
        said, got = self.unpack(names)
        self.assertEqual(said, 'ok')
        self.assertEqual(got, {path: name.encode() for path, name in want.items()})
        files = [n for n in names if not n.endswith('/')]
        p = mod_layout.plan([Member(n, 'file', 1, True) for n in files] +
                            [Member(n.rstrip('/'), 'dir', 0, True) for n in names if n.endswith('/')])
        setup = {'romfs/' + g: n for n, g in p.files.items()} | {r: n for n, r in p.root_files.items()}
        self.assertEqual(setup, want, "Setup's planner places them differently")

    def refuses(self, entries, why):
        said, _ = self.unpack(entries)
        self.assertEqual(said, 'error: ' + why)

    def test_root_files_beside_top_romfs(self):
        self.installs(['romfs/bdat/a.bdat', 'mod.json', 'cheats/EC4E.txt', 'readme.txt', 'exefs/main.npdm'],
                      {'romfs/bdat/a.bdat': 'romfs/bdat/a.bdat', 'mod.json': 'mod.json',
                       'cheats/EC4E.txt': 'cheats/EC4E.txt'})

    def test_nested_folder_any_case(self):
        # the mod's folder is the parent of the romfs folder; the entries get the game's spelling, the rest stays
        self.installs(['Region Mod/v2/romfs/bdat/a.bdat', 'Region Mod/v2/Mod.JSON', 'Region Mod/v2/Cheats/Sub/X.txt',
                       'Region Mod/mod.json', 'Region Mod/v2/cheats/'],
                      {'romfs/bdat/a.bdat': 'Region Mod/v2/romfs/bdat/a.bdat', 'mod.json': 'Region Mod/v2/Mod.JSON',
                       'cheats/Sub/X.txt': 'Region Mod/v2/Cheats/Sub/X.txt'})

    def test_romfs_folder_in_two_cases_is_one(self):
        self.installs(['Mod/romfs/bdat/a.bdat', 'mod/ROMFS/bdat/b.bdat', 'MOD/mod.json'],
                      {'romfs/bdat/a.bdat': 'Mod/romfs/bdat/a.bdat', 'romfs/bdat/b.bdat': 'mod/ROMFS/bdat/b.bdat',
                       'mod.json': 'MOD/mod.json'})

    def test_loader_layout(self):
        self.installs(['romfs/mod/bdat/a.bdat', 'mod.json', 'romfs/mod.json'],
                      {'romfs/bdat/a.bdat': 'romfs/mod/bdat/a.bdat', 'romfs/mod.json': 'romfs/mod.json',
                       'mod.json': 'mod.json'})

    def test_several_romfs_folders_keep_no_root(self):
        self.installs(['v1/romfs/bdat/a.bdat', 'v2/romfs/bdat/b.bdat', 'v1/mod.json', 'v2/cheats/x.txt'],
                      {'romfs/bdat/a.bdat': 'v1/romfs/bdat/a.bdat', 'romfs/bdat/b.bdat': 'v2/romfs/bdat/b.bdat'})

    def test_root_files_elsewhere_are_left_out(self):
        # not beside the romfs folder, a 'cheats' file rather than a folder, a folder entry alone
        self.installs(['Mod/romfs/bdat/a.bdat', 'mod.json', 'docs/mod.json', 'Mod/cheats', 'Mod/romfs.txt'],
                      {'romfs/bdat/a.bdat': 'Mod/romfs/bdat/a.bdat'})

    def test_stored_and_backslash_names(self):
        said, got = self.unpack([('Mod\\romfs\\bdat\\a.bdat', b'A', 'raw'), ('Mod\\mod.json', b'{}', 'raw'),
                                 ('Mod/Cheats/x.txt', b'C', 'stored')])
        self.assertEqual(said, 'ok')
        self.assertEqual(got, {'romfs/bdat/a.bdat': b'A', 'mod.json': b'{}', 'cheats/x.txt': b'C'})

    def test_root_files_alone_are_no_mod(self):
        self.refuses(['mod.json', 'cheats/x.txt'], 'the zip has no romfs folder, so it holds no game files')

    def test_same_root_file_twice(self):
        self.refuses(['romfs/bdat/a.bdat', 'mod.json', 'MOD.json'], 'the zip has the same file twice')
        self.refuses(['romfs/bdat/a.bdat', 'cheats/x.txt', 'Cheats/X.txt'], 'the zip has the same file twice')
        self.refuses(['romfs/bdat/a.bdat', 'ROMFS/bdat/A.bdat'], 'the zip has the same file twice')

    def test_unsafe_entries(self):
        self.refuses(['romfs/bdat/a.bdat', '../mod.json'], 'the zip has an unsafe entry')
        self.refuses(['romfs/bdat/a.bdat', ('cheats/x.txt', b'/etc/passwd', 'link')], 'the zip has an unsafe entry')
        self.refuses(['romfs/bdat/a.bdat', ('C:/mod.json', b'x', 'raw')], 'the zip has an unsafe entry')

    def test_zip_without_root_files_unchanged(self):
        self.installs(['Mod/romfs/chr/np/a.wimdo', 'Mod/readme.md'],
                      {'romfs/chr/np/a.wimdo': 'Mod/romfs/chr/np/a.wimdo'})


if __name__ == '__main__':
    unittest.main()
