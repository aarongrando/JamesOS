#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
"""Install a Felucca package (.fwsc) on an FM-1 or an SMK-37 Pro over USB-MIDI.

The same update as the site's installer (fm1ota.js): step 1, the
running firmware reads parts of the package and starts the update loader;
step 2, the loader reads the whole package and writes it. In both steps the
device asks (SysEx read requests on the logical image) and we answer. Then
the FM-1 restarts and the installed identity is checked.

  fm1_install.py PACKAGE.fwsc [--port NAME] [--identity PREFIX] [--yes] [--force]
  fm1_install.py --info [--port NAME] [--identity PREFIX]

The device is the one whose model (FM-1, SMK-37 Pro) matches the package: every
candidate port answers the identity handshake first, and a package is never
offered to a device of the other model. --port picks the port: a port whose
name is exactly NAME (ignoring case and an endpoint index) wins
over ports that merely contain NAME, so "--port FM-1" means the FM-1 even when
an SMK-37 Pro port called "FM-1 JamesOS" is also connected. --info lists every
device that answers.

--identity PREFIX picks the unit by what it answers instead of by port name (which
swaps with the order the units were connected): every candidate port is asked for
its identity, the same question --info asks, and the one whose identity starts with
PREFIX (ignoring case; for example FM-1_9673609, FM-1_967 or "SMK-37 Pro_965") is
used. None matching is exit 3 and the identities seen are listed; several matching
is exit 2 and they are listed; nothing is written in either case. With --port as
well, only that port is asked, and its identity must still match. A unit in update
mode answers as its loader (ota-...), so a build's prefix does not match it.

If the device is still in update mode (an earlier install was cut off), the
install finishes the write. Needs mido with python-rtmidi.

Other units of the same model may stay connected. Before the install, and
again the moment the write ends, every device port is asked who answers there.
A unit that answers on the package's own build (or on the build the written
unit ran before) and was counted as there before is also asked how long it has
run (its load counters, read only; JamesOS only, never M-VAVE's firmware): the
written unit may be back before the second round of questions is over, and it
is the one that started after the write ended.
After the restart only a unit that was not there before counts as the written
one, because two units on one build answer with the same identity and their
port names and indexes change while a unit restarts. Leave the other instruments
connected and running throughout. Switching on another unit on the same build
during the restart can make it look like the unit just written. Every unit of a firmware
starts the same update loader: an install is refused before anything is sent
when another unit already answers as that loader, stopped before the write when
two answer at once, and reported as unverified when a unit still answers as
that loader after the restart.

Exit codes: 0 done, 1 cancelled, 2 bad arguments or package, or
several devices of the package's model (choose one with --port or --identity), or
several devices matching --identity before an update, 3 no matching instrument,
4 MIDI or transfer error, including indistinguishable loaders after switching
to update mode, 5 timeout (no
loader / no restart), 6 wrong model, another identity after the install, or the
instrument is in an incompatible update mode, 7 written but not verified
(ambiguous restart or MIDI error during verification). An update-mode device is resumed only
when its loader identity exactly matches the loader independently verified in
that package; the app and loader may use different numeric identities.
"""
import argparse
from collections import Counter
import os
import queue
import re
import sys
import time
import struct

try:
    import validate_package
except ImportError:  # imported as tools.fm1_install by the test suite
    from tools import validate_package

HS_QUERY = bytes([0xF0, 0x00, 0x32, 0x45, 0x00, 0x00, 0x00, 0x40, 0x7F, 0xF7])
UPGRADE = bytes([0xF0, 0x22, 0x24, 0x35, 0x7F, 0xF7])
FINISH_CHECK, FINISH_WRITE = 0xE0000000, 0xF0000000
BOOT_CURRENT = 0xE0000002        # ota.c refuses to stage a second copy of the same boot area
MAXDATA = 512
BLOCKS, BLK, KEEP = 20, 0x30, 0x2F
PORT_RE = re.compile(r"smk|fm-1|jamesos|felucca|ota|composite|sinco|usb-midi", re.I)   # never probe other gear

# seconds; the tests shorten them
DELAY = {"open": 0.3, "start": 2.0, "reply": 0.01, "loader": 3.0, "reboot": 3.0, "retry": 1.0,
         "poll": 1.0, "hs": 1.0, "idle_check": 8.0, "idle_write": 180.0,
         "wait_loader": 30.0, "wait_reboot": 40.0, "port_gone": 3.0}

EXIT = {"usage": 2, "badpkg": 2, "ambiguous": 2, "notfound": 3, "model": 6, "lost": 4, "stopped": 4, "badreq": 4,
        "loaderconflict": 4, "noloader": 5, "noreturn": 5, "mismatch": 6, "foreign": 6, "unverified": 7}

# what a unit answers when it starts in rescue (firmware/product.h BR_PRODUCT_RESCUE_IDENTITY)
RESCUE_IDENTITIES = ("FM-1_000", "SMK-37 Pro_000")


class InstallError(Exception):
    def __init__(self, code, msg):
        super().__init__(msg)
        self.code = code


# ------------------------------------------------------------ wire format ---

def pack7(data):
    out, acc, nb = [], 0, 0
    for b in data:
        acc |= b << nb
        nb += 8
        while nb >= 7:
            out.append(acc & 0x7F)
            acc >>= 7
            nb -= 7
    if nb:
        out.append(acc & 0x7F)
    return bytes(out)


