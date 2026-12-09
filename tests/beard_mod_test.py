"""tools/beard_mod.py without game files: the style counts, the manifest it writes and reads, the environment check and the
game archive reader on a small archive the test builds itself.

Run: python tests/beard_mod_test.py -v
"""
import builtins
import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import beard_mod as bm  # noqa: E402

try:
    from compression import zstd
except ImportError:   # before Python 3.14
    zstd = None


def mesh_line(head='fc121001', tag='U2', offset=4096, stride=16, first=3, last=40, runs='3-17,20,22-40'):
    return 'mesh %s %s %d %d %d %d %s %s %s' % (head, tag, offset, stride, first, last, '11' * stride, '22' * stride, runs)


class Counts(unittest.TestCase):
    def quiet(self, *args):
        with contextlib.redirect_stderr(io.StringIO()) as err:
            return bm.style_lists(*args), err.getvalue()

    def test_counts_inside_the_limits_pass(self):
        (upper, lower), err = self.quiet(2, 5)
        self.assertEqual((upper, lower), (bm.DONORS_UPPER[:2], bm.DONORS_LOWER[:5]))
        self.assertEqual(err, '')

    def test_counts_are_limited_at_both_ends(self):
        (upper, lower), err = self.quiet(-3, 99)
        self.assertEqual(upper, ())
        self.assertEqual(lower, bm.DONORS_LOWER)
        self.assertIn('--upper -3', err)
        self.assertIn('--lower 99', err)

    def test_the_donor_lists_are_as_long_as_the_limits(self):
        self.assertEqual((len(bm.DONORS_UPPER), len(bm.DONORS_LOWER)), (bm.MAX_UPPER, bm.MAX_LOWER))
        self.assertGreaterEqual(min(bm.MAX_UPPER, bm.MAX_LOWER), 3)

    def test_every_head_and_donor_is_a_creator_or_npc_head(self):
        for name in bm.HEADS + bm.DONORS_UPPER + bm.DONORS_LOWER:
            self.assertRegex(name, r'^fc1[1-8]\d{4}$')


