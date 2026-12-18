#!/usr/bin/env python3
"""Run: xvfb-run -a python3 test_batch_wait.py [--reproduce-old]

Requires GCC, pkg-config and GTK3 development files. Tests actual wait,
selection and Obj/Flat dispatch functions with a delayed fake IRAF transport.
This does not replace an end-to-end test with the workstation's IRAF/xgterm.
"""
import os
import pathlib
import re
import shlex
import subprocess
import sys
import tempfile

repo=pathlib.Path(__file__).resolve().parent
old='--reproduce-old' in sys.argv
source=(subprocess.check_output(['git','show','c7336eb:hdsql.c'],cwd=repo)
        if old else (repo/'hdsql.c').read_bytes())
if not old and b'send_iraf_and_wait' not in source:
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
header=re.search(rb'typedef struct \{\n  GtkWidget \*dialog;[\s\S]*?\} FileWaitData;',source).group()+b'\n'
names=['check_file','wait_for_file'] if old else ['check_file','wait_for_output','wait_for_file',
    'send_iraf_and_wait','get_cnt','iraf_obj','ql_obj_foreach','plot_last_result',
    'synchronize_iraf','ql_run_selection','iraf_flat','ql_flat_foreach']
if not old:
    header+=b'typedef void (*QlSelectionFunc)(GtkTreeModel *, GtkTreePath *, GtkTreeIter *, gpointer);\n'
    header+=function('run_command')
header+=b''.join(function(n) for n in names)
env=os.environ.copy()
env.update({'G_DEBUG':'fatal-warnings','GSETTINGS_BACKEND':'memory','NO_AT_BRIDGE':'1'})
pkg=lambda flag: shlex.split(subprocess.check_output(['pkg-config',flag,'gtk+-3.0'],env=env,text=True))
with tempfile.TemporaryDirectory(prefix='hdslog-batch-test-') as folder:
    folder=pathlib.Path(folder); env['HOME']=str(folder)
    (folder/'batch_wait_under_test.h').write_bytes(header)
    binary=folder/'batch-test'
    command=['gcc','-g','-O1','-DUSE_GTK3','-fno-common','-Werror=implicit-function-declaration',
             '-Werror=return-type','-Werror=format','-I'+str(repo),'-I'+str(folder),*pkg('--cflags'),
             str(repo/'test_batch_wait.c'),str(repo/'gtkut.c'),*shlex.split(env.get('LDFLAGS','')),
             *pkg('--libs'),'-o',str(binary)]
    if old: command+=['-DREPRODUCE_OLD']
    subprocess.run(command,env=env,check=True)
    cases=['early-file'] if old else ['red','blue','flat','reuse','snapshot','queue-cancel','cancel','missing','send-failure','empty','old-plot','old-plot-cancel']
    for case in cases: subprocess.run([str(binary),case],env=env,check=True,timeout=10)
print('Original early-return condition reproduced.' if old else 'All twelve batch regressions passed.')