def unpack7(s):
    out, acc, nb = [], 0, 0
    for b in s:
        acc |= (b & 0x7F) << nb
        nb += 7
        while nb >= 8:
            out.append(acc & 0xFF)
            acc >>= 8
            nb -= 8
    return bytes(out)


def response(addr, data, fl=0):
    n = len(data)
    body = bytearray([0x00, 0x59, 0x30, (n + 8) & 0xFF, ((n + 8) >> 8) & 0xFF, 0, fl])
    body += addr.to_bytes(4, "little") + bytes([n & 0xFF, (n >> 8) & 0xFF, 0]) + bytes(data)
    body.append(~sum(body[6:]) & 0xFF)
    return b"\xF0" + pack7(body) + b"\xF7"


def parse_request(pkt):
    """-> (flags, addr, len) or None"""
    if len(pkt) < 2 or pkt[0] != 0xF0 or pkt[-1] != 0xF7:
        return None
    u = unpack7(pkt[1:-1])
    if len(u) != 15 or u[:3] != b"\x00\x59\x30" or ~sum(u[6:14]) & 0xFF != u[14]:
        return None
    return u[6], int.from_bytes(u[7:11], "little"), int.from_bytes(u[11:14], "little")


class Identity:
    def __init__(self, text, model, version):
        self.text, self.model, self.version = text, model, version

    @property
    def loader(self):
        return self.model.lower().startswith("ota-")


def parse_identity(pkt):
    if len(pkt) < 2 or pkt[0] != 0xF0 or pkt[-1] != 0xF7:
        return None
    d = unpack7(pkt[1:-1])
    if len(d) != 34 or d[:3] != b"\x00\x59\x11":
        return None
    txt = d[6:33].rstrip(b"\0").decode("latin-1")
    m = re.fullmatch(r"([^_]+)_(\d+)", txt)
    return Identity(txt, m[1], int(m[2])) if m else None


# A running JamesOS counts the audio halves it has rendered since it started (or since its load counters were
# cleared by a bench tool) and gives the count with its load counters: updater command 0x60, read only, in
# every build since 1.0b (1.0a's release builds do not answer it); the fourth 32-bit word of the reply.
LOAD_QUERY = b"\xF0" + pack7(bytes([0x00, 0x59, 0x60, 0, 0, 0, 0xFF])) + b"\xF7"
HALVES_PER_S = 44100 / 256
STARTED_SLACK = 0.25            # seconds a count may be over the time since the write ended, and 2 % for the clocks


def parse_halves(pkt):
    """the audio halves a unit has rendered since its start, from its 0x60 reply; None if it is not one"""
    if len(pkt) < 2 or pkt[0] != 0xF0 or pkt[-1] != 0xF7:
        return None
    d = unpack7(pkt[1:-1])
    if len(d) < 6 + 16 + 1 or d[:3] != b"\x00\x59\x60":
        return None
    n = d[3] | d[4] << 8             # the words' bytes, then one checksum byte over them
    if n < 16 or len(d) != 6 + n + 1 or ~sum(d[6:6 + n]) & 0xFF != d[6 + n]:
        return None
    return int.from_bytes(d[18:22], "little")


def counts_halves(text):
    """whether a unit answering as `text` may be asked 0x60: a JamesOS identity (a seven-digit build number,
    as FM-1_9673539), never M-VAVE's firmware (FM-1_016, SMK-37 Pro_106) and never rescue"""
    return bool(re.fullmatch(r"[^_]+_\d{7}", text or ""))


# --------------------------------------------------------------- package ---

def product_of(raw):
    """the package identity ("FM-1_906"): one marker byte after each of the first 20 blocks"""
    if len(raw) < BLOCKS * BLK:
        raise InstallError("badpkg", "not an FM-1 package (too short)")
    return "".join(chr((m - i - 1) & 0xFF) for i in range(BLOCKS) if (m := raw[i * BLK + KEEP]) != 0x7D)


def logical_image(raw):
    """the image the device reads during an update: the package without the 20 marker bytes"""
    out = bytearray()
    for i in range(BLOCKS):
        out += raw[i * BLK:i * BLK + KEEP]
    return bytes(out + raw[BLOCKS * BLK:])


def model_of(text):
    return text.split("_")[0].removeprefix("ota-")


SMK_VENDOR_LOADER = "ota-SMK-37 family stock loader"     # validate_package's label for M-VAVE's SMK-37 loader
MBOOT_NAMES = ("ota-FM-1_900", "ota-SMK-37 Pro_900")


def expected_loader(loader_identity, unit):
    """Validate the route before the first update request, including an interrupted installation."""
    bare = unit.removeprefix("ota-")
    if unit in MBOOT_NAMES or loader_identity in MBOOT_NAMES:
        # Other loaders can use the same name. A handshake alone cannot prove a resident m-bootloader.
        raise InstallError("foreign", f"{unit} may be m-bootloader MIDI MODE. This installer cannot verify "
                                      "or write through that mode. Do not switch the instrument off. "
                                      "Check the recovery instructions for your instrument. Nothing was written.")
    if loader_identity == SMK_VENDOR_LOADER:
        # M-VAVE's loader echoes the source identity. Never derive its name from either of the
        # reserved identities, even if a running app happens to use the same number.
        if bare in ("SMK-37 Pro_900", "SMK-37 Pro_9260001"):
            raise InstallError("foreign", f"{unit} cannot take the keyboard package with a bootloader. "
                                          "Nothing was written.")
        return "ota-" + bare if re.fullmatch(r"SMK-37 Pro_[0-9]+", bare) else loader_identity
    if bare == "FM-1_016" and loader_identity != "ota-FM-1_016":
        raise InstallError("model", "This package cannot migrate an FM-1 from M-VAVE V16. Back up first. "
                                    "Use the stable from-v16 package. It clears all twelve project slots. "
                                    "Nothing was written.")
    if loader_identity == "ota-FM-1_016" and bare != "FM-1_016":
        raise InstallError("model", f"this package erases the saved projects and is only for an FM-1 on M-VAVE "
                                    f"firmware V16. The device is {unit}. Nothing was written.")
    return loader_identity


