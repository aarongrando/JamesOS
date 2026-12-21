#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exchange a two-pattern project and compare the audio from both instruments.

Run on its own. Like run_suite.py, this rebuilds the shared host DSP objects.
Each executable links its own DSP before the next build begins.
"""
from array import array
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import sys
import tempfile

import host_target

ROOT = Path(__file__).resolve().parents[1]
PRODUCTS = {'fm1': 'FM-1', 'smk37': 'SMK-37 Pro'}


def build(target):
    subprocess.run([sys.executable, '-B', 'tests/run_plock_project.py'], cwd=ROOT,
                   env=host_target.environment(target, True), check=True, stdout=sys.stderr)
    return ROOT / 'build/plock-project-test' / target / 'test_plock_project'


def compare(programs, directory):
    projects = {}
    for target, program in programs.items():
        path = directory / (target + '.prj')
        result = subprocess.run([program, '--export', path], cwd=ROOT, check=True,
                                stdout=subprocess.PIPE, text=True)
        data = path.read_bytes()
        if not data or f'{PRODUCTS[target]} exported {len(data)} project bytes' not in result.stdout.splitlines():
            raise ValueError(f'{target} did not export the expected project')
        projects[target] = path

    reference = projects['fm1'].read_bytes()
    if projects['smk37'].read_bytes() != reference:
        raise ValueError('The exported projects differ')
    renders = {}
    for source, path in projects.items():
        for player, program in programs.items():
            name = f'{source}-to-{player}'
            pcm = directory / (name + '.pcm')
            subprocess.run([program, '--play', path, pcm], cwd=ROOT, check=True, stdout=sys.stderr)
            renders[name] = pcm.read_bytes()

    audio = renders['fm1-to-fm1']
    for name, render in renders.items():
        if render != audio:
            raise ValueError(f'{name} differs from FM-1 playback')
    if not audio or len(audio) % 8 or not any(audio):
        raise ValueError('Expected non-silent stereo 32-bit PCM')
    samples = array('i', audio)
    return {
        'project_bytes': len(reference),
        'project_sha256': sha256(reference).hexdigest(),
        'identical_renders': list(renders),
        'stereo_frames': len(audio) // 8,
        'sample_min': min(samples),
        'sample_max': max(samples),
        'pcm_byteorder': sys.byteorder,
        'pcm_sha256': sha256(audio).hexdigest(),
    }


if __name__ == '__main__':
    binaries = {target: build(target) for target in PRODUCTS}
    with tempfile.TemporaryDirectory() as tmp:
        print(json.dumps(compare(binaries, Path(tmp)), indent=2))
