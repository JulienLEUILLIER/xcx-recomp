"""Native Online-screen hook: its answers on a fake caller for each Online mode, no game window.

    python tests/native_ui/check.py [--sanitize]

Needs clang. The hook sites themselves are checked by tests/hook_sites_test.py.
"""
from pathlib import Path
import argparse, os, subprocess, sys
ROOT = Path(__file__).resolve().parents[2]
WIN = sys.platform == 'win32'; EXE = '.exe' if WIN else ''
CC = os.environ.get('CC', 'clang')
p = argparse.ArgumentParser(); p.add_argument('--sanitize', action='store_true'); a = p.parse_args()
out = ROOT / 'build/native_ui' / ('sanitize' if a.sanitize else 'regular'); out.mkdir(parents=True, exist_ok=True)
flags = ['-O1', '-g', '-std=gnu11', '-Iruntime']
if a.sanitize: flags += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
env = os.environ.copy(); env.update(ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
# The real adapter on its own, with a stand-in online_mode() and a fake caller.
subprocess.run([CC, *flags, ROOT / 'tests/native_ui/adapter.c', ROOT / 'runtime/native_ui_adapter.c',
                '-o', out / ('adapter' + EXE)], cwd=ROOT, env=env, check=True)
subprocess.run([out / ('adapter' + EXE)], cwd=ROOT, env=env, check=True)