class Manifest(unittest.TestCase):
    def test_written_text_reads_back(self):
        last_beard = 'D%d' % bm.MAX_LOWER
        lines = [mesh_line(), mesh_line(head='fc131003', tag=last_beard, first=0, last=0, runs='0')]
        m = bm.parse_manifest(bm.manifest_text(bm.DONORS_UPPER, bm.DONORS_LOWER[:3], lines))
        self.assertEqual((m['version'], m['upper'], m['lower']), (bm.MANIFEST_VERSION, len(bm.DONORS_UPPER), 3))
        self.assertEqual([(x['head'], x['upper'], x['n']) for x in m['meshes']], [('fc121001', True, 2), ('fc131003', False, bm.MAX_LOWER)])
        self.assertEqual(m['meshes'][0]['vertices'], [(3, 17), (20, 20), (22, 40)])
        self.assertEqual((m['meshes'][0]['offset'], m['meshes'][0]['stride']), (4096, 16))

    def test_the_version_line_comes_first_then_the_counts_and_the_mesh_lines(self):
        text = bm.manifest_text(bm.DONORS_UPPER[:1], bm.DONORS_LOWER[:2], [mesh_line()])
        lines = text.splitlines()
        self.assertEqual(lines[0], 'xcx-facial-hair-styles 1')
        self.assertEqual(lines[1:3], ['upper 1', 'lower 2'])
        self.assertTrue(lines[3].startswith('mesh fc121001 U2 4096 16 3 40 '))
        self.assertEqual(lines[4:], ['# upper 1: fc121003', '# lower 1: fc121001', '# lower 2: fc121002'])
        self.assertTrue(text.endswith('\n'))

    def test_a_longer_list_is_cut_to_the_limits(self):
        m = bm.parse_manifest(bm.manifest_text(['a'] * (bm.MAX_UPPER + 5), ['b'] * (bm.MAX_LOWER + 12), []))
        self.assertEqual((m['upper'], m['lower']), (bm.MAX_UPPER, bm.MAX_LOWER))

    def test_a_file_without_the_version_line_reads_as_version_1(self):
        m = bm.parse_manifest('upper %d\nlower %d\n' % (bm.MAX_UPPER, bm.MAX_LOWER) + mesh_line() + '\n# lower 1: fc121001\n')
        self.assertEqual((m['version'], m['upper'], m['lower'], len(m['meshes'])), (1, bm.MAX_UPPER, bm.MAX_LOWER, 1))

    def test_counts_are_limited_when_read(self):
        for text, want in (('upper -3\nlower 99\n', (0, bm.MAX_LOWER)), ('upper 99\nlower -1\n', (bm.MAX_UPPER, 0)), ('upper 0\nlower 0\n', (0, 0))):
            m = bm.parse_manifest(text)
            self.assertEqual((m['upper'], m['lower']), want, text)

    def test_blank_comment_and_unknown_lines_are_skipped(self):
        m = bm.parse_manifest('\n# a note\nupper 2\nsomething else 5\n\nlower 3\n')
        self.assertEqual((m['upper'], m['lower'], m['meshes']), (2, 3, []))

    def test_a_newer_version_is_refused(self):
        with self.assertRaisesRegex(bm.ManifestError, 'line 1: format version 2'):
            bm.parse_manifest('xcx-facial-hair-styles 2\nupper 1\n')

    def test_malformed_lines_are_refused_with_their_line_number(self):
        bad = {
            'upper many': 'line 2',
            'xcx-facial-hair-styles': 'version line',
            'mesh fc121001 U2 4096 16': 'mesh line has 9 fields',
            mesh_line(head='fc999999'): 'not one of the heads',
            mesh_line(tag='U%d' % (bm.MAX_UPPER + 1)): 'not a style',
            mesh_line(tag='D%d' % (bm.MAX_LOWER + 1)): 'not a style',
            mesh_line(tag='X1'): 'not a style',
            mesh_line().replace(' 16 ', ' 0 ', 1): 'not a vertex range',
            mesh_line(stride=bm.MAX_STRIDE + 1): 'not a vertex range',
            mesh_line(first=40, last=3, runs='3-40'): 'not a vertex range',
            mesh_line().replace(' 11', ' zz', 1): 'does not parse',
            mesh_line().replace('1111 ', '11 ', 1): 'must be 16 bytes',
            mesh_line(runs='3-17,20,22-39'): 'ascending runs',
            mesh_line(runs='4-40'): 'ascending runs',
            mesh_line(runs='3-17,10-40'): 'ascending runs',
            mesh_line(runs='3-1-40'): 'does not parse',
        }
        for text, why in bad.items():
            with self.subTest(text=text), self.assertRaisesRegex(bm.ManifestError, why):
                bm.parse_manifest('upper 1\n' + text + '\n')


