#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Package that moves an FM-1 or an SMK-37 family keyboard from the stock boot area to m-bootloader.

A whole-flash package: [m-bootloader boot area | this build's app from 0x4000], carried by M-VAVE's
update loader taken from the published 1.0b from-V15 package. JamesOS 1.0b (build 3124) accepts it through
its normal update path, because the boot area differs from the unit's and the chip key, app header and
image CRC check out; this script repeats those checks of build 3124's firmware/src/ota.c on the host.

The app package must declare its VM region "keep" (tools/fm1pkg_make.py does): M-VAVE's loader erases
a VM region marked 0x80, and the project store lies inside it. tools/validate_package.py refuses a move
package without it.

  build_mboot_move_package.py --app-package APP.fwsc --identity FM-1_967NNNN \
      --stock-package JamesOS-1.0b-build-3124-from-v15.fwsc --boot fm1-uboot.boot --output OUT.fwsc

Use the v3.1 release file for JamesOS 1.1. The validator can still check old v3.0 packages.
The identity selects the product. For an SMK-37 ("SMK-37 Pro_965NNNN") the stock package is the published
JamesOS-K-1.0b-build-3124-from-stock.fwsc and the bootloader is the release's smk37-uboot.boot; the image is
0x9D000 bytes. JamesOS-K 1.0b stages M-VAVE's loader for a package whose boot area differs from the unit's
under the same checks as the FM-1 (firmware/src/ota.c of build 3124), and its VM region is already marked keep.

--allow-unpinned-boot builds a DRY RUN with a bootloader file that is not a pinned release (to prove the
pipeline when the release file is not at hand). The validator refuses the result; it is not written unless
--output ends in ".dry-run".
"""
import argparse
import binascii
import hashlib
import json
import struct
import sys
from pathlib import Path

STOCK_FROM_V15_SHA256 = '59e23d91de1d961ecfbfbff57d2597b10bad234b2e8662a11175daf3567ca081'  # release 3124 record
STOCK_K_FROM_STOCK_SHA256 = 'e80e757553400a6ee0dcc391a861784e6069705c0c4cee8cd19e9b2493a35d4e'  # JamesOS-K 3124 record
FM1_KEY = 0x980F                # both products' boot areas carry this chip key


def crc16(d, c=0):
    return binascii.crc_hqx(bytes(d), c)


def jl(d, key=0xFFFF):
    out = bytearray()
    for b in d:
        out.append(b ^ (key & 255))
        key = ((key << 1) ^ (0x1021 if key & 0x8000 else 0)) & 0xFFFF
    return bytes(out)


def head_key(flash):
    """ota_head_key of build 3124."""
    for off in range(32, 0x400, 32):
        e = jl(flash[off:off + 32])
        if crc16(e[2:]) != struct.unpack_from('<H', e)[0]:
            return None
        if e[16:31] != b'isd_config.ini\0':
            if struct.unpack_from('<H', e, 14)[0]:
                return None
            continue
        pos, size = struct.unpack_from('<II', e, 4)
        if pos > 0x4000 - 34 or size < 34 or size > 0x4000 - pos:
            return None
        blob = flash[pos:pos + 34]
        if crc16(blob[:32]) != struct.unpack_from('<H', blob, 32)[0]:
            return None
        s = sum(blob[:16]) & 0xFF
        s = 0xAA if s >= 0xE0 else 0x55 if s <= 0x10 else s
        return sum(1 << i for i in range(16) if (blob[16 + i] ^ blob[15 - i]) < s)
    return None


def sfc(d, key):
    """The app area's cipher: 32-byte blocks, key xor (offset >> 2)."""
    return b''.join(jl(d[a:a + 32], key ^ ((a >> 2) & 0xFFFF)) for a in range(0, len(d), 32))


def clear_vm(flash, key):
    """Mark the FM-1 VM region 'erase' (option byte 0x81 -> 0x80) and redo the entry and area checksums.

    M-VAVE's loader (usb_hid_ota.bin, routine at load address 0x01C0F6FA) erases a region named VM whose
    option byte has both low bits clear: the whole region but its last 4 KiB, on the FM-1 0x93000-0xE7FFF,
    which holds the project store 0x97000-0xB0FFF. Wanted for a unit on M-VAVE's V16 firmware only: V16's
    image reaches 0xA9000 and would leave its code in the first nine project slots."""
    head = sfc(flash[0x4000:0x4020], key)
    blk = struct.unpack_from('<I', head, 8)[0]
    area = bytearray(sfc(flash[0x4000:0x4000 + ((blk + 31) & ~31)], key))
    if crc16(area[32:blk]) != struct.unpack_from('<H', area, 2)[0] or area[16:29] != b'app_area_head':
        raise SystemExit('app area head does not check')
    for off in range(32, 0x200, 32):
        e = area[off:off + 32]
        if crc16(e[2:]) != struct.unpack_from('<H', e)[0]:
            break
        if e[16:19] == b'VM\0':
            if e[13] != 0x81:
                raise SystemExit(f'VM option byte is {e[13]:#x}, expected 0x81')
            area[off + 13] = 0x80
            struct.pack_into('<H', area, off, crc16(area[off + 2:off + 32]))
            struct.pack_into('<H', area, 2, crc16(area[32:blk]))
            struct.pack_into('<H', area, 0, crc16(area[2:32]))
            out = bytearray(flash)
            out[0x4000:0x4000 + len(area)] = sfc(bytes(area), key)
            return bytes(out)
    raise SystemExit('no VM region entry')


def accepted_by_3124(current_head, flash, flash_crc, image_max=0x93000, exact=False):
    """ota_official_compatible of build 3124, for a unit whose boot area is current_head. image_max is
    OTA_OFFICIAL_MAX (FM-1 0x93000, SMK-37 SMK37_APP_HI 0x9D000); the SMK-37 also wants exactly that length."""
    why = []
    if not 0x4020 <= len(flash) <= image_max or (exact and len(flash) != image_max):
        why.append('image length')
    cur, tgt = head_key(current_head), head_key(flash)
    if cur is None or tgt is None or cur != tgt:
        why.append(f'chip key: unit {cur}, package {tgt}')
    else:
        h = jl(flash[0x4000:0x4020], cur)
        if crc16(h[2:]) != struct.unpack_from('<H', h)[0]:
            why.append('app header does not decode with the chip key')
    if crc16(flash) != flash_crc:
        why.append('image CRC')
    if flash[:0x4000] == current_head:
        why.append('same boot area: 3124 would answer "nothing to write" (-16)')
    return why


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--app-package', type=Path, required=True)
    ap.add_argument('--stock-package', type=Path, required=True)
    ap.add_argument('--boot', type=Path, required=True)
    ap.add_argument('--identity', required=True)
    ap.add_argument('--output', type=Path, required=True)
    ap.add_argument('--allow-unpinned-boot', action='store_true', help='dry run only, see above')
    ap.add_argument('--clear-vm', action='store_true',
                    help="FM-1 only: M-VAVE's loader erases 0x93000-0xE7FFF, the project store included. "
                         "The package for a unit on M-VAVE's V16 firmware; never for a unit that runs JamesOS")
    a = ap.parse_args()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import validate_package as vp
    from build_v15_install_package import read_files
    from fm1pkg_make import ufw
    import mboot_boot_area as mb

    sha = lambda b: hashlib.sha256(b).hexdigest()
    boot = a.boot.read_bytes()
    smk37 = a.identity.startswith('SMK-37 Pro_')
    pinned = vp.MBOOT_SMK37_SHA256 if smk37 else vp.MBOOT_FM1_SHA256
    try:
        board, version = mb.bankcb(boot)
    except (ValueError, struct.error) as exc:
        raise SystemExit(f'not a valid bootloader file: {exc}') from None
    if board != ('smk37' if smk37 else 'fm1'):
        raise SystemExit(f'bootloader file is for {board}, the identity is {a.identity}')
    # Validation also accepts older releases. Packaging 1.1 must never
    # silently reuse a v3.0 file from a previous build with the same name.
    release = pinned.get(sha(boot))
    if release is not None and release != '3.1-f71b87f':
        raise SystemExit(f'JamesOS 1.1 requires m-bootloader 3.1, got {release}')
    dry = release is None
    if dry and not (a.allow_unpinned_boot and a.output.suffix == '.dry-run'):
        raise SystemExit('bootloader file is not a pinned m-bootloader release')
    stock_raw, app_raw = a.stock_package.read_bytes(), a.app_package.read_bytes()
    if sha(stock_raw) != (STOCK_K_FROM_STOCK_SHA256 if smk37 else STOCK_FROM_V15_SHA256):
        raise SystemExit('stock package is not the published 3124 ' + ('JamesOS-K from-stock' if smk37 else 'from-V15') + ' package')
    image_size = 0x9D000 if smk37 else 0x93000
    app_info = vp.validate(app_raw, expected_identity=a.identity)
    if app_info['loader_identity_source'] != 'embedded loader string':
        raise SystemExit('expected an application-only package')
    stock = read_files(a.stock_package, sha(stock_raw))
    app = read_files(a.app_package, sha(app_raw))
    area = mb.build(stock[0], boot)
    flash = area + app[0][0x4000:]
    if len(flash) != image_size or head_key(flash) != FM1_KEY or head_key(stock[0]) != FM1_KEY:
        raise SystemExit('unexpected image size or chip key')
    if a.clear_vm:
        if smk37:
            raise SystemExit('--clear-vm is for the FM-1: a keyboard is cleared by its store claim at first start')
        flash = clear_vm(flash, FM1_KEY)
    data = ufw(flash, stock[100], a.identity)

    if dry:                                  # the validator must refuse it, and for that reason only
        try:
            vp.validate(data, expected_identity=a.identity)
        except ValueError as e:
            if 'unrecognized' not in str(e):
                raise SystemExit(f'dry run fails for another reason: {e}')
        else:
            raise SystemExit('the validator accepted an unpinned bootloader')
        info = {'loader_identity_source': 'pinned V15 loader; hardware-observed'}
        if sha(stock[100]) != vp.MVAVE_V15_OTA_SHA256:
            raise SystemExit('stock package does not carry the pinned M-VAVE loader')
    else:
        info = vp.validate(data, expected_identity=a.identity)
        if info['m-bootloader'] != release:
            raise SystemExit('packaged bootloader does not match the input file')
    if not dry and bool(info.get('clears_vm')) != bool(a.clear_vm):
        raise SystemExit('the validator and --clear-vm disagree about the VM option')
    if info['loader_identity_source'] != 'pinned V15 loader; hardware-observed':
        raise SystemExit('package does not carry the pinned M-VAVE loader')
    refusals = accepted_by_3124(stock[0][:0x4000], flash, crc16(flash), image_size, exact=smk37)
    if refusals:
        raise SystemExit('build 3124 would refuse this package: ' + '; '.join(refusals))
    a.output.write_bytes(data)
    print(json.dumps({'output': str(a.output), 'sha256': sha(data), 'bytes': len(data), 'identity': a.identity,
                      'm-bootloader': release or f'{version} NOT PINNED, DRY RUN, DO NOT INSTALL', 'boot_area_sha256': sha(area),
                      'app_package_sha256': app_info['sha256'], 'app_bytes_from_0x4000_sha256': sha(flash[0x4000:]),
                      'project_store': "ERASED by M-VAVE's loader: for FM-1 units on M-VAVE V16 only" if a.clear_vm else 'kept',
                      'checks': ('DRY RUN: validator refuses the unpinned bootloader as it must; ' if dry else 'validator passes; ')
                                + 'build 3124 acceptance checks pass on the host'},
                     indent=2))


if __name__ == '__main__':
    main()