# ------------------------------------------------------------------ MIDI ---

class MidoLink:
    """one MIDI in/out pair with a SysEx queue"""

    def __init__(self, backend, in_name, out_name):
        import mido
        self.backend, self.name, self.mido = backend, in_name, mido
        self.q = queue.Queue()
        self.inp = mido.open_input(in_name, callback=self._rx)
        self.out = None
        try:
            self.out = mido.open_output(out_name)
            time.sleep(DELAY["open"])   # CoreMIDI may drop a message sent just after opening
        except BaseException:
            self.close()
            raise

    def _rx(self, msg):
        if msg.type == "sysex":
            self.q.put(bytes([0xF0, *msg.data, 0xF7]))

    @property
    def lost(self):
        return not any(_bare(n) == _bare(self.name) for n in self.backend.input_names())

    def send(self, pkt):
        try:
            self.out.send(self.mido.Message("sysex", data=pkt[1:-1]))
            return True
        except Exception:
            return False

    def read(self, timeout):
        try:
            return self.q.get(timeout=max(timeout, 0))
        except queue.Empty:
            return None

    def drain(self):
        while not self.q.empty():
            self.q.get_nowait()

    def close(self):
        for p in (self.inp, self.out):
            if p is None:
                continue
            try:
                p.close()
            except Exception:
                pass


class MidoBackend:
    def __init__(self):
        import mido
        self.mido = mido

    def input_names(self):
        return list(dict.fromkeys(self.mido.get_input_names()))

    def output_names(self):
        return list(dict.fromkeys(self.mido.get_output_names()))

    def open(self, in_name, out_name):
        return MidoLink(self, in_name, out_name)


def _bare(name):
    """Ignore CoreMIDI indices, ALSA client:port numbers and Windows port numbers."""
    return re.sub(r"(?: \[index \d+\]|\s+\d+(?::\d+)?)$", "", name).casefold()


def port_matches(port, names):
    """The ports named exactly `port` and the other ports whose names contain it."""
    want = port.casefold()
    exact = [n for n in names if n.casefold() == want or _bare(n) == want]
    partial = [n for n in names if n not in exact and want in n.casefold()]
    return exact, partial


def pair_output(name, outs, inputs=None):
    """Pair the nth input of a name with its nth output. USB endpoints can have different indices."""
    same = [o for o in outs if _bare(o) == _bare(name)]
    if inputs is not None and same:
        matching = [i for i in inputs if _bare(i) == _bare(name)]
        if name not in matching or len(same) != len(matching):
            return None
        return same[matching.index(name)]
    if name in outs:
        return name
    if len(same) == 1:
        return same[0]
    return outs[0] if len(outs) == 1 and PORT_RE.search(outs[0]) else None


# --------------------------------------------------------------- updater ---

class Device:
    def __init__(self, link, ident, name):
        self.link, self.id, self.name = link, ident, name


def handshake(link, tries=3):
    link.drain()
    for _ in range(tries):
        if not link.send(HS_QUERY):
            return None
        end = time.monotonic() + DELAY["hs"]
        while (left := end - time.monotonic()) > 0:
            p = link.read(left)
            if p is None:
                break
            ident = parse_identity(p)
            if ident:
                return ident
    return None


