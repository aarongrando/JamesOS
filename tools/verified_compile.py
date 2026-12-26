# SPDX-License-Identifier: GPL-3.0-only
"""Reuse a matched native compiler + machine verifier pair before any R3 scheduling.

The compiler's own saved preprocessor output must match the lookup input.
Each command keeps just its latest revision. Missing, damaged or unwritable
cache entries cost a rebuild. Release and other uncached builds use no entries.
"""
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import threading
import zipfile
import zlib
from functools import lru_cache
from pathlib import Path

_lock = threading.Lock()


@lru_cache(None)
def _compiler(driver):
    # pi32v2/bin/clang is a shell launcher. Fingerprint the actual LLVM binary too.
    h = hashlib.sha256()
    for path in (driver, driver.parents[2] / 'llvm/bin/clang', Path(__file__)):
        with path.open('rb') as stream:
            for block in iter(lambda: stream.read(1024 * 1024), b''):
                h.update(block)
    return h.digest()


def _entry(cmd, root, verified, directory):
    src = Path(cmd[cmd.index('-c') + 1])
    driver = Path(cmd[0])
    # The two resources.cc units share the same -save-temps filenames.
    if (src.suffix not in ('.c', '.cc') or src.name == 'resources.cc' or
            '-save-temps=obj' not in cmd or not driver.is_absolute() or
            not str(driver).endswith('/pi32v2/bin/clang') or
            any(f.startswith(('@', '-g', '-fprofile', '-fplugin', '-flto', '-include-pch',
                              '-fmodules', '-M', '-Xclang', '--config')) for f in cmd)):
        return None
    i = cmd.index('-o')
    obj = root / cmd[i + 1]
    pre = [a for a in cmd[:i] + cmd[i + 2:] if a not in ('-c', '-save-temps=obj')]
    result = subprocess.run([*pre, '-E', '-Wno-unused-command-line-argument', '-Werror=date-time'],
                            cwd=root, capture_output=True)
    if result.returncode or result.stderr or not result.stdout:
        return None
    # A build number affects only units that actually see it after preprocessing.
    flags = [a for a in cmd if not a.startswith(('-DFELUCCA_ID=', '-DAPP_VER='))]
    slot = hashlib.sha256(json.dumps(flags).encode()).hexdigest()
    with _lock:
        compiler = _compiler(driver)
    key = hashlib.sha256(compiler + slot.encode() + result.stdout).hexdigest().encode()
    ext = '.i' if src.suffix == '.c' else '.ii'
    files = {}
    for label, output in (('app', obj), ('verify', verified)):
        files[label + '.o'] = output
        for suffix in (ext, '.bc', '.s'):
            files[label + suffix] = output.parent / (src.stem + suffix)
    return Path(directory) / (slot + '.zip'), key, files, result.stdout


def _proof(key, data):
    h = hashlib.sha256(key)
    for blob in data.values():
        h.update(hashlib.sha256(blob).digest())
    return h.hexdigest().encode()


def _restore(entry):
    path, key, files, pre = entry
    try:
        with zipfile.ZipFile(path) as archive:
            if not archive.comment.startswith(key) or archive.namelist() != [*files, 'warnings']:
                return False
            # Check the complete pair (including both listings) before publishing any file.
            data = {name: archive.read(name) for name in archive.namelist()}
            if archive.comment != key + _proof(key, data):
                return False
            warnings = data.pop('warnings').decode()
    except (OSError, EOFError, ValueError, zipfile.BadZipFile, zlib.error, RuntimeError):
        return False
    if not all(data.values()) or any(data[n] != pre for n in files if n.endswith(('.i', '.ii'))):
        return False
    for name, output in files.items():
        output.write_bytes(data[name])
    sys.stderr.write(warnings)
    return True


def _save(entry, warnings):
    path, key, files, pre = entry
    data = {name: source.read_bytes() for name, source in files.items()}
    data['warnings'] = warnings.encode()
    if any(data[n] != pre for n in files if n.endswith(('.i', '.ii'))):
        return
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
        new = Path(tmp) / 'pair.zip'
        with zipfile.ZipFile(new, 'w', zipfile.ZIP_DEFLATED, compresslevel=1) as archive:
            archive.comment = key + _proof(key, data)
            for name, blob in data.items():
                archive.writestr(name, blob)
        os.replace(new, path)


def compile_verified(cmd, root, vdir, directory):
    """Run the normal and verifying commands, or restore both from one successful run."""
    i = cmd.index('-o')
    name = cmd[i + 1].replace('/', '__')
    verified = Path(vdir, name + '.tmp.o')
    marker = Path(vdir, name + '.ok')
    failed = Path(vdir, name + '.FAIL')
    reused = Path(vdir, name + '.reused')
    for path in (marker, failed, reused):
        path.unlink(missing_ok=True)
    entry = None
    if directory:
        try:
            entry = _entry(cmd, root, verified, directory)
        except OSError:
            pass
    if entry and _restore(entry):
        reused.write_bytes(entry[1] + b'\n')
        marker.write_text('rc=0\n')
        return ''
    r = subprocess.run(cmd, cwd=root, capture_output=True, text=True)
    if r.returncode:
        sys.stderr.write(r.stdout + r.stderr)
        raise SystemExit(f'build: compiler failed for {cmd[i + 1]}')
    if r.stderr.strip():
        sys.stderr.write(r.stderr)
    verify = cmd[:i] + ['-o', str(verified)] + cmd[i + 2:] + ['-mllvm', '-verify-machineinstrs']
    rv = subprocess.run(verify, cwd=root, capture_output=True, text=True)
    diagnostics = rv.stdout + rv.stderr
    if rv.returncode or 'Bad machine code' in diagnostics:
        failed.write_text(f'rc={rv.returncode}\n' + diagnostics)
        sys.stderr.write(diagnostics)
        raise SystemExit(f'build: LLVM machine verifier failed for {cmd[i + 1]} (see {failed})')
    marker.write_text('rc=0\n')
    if entry and not r.stdout:
        try:
            _save(entry, r.stderr)
        except OSError as error:
            print(f'build: could not save verified object: {error}', file=sys.stderr)
    return r.stdout
