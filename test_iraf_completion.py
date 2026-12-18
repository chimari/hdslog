#!/usr/bin/env python3
"""Verify the completion-marker syntax with a real, separate IRAF CL process.

Run: python3 test_iraf_completion.py
Set IRAFCL to a different launcher path if required. Uses a temporary HOME.
"""
import os
import pathlib
import shlex
import subprocess
import tempfile
import time

env=os.environ.copy()
launcher=shlex.split(env.get('IRAFCL','irafcl'))
with tempfile.TemporaryDirectory(prefix='hdslog-iraf-marker-') as folder:
    folder=pathlib.Path(folder)
    output=folder/'output'; marker=folder/'marker'
    task=folder/'qldemo.cl'; script=folder/'test.cl'
    task.write_text('procedure qldemo (input_id)\nstring input_id {prompt="Frame"}\n'
                    f'begin\nprint (input_id, > "{output}")\npause (1)\nbye\nend\n')
    script.write_text('task $pause = "$/usr/bin/sleep"\n'
                      f'task qldemo = "{task}"\n'
                      f'qldemo 101; print ("hdslog done", > "{marker}")\nlogout\n')
    env.update({'HOME':str(folder),'TERM':env.get('TERM','xterm')})
    with (folder/'iraf.log').open('w+') as log:
        process=subprocess.Popen([*launcher,'-f',str(script)],env=env,
                                 stdout=log,stderr=subprocess.STDOUT)
        try:
            deadline=time.monotonic()+10
            while not output.exists() and process.poll() is None and time.monotonic()<deadline:
                time.sleep(.01)
            assert output.exists(), 'IRAF did not create the early output'
            assert not marker.exists(), 'Completion was signalled before the delayed task returned'
            assert process.wait(timeout=10)==0
            assert marker.exists(), 'IRAF did not execute the completion statement'
            assert marker.stat().st_mtime-output.stat().st_mtime>.8
        except Exception:
            log.seek(0); print(log.read()); raise
        finally:
            if process.poll() is None:
                process.terminate(); process.wait(timeout=5)
print('PASS: IRAF creates the output first and the marker only after the task returns.')