class Updater:
    def __init__(self, backend, port=None):
        self.backend = backend
        self.port = port
        self.written_at = None
        self.discovery = None

    def candidates(self, only_port, prefer=None, names=None):
        """port names to try, in order. With --port: the exact match(es), else the ports
        containing the name; with only_port=False (waiting for the loader or the restart)
        the other device-like ports follow, since a port may be renamed meanwhile."""
        names = self.backend.input_names() if names is None else names
        if self.port:
            exact, partial = port_matches(self.port, names)
            mine = exact or partial
            if only_port:
                order = mine
            else:
                order = exact + partial + [n for n in names if n not in exact and n not in partial and PORT_RE.search(n)]
        else:
            order = [n for n in names if PORT_RE.search(n)]
        if prefer in order:                 # the port the device was on
            order = [prefer] + [n for n in order if n != prefer]
        return order

    def _open(self, name, outs, names=None):
        out = pair_output(name, outs, names)
        if not out:
            return None
        try:
            link = self.backend.open(name, out)
        except Exception:
            return None
        try:
            ident = handshake(link, 2)
        except BaseException:
            link.close()
            raise
        if not ident:
            link.close()
            return None
        return Device(link, ident, name)

    def find(self, want=None, only_port=True, prefer=None):
        """the first matching port that answers the handshake (and want(identity))"""
        names, outs = self.backend.input_names(), self.backend.output_names()
        for name in self.candidates(only_port, prefer, names):
            dev = self._open(name, outs, names)
            if dev and (want is None or want(dev.id)):
                return dev
            if dev:
                dev.link.close()
        return None

    def find_all(self):
        """every candidate port that answers the handshake (links open; the caller closes them)"""
        names, outs = self.backend.input_names(), self.backend.output_names()
        self.discovery = (names, outs)
        devs = []
        try:
            for name in self.candidates(True, names=names):
                dev = self._open(name, outs, names)
                if dev:
                    devs.append(dev)
            return devs
        except BaseException:
            for dev in devs:
                dev.link.close()
            raise

    def pick(self, product):
        """the one connected device of the package's model; refuses the other model"""
        devs = self.find_all()
        if not devs:
            raise not_found(self)
        mine = [d for d in devs if model_of(d.id.text) == model_of(product)]
        for d in devs:
            if d not in mine or len(mine) > 1:
                d.link.close()
        listing = ", ".join(f"{d.id.text} ({d.name})" for d in devs)
        if not mine:
            raise InstallError("model", f"the package is for {product}, but the connected device is not a "
                                        f"{model_of(product)}: {listing}. Nothing was written.")
        if len(mine) > 1:
            raise InstallError("ambiguous", f"several {model_of(product)} devices answer ({listing}): "
                                            "choose one with --port. Nothing was written.")
        return mine[0]

    def census(self, model, skip=None, steady=True):
        """every unit of `model` that answers on a device port now, but the port `skip`: [(Identity, port)].
        Only the identity handshake is sent; the links are closed again. Two units on one build answer with
        the same identity, so this tells builds apart, never units: see verify(). On macOS a port is opened by
        its index, which moves when a unit comes or goes, so a census during which the port list changed is
        asked again (three times at most) unless `steady` is False."""
        for _ in range(3 if steady else 1):
            names = self.backend.input_names()
            outs = self.backend.output_names()
            seen = []
            for name in self.candidates(False, names=names):
                if name == skip:
                    continue
                dev = self._open(name, outs, names)
                if dev:
                    dev.link.close()
                    if model_of(dev.id.text) == model:
                        seen.append((dev.id, name))
            if self.backend.input_names() == names:
                break
        return seen

    def serve(self, link, image, finish, idle, progress):
        """answer read requests until the device asks for `finish`; -> (served, finished, lost)"""
        served, last = 0, time.monotonic()
        while True:
            pkt = link.read(DELAY["poll"])
            r = parse_request(pkt) if pkt is not None else None
            if not r:
                if link.lost:
                    return served, False, True
                if time.monotonic() - last > idle:
                    return served, False, False
                continue
            fl, addr, n = r
            last = time.monotonic()
            if addr == BOOT_CURRENT and finish == FINISH_CHECK and n == 8:
                link.send(response(addr, b"success\0"))
                raise InstallError("model", "the boot area already matches. Use the application-only package. "
                                            "Nothing was written.")
            if addr in (FINISH_CHECK, FINISH_WRITE):
                if not link.send(response(addr, b"success\0")):
                    return served, False, True
                if addr == finish:
                    return served, True, False
                continue
            if n > MAXDATA or addr + n > len(image):
                raise InstallError("badreq", f"the device asked for {addr:#x}+{n}, outside the package")
            time.sleep(DELAY["reply"])
            if not link.send(response(addr, image[addr:addr + n], fl)):
                return served, False, True
            served += 1
            progress(served, addr + n)

    def check(self, dev, image, loader_identity, step):
        """step 1: the running firmware checks the package and starts the loader"""
        try:
            step("start", dev.id.text)
            if not dev.link.send(UPGRADE):
                raise InstallError("lost", "could not send the update request. Nothing was written.")
            time.sleep(DELAY["start"])
            served, finished, lost = self.serve(dev.link, image, FINISH_CHECK, DELAY["idle_check"],
                                                lambda k, end: step("check", k))
        finally:
            dev.link.close()
        if not finished:
            raise InstallError("lost" if lost else "stopped",
                               f"the {model_of(dev.id.text)} {'was disconnected' if lost else 'stopped answering'} "
                               f"after {served} requests. Nothing was written.")
        step("loader")
        time.sleep(DELAY["loader"])
        return self.wait_loader(model_of(dev.id.text), loader_identity)

    def started_after(self, name, text, since):
        """Whether the unit on port `name`, answering as `text`, started after `since` (time.monotonic()): True,
        False, or None when it does not say (another unit on the port by now, or no reply). A unit that was
        running before `since` has counted more audio halves than fit into the time since then. Read only."""
        names, outs = self.backend.input_names(), self.backend.output_names()
        dev = self._open(name, outs, names) if name in names else None
        if not dev:
            return None
        try:
            if dev.id.text != text:
                return None
            dev.link.drain()
            if not dev.link.send(LOAD_QUERY):
                return None
            end = time.monotonic() + DELAY["hs"]
            while (left := end - time.monotonic()) > 0:
                p = dev.link.read(left)
                if p is None:
                    return None
                halves = parse_halves(p)
                if halves is not None:
                    # The written unit restarts after the write's last answer, so its count cannot be over the
                    # time since then but by the clocks' difference and the question's own time.
                    return halves <= ((time.monotonic() - since) * 1.02 + STARTED_SLACK) * HALVES_PER_S
            return None
        finally:
            dev.link.close()

    def port_gone(self, name):
        """wait (DELAY["port_gone"] at most) until fewer ports of `name`'s base name are listed than now"""
        if not name:
            return

        def count():
            return sum(1 for n in self.backend.input_names() if _bare(n) == _bare(name))
        start, end = count(), time.monotonic() + DELAY["port_gone"]
        while start and count() >= start and time.monotonic() < end:
            time.sleep(DELAY["retry"])

    def wait_loader(self, model, loader_identity):
        """the one unit answering as `loader_identity`. Every unit of a firmware starts the same loader: install()
        refuses when another unit already answers so, and here two answering at once stop the install before the
        write. A unit in that loader plugged in before this one's loader shows cannot be told from it; verify()
        then finds this one still in its loader and reports the install as unverified."""
        end = time.monotonic() + DELAY["wait_loader"]
        while True:
            hits = [n for i, n in self.census(model) if i.text.casefold() == loader_identity.casefold()]
            if len(hits) > 1:
                raise InstallError("loaderconflict", f"{len(hits)} {model} units answer as the update loader "
                                                f"{loader_identity} ({', '.join(hits)}), so the one to write cannot "
                                                "be told. Nothing was written. Keep the chosen instrument powered. "
                                                "Disconnect the other one and run the "
                                                f"install again to finish: this {model} stays in update mode until it is done")
            if hits:
                ota = self._open(hits[0], self.backend.output_names(), self.backend.input_names())
                if ota and ota.id.text.casefold() == loader_identity.casefold():
                    return ota
                if ota:
                    ota.link.close()
            if time.monotonic() >= end:
                raise InstallError("noloader", "the update loader did not appear. Keep the instrument powered "
                                               "and check its identity with --info before trying again.")
            time.sleep(DELAY["retry"])

    def write(self, ota, image, step):
        """step 2: the loader reads and writes the whole package, then restarts"""
        try:
            step("write", 0)
            if not ota.link.send(UPGRADE):
                raise InstallError("lost", "could not start the loader transfer. Keep the instrument powered "
                                           "and run the install again to finish.")
            time.sleep(DELAY["start"])
            served, finished, lost = self.serve(ota.link, image, FINISH_WRITE, DELAY["idle_write"],
                                                lambda k, end: step("write", min(99, end * 100 // len(image))))
            if finished:
                # Timestamp the final answer, before closing a USB endpoint that may already be gone.
                self.written_at = time.monotonic()
        finally:
            ota.link.close()
        if not finished:
            raise InstallError("lost" if lost else "stopped",
                               f"the loader {'was disconnected' if lost else 'stopped answering'} after "
                               f"{served} requests. Keep the instrument powered and run the install again to finish.")
        step("write", 100)

    def verify(self, product, step, before=None, old=None, gone=None, loader=None, loaders_before=0, since=None,
               first=None):
        """The restarted unit: a running unit of the package's model that was not there before the install.
        `before` counts the identities of the other running units of the model, asked before the install;
        `old` is the identity the written unit ran before (None when it is not known: an install resumed in
        update mode). Units connected all along are never taken for it, whatever they run. Another unit of
        the model that appears meanwhile makes the result unverified, unless it cannot be the written unit
        (it runs neither the package, nor `old`, nor rescue). `gone`: units of `before` that had left by the
        end of the write. `loader`: the loader identity that was written to; more units answering as it than
        `loaders_before` means the written unit may still be in it, and the result is never "done".
        `since`: when the write ended (time.monotonic()). The written unit can be back before the installer has
        asked round as the write ends, and is then in `before` like a unit plugged in during the write. So a
        unit counted as there before, on the package's build or on `old`, is asked how long it has run
        (started_after): one that started after the write ended is the written unit; more than one, and which
        was written cannot be told. `first`: the other units as asked before the install; a build of which no
        more units answer now than then has no unit that can be the written one, whatever its units say (a
        bench tool can clear a unit's counters). Only JamesOS is asked (counts_halves)."""
        step("reboot")
        time.sleep(DELAY["reboot"])
        model, before = model_of(product), before or Counter()
        maybe_mine = {product, *RESCUE_IDENTITIES} | ({old} if old else set())

        def could_be_mine(text):         # with `old` unknown, any identity may be the unit's previous firmware
            return old is None or text in maybe_mine

        def answering(counts):           # "FM-1_9673539 x2" for a Counter of identities
            return ", ".join(f"{t}" + (f" x{k}" if k > 1 else "") for t, k in sorted(counts.items()) if k > 0)

        end = time.monotonic() + DELAY["wait_reboot"]
        asked, restarted = None, Counter()
        while True:
            units = self.census(model)
            seen = [(i.text, n) for i, n in units if not i.loader]
            in_loader = sum(1 for i, _ in units if loader and i.text.casefold() == loader.casefold())
            now = Counter(t for t, _ in seen)
            new = now - before
            if since is not None and not new[product] and seen != asked:
                # Asked again only when who answers has changed, or a unit did not say. The package's build
                # first; the old build only if no unit of the package's build could be the written one.
                asked, restarted = seen, Counter()
                for text in dict.fromkeys((product, old)):
                    if not text or not counts_halves(text) or not now[text] or new[text] or \
                            now[text] <= (first or Counter())[text]:
                        continue
                    said = [self.started_after(n, t, since) for t, n in seen if t == text]
                    if None in said:
                        asked = None             # no answer yet from one of them: ask at the next round
                    if said.count(True):
                        restarted[text] = said.count(True)
                        break
            if not new[product]:
                if restarted[product] > 1 or (old and restarted[old] > 1):
                    raise InstallError("unverified",
                                       f"written, but more than one {model} started after the write ended "
                                       f"({answering(restarted)}), so which one was written cannot be told. The "
                                       f"package is {product}. Connect only the unit that was written and check "
                                       "it with --info")
                new = new + restarted
            listing = f"new since the write: {answering(new)}; answering now: {answering(now)}"
            if new[product] > 1 or (new[product] and any(could_be_mine(t) for t in new if t != product)):
                raise InstallError("unverified",
                                   f"written, but more than one {model} appeared after the restart ({listing}), so "
                                   f"which one was written cannot be told. The package is {product}. Connect only "
                                   "the unit that was written and check it with --info")
            stuck = in_loader > loaders_before
            if new[product] and stuck:
                break
            if new[product]:
                step("done", product)
                return product
            if time.monotonic() >= end:
                break
            time.sleep(DELAY["retry"])
        if stuck:
            # Every unit of a firmware starts the same loader: one answering here that was not before means the
            # package may have gone to another unit while the chosen one still waits in its loader.
            raise InstallError("unverified", f"written, but a {model} still answers as the update loader {loader}, "
                                             "so the package may have gone to another unit while the chosen one "
                                             "waits in its loader. Run the install again with only the chosen unit "
                                             "connected to finish it.")
        left = (gone or Counter()) | (before - now)
        hint = (f" {model} units seen before the restart stopped answering ({answering(left)}): if one of them was "
                "unplugged, check the written unit with --info with only it connected." if left else "")
        if now[product] and not new[product] and left[product]:
            # A unit on the package's build left during the install and one answers now: either may be the
            # written unit, so neither "did not come back" nor a mismatch would be true.
            raise InstallError("unverified", f"written, but which {model} came back cannot be told: a unit on "
                                             f"{product} stopped answering during the install and {product} "
                                             f"answers now ({', '.join(n for t, n in seen if t == product)}). "
                                             "Check the written unit with --info with only it connected.")
        if now[product] and not new[product]:
            hint += (f" {product} answers ({', '.join(n for t, n in seen if t == product)}), but a unit on that build "
                     "was already answering before the restart, so it may not be the written one.")
        mine = [t for t in new.elements() if could_be_mine(t)]
        strangers = ", ".join(f"{t} ({n})" for t, n in seen if new[t] and not could_be_mine(t))
        if strangers:
            hint += f" Another {model} appeared meanwhile ({strangers}); it runs another build, so it is not the written one."
        if not new and since is not None and not first and len(seen) == 1:
            # A fast restart can land in the post-write census. Rescue and original firmware
            # cannot report uptime. Name what answers without treating it as a verified return.
            text, name = seen[0]
            if text != product and not counts_halves(text) and (text in RESCUE_IDENTITIES or
                    re.fullmatch(r"[^_]+_[0-9]{3}", text)):
                raise InstallError("mismatch", f"written, but the only {model} answering reports {text} "
                                               f"on {name} (expected {product}). Check it with --info.")
        if not new:
            raise InstallError("noreturn", f"the {model} did not come back: power-cycle it.{hint}")
        if not mine and len(list(new.elements())) == 1:
            (back,) = new.elements()     # the only new unit, on an unexpected build: most likely the written one
            raise InstallError("mismatch", f"written, but the {model} that came back reports {back} (expected "
                                           f"{product}). It runs neither the package's build nor the one it ran "
                                           f"before: if another {model} was plugged in meanwhile, this may be that "
                                           "one; check the written unit with --info with only it connected.")
        if not mine:
            raise InstallError("noreturn", f"the {model} did not come back: power-cycle it.{hint}")
        if len(mine) == 1:
            other = ("" if old else f" If another {model} was connected during the install, this may be that one: "
                                    "check the written unit with --info with only it connected.")
            raise InstallError("mismatch", f"written, but the {model} that came back reports {mine[0]} (expected "
                                           f"{product}).{other}{hint}")
        raise InstallError("unverified", f"written, but no {model} with the package's build came back, and more "
                                         f"than one other {model} appeared ({listing}), so which one was written "
                                         f"cannot be told (expected {product}). Connect only the unit that was "
                                         f"written and check it with --info.{hint}")

    def install(self, dev, image, product, loader_identity, step=lambda *a: None):
        """running firmware -> loader -> new firmware; dev from find(). A device already in
        update mode only needs the write."""
        if model_of(dev.id.text) != model_of(product):
            dev.link.close()
            raise InstallError("model", f"the device is {dev.id.text}, the package is for {product}")
        self.written_at = None
        model = model_of(product)
        try:
            loader_identity = expected_loader(loader_identity, dev.id.text)
            if dev.id.loader and dev.id.text.casefold() != loader_identity.casefold():
                raise InstallError("foreign", f"the {model} is in the update mode of another firmware "
                                              f"({dev.id.text}). Use the matching package to finish that update.")
            # A moved port index would make the census skip a different unit after the prompt.
            if self.discovery is not None and self.discovery != (self.backend.input_names(), self.backend.output_names()):
                raise InstallError("ambiguous", "MIDI ports changed during selection. Check --info and select "
                                                "the instrument again. Nothing was written.")
            others = self.census(model, skip=getattr(dev, "name", None))
        except BaseException:
            dev.link.close()
            raise
        if not dev.id.loader:
            twins = [n for i, n in others if i.text.casefold() == loader_identity.casefold()]
            if twins:
                dev.link.close()
                raise InstallError("ambiguous", f"another {model} is in update mode as {loader_identity} "
                                                f"({', '.join(twins)}): once this one starts the same loader the two "
                                                "cannot be told apart. Finish or disconnect that one first. "
                                                "Nothing was written.")
        before = Counter(i.text for i, _ in others if not i.loader)
        loaders_before = sum(1 for i, _ in others if i.text.casefold() == loader_identity.casefold())
        old = None if dev.id.loader else dev.id.text
        ota = dev if dev.id.loader else self.check(dev, image, loader_identity, step)
        self.write(ota, image, step)
        # Asked again while the written unit restarts: a unit plugged in during the minute of the write is then
        # counted too. First the written unit's update port must have left, since a port leaving moves the
        # others' indexes; then one census, at once. The written unit may be back within it (an FM-1 on
        # m-bootloader is, at times) and is then counted with the others: verify() tells it from them by how
        # long each has run.
        self.port_gone(getattr(ota, "name", None))
        after_write = Counter(i.text for i, _ in self.census(model, steady=False) if not i.loader)
        return self.verify(product, step, before | after_write, old, gone=before - after_write,
                           loader=loader_identity, loaders_before=loaders_before, since=self.written_at, first=before)


# ------------------------------------------------------------------- CLI ---

def load_package(path, _force=False):
    try:
        with open(path, "rb") as package_file:
            raw = package_file.read()
    except OSError as e:
        raise InstallError("badpkg", f"cannot read {path}: {e.strerror}")
    product = product_of(raw)
    if not re.fullmatch(r"(FM-1|SMK-37 Pro)_[0-9]+", product):
        raise InstallError("badpkg", f"{path}: not an FM-1 or SMK-37 Pro package (identity {product!r})")
    try:
        validation = validate_package.validate(raw, expected_identity=product)
    except (ValueError, OSError, UnicodeError, struct.error) as e:
        raise InstallError("badpkg", f"{path}: package validation failed ({e}); nothing was written. "
                                     "Download it again.") from e
    loader_identity = validation.get("loader_identity")
    if not isinstance(loader_identity, str) or not (re.fullmatch(r"ota-" + re.escape(model_of(product)) + r"_[0-9]+", loader_identity)
                                                     or (loader_identity == SMK_VENDOR_LOADER and model_of(product) == "SMK-37 Pro")):
        raise InstallError("badpkg", f"{path}: independent validation did not identify the embedded loader; "
                                     "nothing was written.")
    image = logical_image(raw)
    bad = package_damage(image)
    if bad:
        raise InstallError("badpkg", f"{path}: damaged package ({bad}); nothing was written. "
                                     "Download it again.")
    return product, loader_identity, image


def _crc16(data, crc=0):
    """CRC-16/XMODEM, as the package and the device use"""
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def _dec(b):
    """JieLi ENC stream cipher (its own inverse)"""
    out, key = bytearray(b), 0xFFFF
    for i in range(len(out)):
        out[i] ^= key & 0xFF
        key = ((key << 1) ^ (0x1021 if key & 0x8000 else 0)) & 0xFFFF
    return bytes(out)


def package_damage(image):
    """what is wrong with the update image (header, file list, each file's CRC), or None; the device
    only checks the loader before it rewrites the firmware, so a damaged file is caught here"""
    if len(image) < 0x40:
        return "too short"
    hdr = _dec(image[0:0x40])
    if _crc16(hdr[2:0x40]) != int.from_bytes(hdr[0:2], "little"):
        return "header CRC"
    count = int.from_bytes(hdr[8:10], "little")
    if not 1 <= count <= 8 or len(image) < 0x40 + 0x50 * count:
        return "file list"
    lst = image[0x40:0x40 + 0x50 * count]
    if _crc16(lst) != int.from_bytes(hdr[2:4], "little"):
        return "file list CRC"
    for i in range(count):
        e = _dec(lst[i * 0x50:(i + 1) * 0x50])
        dcrc = int.from_bytes(e[4:6], "little")
        off = int.from_bytes(e[8:12], "little")
        size = int.from_bytes(e[12:16], "little")
        name = e[0x40:0x50].split(b"\0")[0].decode("ascii", "replace")
        if off + size > len(image):
            return f"{name}: cut short"
        if _crc16(image[off:off + size]) != dcrc:
            return f"{name}: CRC"
    return None


def not_found(up):
    names, outs = up.discovery or (up.backend.input_names(), up.backend.output_names())
    unpaired = [n for n in up.candidates(True, names=names) if not pair_output(n, outs, names)]
    hint = f"\n  No unique MIDI output for: {', '.join(unpaired)}" if unpaired else ""
    where = f"no MIDI port matching {up.port!r} answered" if up.port else "FM-1 or SMK-37 not found"
    return InstallError("notfound", f"{where} (USB data cable? another app using it?)"
                        f"\n  MIDI inputs: {', '.join(names) if names else '(none)'}{hint}")


class Progress:
    def __init__(self, out):
        self.out, self.line = out, False

    def __call__(self, k, a=None):
        if k == "check":
            self.put(f"checking the package ({a} reads)")
        elif k == "write":
            self.put(f"writing {a:3d}%")
        else:
            self.end()
            if k == "done":
                msg = f"done: the {model_of(a)} runs {a}"
            else:
                msg = {"start": f"starting the update on {a}", "loader": "switching to update mode",
                       "reboot": "restarting"}[k]
            print(msg, file=self.out, flush=True)

    def put(self, s):
        print(f"\r{s}\033[K", end="", file=self.out, flush=True)
        self.line = True

    def end(self):
        if self.line:
            print(file=self.out, flush=True)
            self.line = False


def select_identity(devs, prefix):
    """the devices whose identity starts with `prefix` (ignoring case); the others' links are closed.
    None or several matching is an error (not_found / ambiguous): nothing has been written yet."""
    want = prefix.casefold()
    mine = [d for d in devs if d.id.text.casefold().startswith(want)]
    for d in devs:
        if d not in mine or len(mine) != 1:
            d.link.close()
    seen = ", ".join(f"{d.id.text} ({d.name})" for d in devs) or "none"
    if not mine:
        raise InstallError("notfound", f"no device answers with an identity starting {prefix!r}; seen: {seen}. "
                                       "Nothing was written.")
    if len(mine) > 1:
        raise InstallError("ambiguous", f"several devices answer with an identity starting {prefix!r} "
                                        f"({', '.join(f'{d.id.text} ({d.name})' for d in mine)}): "
                                        "give more of the identity or choose one with --port. Nothing was written.")
    return mine


def is_midi_error(e):
    # MIDI backend exceptions vary by platform. Leave programming errors visible.
    return (isinstance(e, (OSError, RuntimeError, SystemError, ImportError)) or
            type(e).__module__.split('.')[0] in ('rtmidi', '_rtmidi', 'mido'))


def run(a, backend, out, ask):
    up = Updater(backend, a.port)
    if a.identity is not None:
        up.find_all = lambda _all=up.find_all: select_identity(_all(), a.identity)
    if a.info:
        devs = up.find_all()
        if not devs:
            raise not_found(up)
        for dev in devs:
            dev.link.close()
            mode = ("possible MIDI MODE" if dev.id.text in MBOOT_NAMES else
                    "update loader (update not finished)" if dev.id.loader else "running")
            print(f"{dev.id.text}  [{mode}]  port: {dev.name}", file=out)
        return 0
    product, loader_identity, image = load_package(a.package, a.force)
    print(f"package: {product}  ({a.package})", file=out)
    dev = up.pick(product)
    print(f"device:  {dev.id.text}  ({dev.name})" + ("  in update mode" if dev.id.loader else ""),
          file=out)
    try:
        confirmed = a.yes or ask(f"Install? Do not unplug the {model_of(product)} while writing. [y/N] ")
    except BaseException:
        dev.link.close()
        raise
    if not confirmed:
        dev.link.close()
        print("cancelled", file=out)
        return 1
    prog = Progress(out)
    try:
        up.install(dev, image, product, loader_identity, prog)
    except Exception as e:
        if up.written_at is not None and is_midi_error(e):
            raise InstallError("unverified", f"written but not verified. MIDI error: {e}. "
                                             "Check the instrument with --info.") from e
        raise
    finally:
        prog.end()
    return 0


def ask_tty(prompt):
    try:
        return input(prompt).strip().lower() in ("y", "yes")
    except EOFError:
        return False


def main(argv=None, backend=None, out=sys.stdout, ask=ask_tty):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("package", nargs="?", help="Felucca package (.fwsc)")
    ap.add_argument("--info", action="store_true", help="print the identity of every connected device")
    ap.add_argument("--port", metavar="NAME",
                    help="MIDI port to use: its exact name, or part of it when no port has exactly that name")
    ap.add_argument("--identity", metavar="PREFIX",
                    help="use the unit whose identity starts with PREFIX (e.g. FM-1_9673609, FM-1_967); "
                         "none or several matching writes nothing")
    ap.add_argument("--yes", action="store_true", help="do not ask for confirmation")
    ap.add_argument("--force", action="store_true",
                    help="compatibility flag; independent package and embedded-loader validation still applies")
    a = ap.parse_args(argv)
    if bool(a.info) == bool(a.package):
        ap.error("give a PACKAGE.fwsc or --info")
    try:
        if backend is None:
            try:
                if sys.platform == 'darwin':
                    # CoreMIDI may expose distinct devices with identical names.
                    # Keep their port indices rather than collapsing the names.
                    sys.modules.setdefault('fm1_install', sys.modules[__name__])
                    from fm1_rtmidi_indexed import IndexedBackend
                    backend = IndexedBackend()
                else:
                    backend = MidoBackend()
            except ImportError:
                raise InstallError("usage", "needs mido and python-rtmidi (pip install mido python-rtmidi)")
        return run(a, backend, out, ask)
    except InstallError as e:
        print(f"error: {e}", file=sys.stderr)
        return EXIT.get(e.code, 1)
    except KeyboardInterrupt:
        print("\ninterrupted. Keep the instrument powered. If it is in update mode, run the install again to finish.",
              file=sys.stderr)
        return 130
    except Exception as e:
        if not is_midi_error(e):
            raise
        print(f"error: MIDI error: {e}. Keep the instrument powered. If it is in update mode, "
              "run the install again to finish.", file=sys.stderr)
        return EXIT["lost"]


if __name__ == "__main__":
    sys.exit(main())
