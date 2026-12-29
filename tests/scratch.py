"""Scratch installations of TempleOS, so that tests leave your C: alone.

Programs write to their drive as they would on TempleOS (the registry,
high scores, files they make); the test runners give TOSRUN a folder of
their own (--root) with a fresh C:.
"""
import os
import shutil
import subprocess
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOSRUN = os.path.join(ROOT, 'tosrun')

# A TOSRUN that a test starts without --root ends with an error: it would use the C: in your home folder.
os.environ['TOSRUN_ROOT'] = '/tests need --root'


class Drives:
    """with Drives() as d: d.args() are the options that use it, d.dir its C:.

    TempleOS with the patches and without (--no-patch) are two folders:
    TOSRUN changes the patched files of C: to suit each start, and the
    tests run side by side."""

    def __enter__(self):
        self.top = tempfile.mkdtemp(prefix='tosrun-drives-')
        jobs = []
        for name, more in (('patched', []), ('plain', ['--no-patch'])):
            os.mkdir(os.path.join(self.top, name))
            jobs.append(subprocess.Popen([TOSRUN] + self.args(more) + ['--factory-reset'] + more))
        if any([j.wait() for j in jobs]):
            self.__exit__()
            raise SystemExit('tests: could not install TempleOS in ' + self.top)
        self.dir = os.path.join(self.top, 'patched', 'C')
        return self

    def args(self, more=()):
        name = 'plain' if '--no-patch' in more else 'patched'
        return ['--root', os.path.join(self.top, name)]

    def __exit__(self, *exc):
        shutil.rmtree(self.top, ignore_errors=True)
