#!/usr/bin/env python3
"""Run the IRAF input guard with real GTK dialogs on an X display.

Requires GCC and GTK3 development files. Example:
    xvfb-run -a python3 test_iraf_input_guard.py
"""
import os
import pathlib
import re
import shlex
import subprocess
import tempfile

repo = pathlib.Path(__file__).resolve().parent
source = (repo / 'hdsql.c').read_text()


def function(name):
    match = re.search(r'(?m)^(?:static )?[\w *]+\b' + name + r'\s*\([^;{}]*\)\s*\{', source)
    assert match, name
    tokens = re.compile(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\x27(?:\\.|[^\x27\\])*\x27|[{}]')
    depth = 1
    for token in tokens.finditer(source, match.end()):
        if token.group() == '{':
            depth += 1
        elif token.group() == '}':
            depth -= 1
        if depth == 0:
            return source[match.start():token.end()] + '\n'
    raise AssertionError(name)


# All six entry points must stop on cancellation before issuing IRAF commands.
for name in ('iraf_obj', 'iraf_ap', 'iraf_flat', 'make_flat', 'iraf_thar', 'iraf_find'):
    assert re.search(r'if\(\(tkid=iraf_quit_tk\(hl\)\)<0\)\s*\{[^}]*return;', function(name)), name
command = re.search(r'"xdotool type[^"\n]*echelle\.apnormalize[^"\n]*"', function('make_flat'))
assert command, 'Flat normalization must explicitly select the echelle task'
assert "\\'apnormalize " not in source, 'Unqualified normalization command remains'

env = os.environ.copy()
env['G_DEBUG'] = 'fatal-warnings'


def pkg(flag):
    return shlex.split(subprocess.check_output(['pkg-config', flag, 'gtk+-3.0'], env=env, text=True))


with tempfile.TemporaryDirectory(prefix='hdslog-input-guard-') as directory:
    directory = pathlib.Path(directory)
    (directory / 'iraf_input_guard_under_test.h').write_text(function('popup_dialog') + function('iraf_quit_tk'))
    binary = directory / 'test'
    subprocess.run(['gcc', '-DUSE_GTK3', '-g', '-O1', '-fno-common',
                    '-Werror=implicit-function-declaration', '-Werror=return-type', '-Werror=format',
                    '-I' + str(repo), '-I' + str(directory), *pkg('--cflags'),
                    str(repo / 'test_iraf_input_guard.c'),
                    *shlex.split(env.get('LDFLAGS', '')), *pkg('--libs'), '-o', str(binary)],
                   env=env, check=True)
    for case in ('no-graphics', 'ready', 'not-ready', 'close-dialog', 'multiple-graphics'):
        subprocess.run([str(binary), case], env=env, check=True, timeout=10)
print('PASS: all six callers stop on cancellation; Flat calls echelle.apnormalize.')
