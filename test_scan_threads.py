#!/usr/bin/env python3
"""Run under a display (e.g. xvfb-run -a python3 test_scan_threads.py).

Requires GCC, pkg-config, GTK3/CFITSIO development packages, and Python3.
Tests the actual scanner/parser functions extracted verbatim from main.c;
unrelated reduction/UI code is replaced with thread-checking test doubles.
"""
import os
import pathlib
import re
import shlex
import subprocess
import tempfile

repo = pathlib.Path(__file__).resolve().parent
grlog = (repo / 'grql.c').exists()
source = (repo / 'main.c').read_bytes()

def function(data, name):
    pattern = rb'(?m)^(?:static )?[\w *]+\b' + name.encode() + rb'\s*\([^;{}]*\)\s*\{'
    match = re.search(pattern, data)
    assert match, name
    tokens = re.compile(rb'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\x27(?:\\.|[^\x27\\])*\x27|[{}]')
    level = 1
    for token in tokens.finditer(data, match.end()):
        if token.group() == b'{': level += 1
        elif token.group() == b'}': level -= 1
        if not level: return data[match.start():token.end()] + b'\n'
    raise AssertionError(name)

names = ['get_jst_day' if grlog else 'get_hst_day', 'create_lock', 'remove_lock',
         'save_note', 'npcmp', 'printfits', 'printdir', 'scan_complete',
         'thread_scan_command', 'scan_blocks_close', 'start_scan_command']
header = b''
if grlog:
    header += function((repo / 'grql.c').read_bytes(), 'get_cnt')
    header += function(source, 'check_reduced_spectra')
    header += function((repo / 'gui.c').read_bytes(), 'make_date_fromto')
else:
    header += re.search(rb'const SetupEntry setups\[\] = \{[\s\S]*?\n\};', source).group() + b'\n'
    header += function(source, 'select_color')
header += function((repo / 'gui.c').read_bytes(), 'set_fr_e_date')
header += b''.join(function(source, name) for name in names)
env = os.environ.copy()
env.update({'G_DEBUG': 'fatal-warnings', 'GSETTINGS_BACKEND': 'memory', 'NO_AT_BRIDGE': '1', 'TZ': 'UTC'})
def pkg(option):
    return shlex.split(subprocess.check_output(['pkg-config', option, 'gtk+-3.0', 'cfitsio'], env=env, text=True))
with tempfile.TemporaryDirectory(prefix='scan-regression-') as temp:
    temp = pathlib.Path(temp)
    (temp / 'scan_functions.h').write_bytes(header)
    (temp / 'Log').mkdir()
    env['HOME'] = str(temp)
    binary = temp / 'scan-test'
    cmd = [*shlex.split(os.environ.get('CC', 'gcc')), '-DUSE_GTK3', '-g', '-O1', '-fno-common',
           '-Werror=implicit-function-declaration', '-Werror=return-type', '-Werror=format',
           '-I'+str(repo), '-I'+str(temp), *pkg('--cflags'),
           str(repo / 'test_scan_threads.c'), str(repo / 'configfile.c')]
    if grlog: cmd += ['-DTEST_GRLOG']
    for name in ['gtk_entry_set_text', 'gtk_label_set_markup', 'gtk_tree_view_get_model', 'gtk_widget_set_sensitive']:
        cmd += ['-Wl,--wrap='+name]
    cmd += shlex.split(os.environ.get('LDFLAGS', '')) + [*pkg('--libs'), '-lm', '-o', str(binary)]
    subprocess.run(cmd, env=env, check=True)
    for case in ['first-date', 'preserve', 'summit', 'empty', 'missing', 'early', 'bad-header', 'bad-file', 'deferred']:
        subprocess.run([str(binary), case], env=env, check=True, timeout=20)
print(('grlog' if grlog else 'hdslog') + ': all nine scan regressions passed')
