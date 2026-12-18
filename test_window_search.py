#!/usr/bin/env python3
"""python3 test_window_search.py [--reproduce-old | --live]

Requires GTK3 development files and GCC. --live also requires xdotool and an
X display (e.g. xvfb-run -a python3 test_window_search.py --live).
"""
import os
import pathlib
import re
import shlex
import subprocess
import sys
import tempfile

repo=pathlib.Path(__file__).resolve().parent
old='--reproduce-old' in sys.argv; live='--live' in sys.argv
source=(subprocess.check_output(['git','show','33fdcbd:hdsql.c'],cwd=repo)
        if old else (repo/'hdsql.c').read_bytes())
if not old and b'XDO_SEARCH_ERROR' not in source:
    print('SKIP: experimental IRAF controller was reverted; see README recovery note.')
    sys.exit(0)
def function(name):
    match=re.search(rb'(?m)^(?:static )?[\w *]+\b'+name.encode()+rb'\s*\([^;{}]*\)\s*\{',source)
    assert match,name
    tokens=re.compile(rb'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\x27(?:\\.|[^\x27\\])*\x27|[{}]')
    depth=1
    for token in tokens.finditer(source,match.end()):
        if token.group()==b'{': depth+=1
        elif token.group()==b'}': depth-=1
        if not depth: return source[match.start():token.end()]+b'\n'
    raise AssertionError(name)
header=b'#define XDO_SEARCH_ERROR G_MININT\n'+function('get_xdowin')
if not old: header+=function('xdo_error')+function('iraf_quit_tk')
env=os.environ.copy(); env['G_DEBUG']='fatal-warnings'
pkg=lambda flag: shlex.split(subprocess.check_output(['pkg-config',flag,'gtk+-3.0'],env=env,text=True))
with tempfile.TemporaryDirectory(prefix='hdslog-window-search-') as folder:
    folder=pathlib.Path(folder); env['HOME']=str(folder)
    (folder/'window_search_under_test.h').write_bytes(header)
    binary=folder/'test'
    command=['gcc','-DUSE_GTK3','-g','-O1','-fno-common','-Werror=implicit-function-declaration',
             '-Werror=return-type','-Werror=format','-I'+str(repo),'-I'+str(folder),*pkg('--cflags'),
             str(repo/'test_window_search.c'),*shlex.split(env.get('LDFLAGS','')),*pkg('--libs'),'-o',str(binary)]
    if live: command+=['-DLIVE_XDO']
    else:
        command+=['-Wl,--wrap='+n for n in ['gdk_display_get_default','gdk_display_sync','g_spawn_sync','system']]
        if old: command+=['-DREPRODUCE_OLD']
    subprocess.run(command,env=env,check=True)
    cases=['original'] if old else ['live'] if live else ['found','transient','persistent','absent','duplicate','literal','invalid','diagnostic','partial','spawn']
    for case in cases: subprocess.run([str(binary),case],env=env,check=True,timeout=15)