class CheckMod(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.folder = Path(self.tmp.name)
        self.addCleanup(self.tmp.cleanup)

    def write(self, manifest, files=('fc121001.wimdo', 'fc121001.wismt')):
        (self.folder / bm.MANIFEST_NAME).write_text(manifest)
        (self.folder / 'romfs' / 'chr' / 'fc').mkdir(parents=True, exist_ok=True)
        for name in files:
            (self.folder / 'romfs' / 'chr' / 'fc' / name).write_bytes(b'x')

    def check(self):
        with contextlib.redirect_stdout(io.StringIO()) as out, contextlib.redirect_stderr(io.StringIO()) as err:
            return bm.check_mod(str(self.folder)), out.getvalue(), err.getvalue()

    def test_a_finished_mod_passes(self):
        self.write(bm.manifest_text(bm.DONORS_UPPER[:2], bm.DONORS_LOWER[:1], [mesh_line(tag='U1'), mesh_line(tag='U2'), mesh_line(tag='D1')]))
        code, out, err = self.check()
        self.assertEqual((code, err), (0, ''))
        self.assertIn('format version 1, 2 mustache styles, 1 beard styles, 3 meshes on 1 heads', out)

    def test_every_head_of_a_mod_is_checked(self):
        heads = ('fc121001', 'fc121003', 'fc131002')
        lines = [mesh_line(head=h, tag='U1') for h in heads]
        self.write(bm.manifest_text(bm.DONORS_UPPER[:1], (), lines), files=('fc121001.wimdo', 'fc121001.wismt', 'fc121003.wimdo', 'fc121003.wismt'))
        code, out, err = self.check()
        self.assertEqual(code, 1)
        self.assertIn('3 meshes on 3 heads', out)
        self.assertEqual(err.splitlines(), ['missing: romfs/chr/fc/fc131002.wimdo', 'missing: romfs/chr/fc/fc131002.wismt'])

    def test_a_style_without_a_mesh_fails(self):
        self.write(bm.manifest_text(bm.DONORS_UPPER[:2], (), [mesh_line(tag='U1')]))
        code, _, err = self.check()
        self.assertEqual(code, 1)
        self.assertIn('fc121001 has no mesh line for mustache 2', err)

    def test_a_missing_model_file_fails(self):
        self.write(bm.manifest_text(bm.DONORS_UPPER[:1], (), [mesh_line(tag='U1')]), files=('fc121001.wimdo',))
        code, _, err = self.check()
        self.assertEqual(code, 1)
        self.assertIn('romfs/chr/fc/fc121001.wismt', err)

    def test_no_manifest_and_a_broken_manifest_fail(self):
        self.assertEqual(self.check()[0], 1)
        self.write('upper 1\nmesh nonsense\n')
        code, _, err = self.check()
        self.assertEqual(code, 1)
        self.assertIn('line 2', err)

    def test_a_manifest_without_meshes_fails(self):
        self.write('upper 1\nlower 1\n')
        self.assertEqual(self.check()[0], 1)


class Environment(unittest.TestCase):
    def test_an_old_python_is_named(self):
        with mock.patch.object(sys, 'version_info', (3, 12, 4, 'final', 0)):
            with self.assertRaisesRegex(SystemExit, r'needs Python 3\.14 or newer.*Python 3\.12\.4'):
                bm.check_environment(False)

    @unittest.skipIf(zstd is None, 'Python 3.14 or newer is needed')
    def test_missing_numpy_and_scipy_say_how_to_install_them(self):
        real = builtins.__import__

        def refuse(name, *args, **kwargs):
            if name.split('.')[0] in ('numpy', 'scipy'):
                raise ImportError(name)
            return real(name, *args, **kwargs)
        with mock.patch.object(builtins, '__import__', refuse):
            with self.assertRaisesRegex(SystemExit, r'(?s)needs numpy and scipy.*pip install numpy==.*--smooth 0'):
                bm.check_environment(True)
            bm.check_environment(False)   # --smooth 0 needs neither


@unittest.skipIf(zstd is None, 'Python 3.14 or newer is needed')
class ArchiveReader(unittest.TestCase):
    """A RomFS folder with a three member sts.arh / sts.ard: two stored as they are (of different lengths, so the members start at different
    16 byte steps) and one behind the 0x30 byte xbc1 header with zstd data."""

    RAW = b'plain member bytes'
    LONGER = b'a member of another length' * 3
    PACKED = bytes(range(256)) * 8

    def build(self, folder):
        packed = b'xbc1' + bytes(0x2c) + zstd.compress(self.PACKED)
        members = [('/chr/fc/fc121001.wimdo', self.RAW, 0), ('/chr/fc/fc121001.wismt', packed, len(self.PACKED)), ('/chr/fc/fc121002.wimdo', self.LONGER, 0)]
        arh, ard = b'arh2' + struct.pack('<I', len(members)) + bytes(8), b''
        records = []
        for path, data, unpacked in members:
            records.append((bm.xxh64(path.encode()), len(data), unpacked))
            ard += data + bytes(-len(ard + data) % 16)
        arh += b''.join(struct.pack('<QII', *r) for r in records)
        rom = arh + bytes(-len(arh) % 16)
        files = [dict(path='sts.arh', offset=0, size=len(arh))]
        files.append(dict(path='sts.ard', offset=len(rom), size=len(ard)))
        rom += ard
        (folder / 'romfs.bin').write_bytes(rom)
        (folder / 'index.json').write_text(json.dumps(dict(files=files)))

    def test_both_kinds_of_member_are_read(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.build(Path(tmp))
            arc = bm.Archive(tmp)
            try:
                self.assertEqual(arc.get('/chr/fc/fc121001.wimdo'), self.RAW)
                self.assertEqual(arc.get('/chr/fc/fc121001.wismt'), self.PACKED)
                self.assertEqual(arc.get('/chr/fc/fc121002.wimdo'), self.LONGER)
                with self.assertRaises(KeyError):
                    arc.get('/chr/fc/fc121003.wimdo')
            finally:
                arc.close()   # Windows can't delete a folder with an open file

    def test_a_member_count_the_file_cannot_hold_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.build(Path(tmp))
            rom = bytearray((Path(tmp) / 'romfs.bin').read_bytes())
            struct.pack_into('<I', rom, 4, 1 << 20)
            (Path(tmp) / 'romfs.bin').write_bytes(rom)
            with self.assertRaisesRegex(SystemExit, r'sts\.arh that does not hold the 1048576 members'):
                bm.Archive(tmp)

    def test_a_member_cut_short_by_the_file_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.build(Path(tmp))
            rom = Path(tmp) / 'romfs.bin'
            rom.write_bytes(rom.read_bytes()[:-8])
            arc = bm.Archive(tmp)
            try:
                with self.assertRaisesRegex(SystemExit, r'ends inside /chr/fc/fc121002\.wimdo'):
                    arc.get('/chr/fc/fc121002.wimdo')
            finally:
                arc.close()

    def test_a_folder_that_is_not_a_romfs_gets_a_plain_message(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaisesRegex(SystemExit, r'not an extracted RomFS folder.*index\.json and romfs\.bin'):
                bm.Archive(tmp)
            (Path(tmp) / 'romfs.bin').write_bytes(b'')
            (Path(tmp) / 'index.json').write_text(json.dumps(dict(files=[])))
            with self.assertRaisesRegex(SystemExit, r'no sts\.arh and sts\.ard'):
                bm.Archive(tmp)


class WriteMod(unittest.TestCase):
    """The runtime knows a facial hair mod by its manifest, so the folder has one at every moment and it never describes heads that are not there:
    a manifest without styles goes first, the finished one replaces it last. build_head and fit_manifest read game models; the tests stand in for them."""

    HEADS = bm.HEADS[:3]

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.folder = Path(self.tmp.name)
        self.addCleanup(self.tmp.cleanup)
        self.manifest = self.folder / bm.MANIFEST_NAME
        self.generation = b'first'
        self.fail_head = None
        self.fail_manifest_of = None
        self.seen = []   # the manifest's text each time a head is built
        for target, fake in (('build_head', self.build_head), ('fit_manifest', self.fit_manifest)):
            patcher = mock.patch.object(bm, target, fake)
            patcher.start()
            self.addCleanup(patcher.stop)

    def build_head(self, head, donors, upper, lower, cfg):
        self.seen.append(self.manifest.read_text() if self.manifest.exists() else None)
        if head == self.fail_head:
            raise RuntimeError('cannot build ' + head)
        return self.generation + b' wimdo of ' + head.encode(), self.generation + b' wismt of ' + head.encode(), 'stand-in'

    def fit_manifest(self, name, wimdo_path, wismt_path):
        if name == self.fail_manifest_of:
            raise RuntimeError('cannot read ' + name)
        return [mesh_line(head=name, tag='U1')]

    def write(self):
        donors = {h: h for h in bm.HEADS}   # the stand-in build_head takes the head's name where the tool passes its model
        with contextlib.redirect_stdout(io.StringIO()):
            bm.write_mod(str(self.folder), self.HEADS, donors, bm.DONORS_UPPER[:1], (), bm.Placement())

    def head_files(self):
        return sorted(p.name for p in (self.folder / 'romfs' / 'chr' / 'fc').iterdir())

    def assert_no_styles(self):
        """The manifest is there, says upper 0 and lower 0 and lists no mesh; the folder holds nothing else but the heads."""
        self.assertEqual(bm.parse_manifest(self.manifest.read_text()), dict(version=1, upper=0, lower=0, meshes=[]))
        self.assertEqual(sorted(p.name for p in self.folder.iterdir()), ['facial-hair-styles.txt', 'romfs'])

    def test_a_finished_run_has_every_head_and_a_manifest_that_lists_them(self):
        self.write()
        self.assertEqual(self.head_files(), sorted('%s.%s' % (h, e) for h in self.HEADS for e in ('wimdo', 'wismt')))
        m = bm.parse_manifest(self.manifest.read_text())
        self.assertEqual((m['upper'], m['lower']), (1, 0))
        self.assertEqual([x['head'] for x in m['meshes']], list(self.HEADS))
        self.assertEqual(sorted(p.name for p in self.folder.iterdir()), ['facial-hair-styles.txt', 'romfs'])

    def test_a_manifest_without_styles_is_there_before_the_first_head_is_built(self):
        self.write()
        placeholder = bm.manifest_text((), (), [])
        self.assertEqual(self.seen, [placeholder] * len(self.HEADS))
        self.assertEqual(placeholder, 'xcx-facial-hair-styles 1\nupper 0\nlower 0\n')

    def test_a_failure_after_the_heads_leaves_the_manifest_without_styles(self):
        self.fail_manifest_of = self.HEADS[-1]
        with self.assertRaisesRegex(RuntimeError, 'cannot read'):
            self.write()
        self.assertEqual(len(self.head_files()), 2 * len(self.HEADS))
        self.assert_no_styles()

    def test_a_failure_while_writing_the_final_manifest_leaves_the_placeholder_and_no_temporary_file(self):
        real = bm.manifest_text
        with mock.patch.object(bm, 'manifest_text', side_effect=[real((), (), []), RuntimeError('disk full')]):
            with self.assertRaisesRegex(RuntimeError, 'disk full'):
                self.write()
        self.assert_no_styles()

    def test_a_failure_while_replacing_the_manifest_leaves_the_old_one(self):
        self.write()
        finished = self.manifest.read_text()
        with mock.patch.object(bm.os, 'replace', side_effect=OSError('locked')):
            with self.assertRaisesRegex(OSError, 'locked'):
                bm.write_manifest(str(self.folder), 'something else\n')
        self.assertEqual(self.manifest.read_text(), finished)
        self.assertEqual(sorted(p.name for p in self.folder.iterdir()), ['facial-hair-styles.txt', 'romfs'])

    def test_a_failing_rerun_does_not_leave_the_old_manifest_next_to_new_heads(self):
        self.write()
        self.assertEqual(bm.parse_manifest(self.manifest.read_text())['upper'], 1)
        self.generation, self.fail_head = b'second', self.HEADS[1]
        with self.assertRaisesRegex(RuntimeError, 'cannot build'):
            self.write()
        self.assert_no_styles()
        first = (self.folder / 'romfs' / 'chr' / 'fc' / (self.HEADS[0] + '.wimdo')).read_bytes()
        self.assertTrue(first.startswith(b'second'))

    def test_a_rerun_that_fails_on_its_first_head_does_not_keep_the_old_manifest_either(self):
        self.write()
        self.fail_head = self.HEADS[0]
        with self.assertRaises(RuntimeError):
            self.write()
        self.assert_no_styles()

    def test_a_good_rerun_replaces_the_manifest(self):
        self.write()
        self.generation = b'second'
        self.write()
        self.assertEqual([x['head'] for x in bm.parse_manifest(self.manifest.read_text())['meshes']], list(self.HEADS))
        self.assertTrue((self.folder / 'romfs' / 'chr' / 'fc' / (self.HEADS[2] + '.wismt')).read_bytes().startswith(b'second'))


class Command(unittest.TestCase):
    def run_main(self, *argv):
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as err:
            try:
                return bm.main(list(argv)), err.getvalue()
            except SystemExit as e:
                return e.code, err.getvalue()

    def test_building_needs_romfs_and_out(self):
        code, err = self.run_main('--out', 'x')
        self.assertEqual(code, 2)
        self.assertIn('--romfs and --out are needed', err)

    def test_unknown_heads_are_named_before_any_file_is_read(self):
        code, err = self.run_main('--romfs', 'nowhere', '--out', 'x', '--heads', 'fc111002,fc999999')
        self.assertEqual(code, 2)
        self.assertIn('--heads takes some of', err)

    def test_heads_without_the_one_that_locates_the_manifest_are_refused_before_any_file_is_read(self):
        self.assertIn(bm.ANCHOR_HEAD, bm.HEADS)
        for heads in ('fc121001', 'fc121001,fc131003', ','.join(bm.HEADS[1:])):
            with self.subTest(heads=heads):
                code, err = self.run_main('--romfs', 'nowhere', '--out', 'x', '--heads', heads)
                self.assertEqual(code, 2)
                self.assertIn('--heads must include fc111002', err)
                self.assertIn('beside chr/fc/fc111002.wimdo', err)

    def make_heads(self, folder, names, ext=('wimdo', 'wismt')):
        fc = Path(folder, 'romfs', 'chr', 'fc')
        fc.mkdir(parents=True)
        for name in names:
            for e in ext:
                (fc / ('%s.%s' % (name, e))).write_bytes(b'x')

    def test_other_heads_of_the_folder_are_found_by_either_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual(bm.other_heads(tmp, bm.HEADS), [])   # no romfs folder yet
            self.make_heads(tmp, bm.HEADS[1:3])
            Path(tmp, 'romfs', 'chr', 'fc', bm.HEADS[4] + '.wismt').write_bytes(b'x')   # a head with only one of its two files counts too
            Path(tmp, 'romfs', 'chr', 'fc', 'fc999999.wimdo').write_bytes(b'x')   # not one of the tool's heads
            self.assertEqual(bm.other_heads(tmp, [bm.ANCHOR_HEAD]), [bm.HEADS[1], bm.HEADS[2], bm.HEADS[4]])
            self.assertEqual(bm.other_heads(tmp, [bm.ANCHOR_HEAD, bm.HEADS[2]]), [bm.HEADS[1], bm.HEADS[4]])
            self.assertEqual(bm.other_heads(tmp, bm.HEADS), [])

    def test_a_partial_run_over_a_folder_with_other_heads_is_refused_before_any_file_is_read(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.make_heads(tmp, ('fc121001', 'fc131003'), ext=('wimdo',))
            code, err = self.run_main('--romfs', 'nowhere', '--out', tmp, '--heads', 'fc111002')
            self.assertEqual(code, 2)
            self.assertIn('already holds fc121001, fc131003', err)
            self.assertIn('List all the heads of the mod in --heads', err)
            self.assertEqual(sorted(p.name for p in Path(tmp, 'romfs', 'chr', 'fc').iterdir()), ['fc121001.wimdo', 'fc131003.wimdo'])   # nothing was written
            code, err = self.run_main('--romfs', 'nowhere', '--out', tmp, '--heads', 'fc111002,fc121001,fc131003')   # the same heads and more is fine: it goes on to read the game
            self.assertNotIn('already holds', err)

    def test_no_style_at_all_is_refused(self):
        code, err = self.run_main('--romfs', 'a', '--out', 'b', '--upper', '-1', '--lower', '0')
        self.assertEqual(code, 2)
        self.assertIn('no style to build', err)

    def test_subdivide_is_bounded(self):
        code, err = self.run_main('--romfs', 'a', '--out', 'b', '--subdivide', '9')
        self.assertEqual(code, 2)
        self.assertIn('invalid choice', err)

    def test_placement_numbers_outside_their_range_are_refused(self):
        # option, a value below its range, a value above it
        for option, low, high in (('--wrap', '-0.001', '0.5'), ('--wrap-clear', '-1', '0.1'), ('--smooth', '-1e-5', '2'), ('--smooth-fix', '-0.1', '1'),
                                  ('--end-trim', '-0.004', '1'), ('--beard-shrink', '0.1', '9'), ('--beard-drop', '-1', '1'), ('--rear-rise', '-0.01', '1')):
            for value in (low, high, 'nan', 'inf', 'a lot'):
                with self.subTest(option=option, value=value):
                    code, err = self.run_main('--romfs', 'a', '--out', 'b', option, value)
                    self.assertEqual(code, 2)
                    self.assertRegex(err, r'outside|not a number')

    def test_the_default_placement_is_inside_every_range(self):
        # the default of every ranged option passes the check its own option applies
        for option in ('--wrap', '--wrap-clear', '--smooth', '--smooth-fix', '--end-trim', '--beard-shrink', '--beard-drop', '--rear-rise'):
            with self.subTest(option=option):
                default = getattr(bm.Placement(), option[2:].replace('-', '_'))
                code, err = self.run_main('--check', 'nowhere', option, repr(default))
                self.assertEqual(code, 1, err)   # parsed; the folder does not exist

    def test_a_finished_build_says_it_is_not_switched_on(self):
        note = bm.finish_note('mods/beards')
        self.assertIn('mods/beards', note)
        self.assertIn('not switched on', note)
        self.assertIn('romfs-enabled.txt', note)
        self.assertIn('--avatar-hair-hook', note)
        self.assertIn('ignores the heads', note)

    def test_a_file_that_is_not_a_model_is_named(self):
        with self.assertRaisesRegex(SystemExit, r'fc111002\.wimdo is not a version 10040 model'):
            bm.Head('fc111002', b'RIFF' + bytes(60), b'')

    def test_a_model_without_its_vertex_block_is_named(self):
        wimdo = b'DMXM' + struct.pack('<I', 10040) + bytes(60)
        for wismt in (b'', b'no block in here at all, and no more of it than this', b'xbc1' + bytes(40), b'xbc1' + struct.pack('<4I', 1, 8, 4, 0) + bytes(28) + b'junk'):
            with self.subTest(wismt=wismt[:12]), self.assertRaisesRegex(SystemExit, r'fc111002\.wismt'):
                bm.Head('fc111002', wimdo, wismt)

    def test_check_mode_runs_without_game_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            code, _ = self.run_main('--check', tmp)
        self.assertEqual(code, 1)


if __name__ == '__main__':
    unittest.main()
