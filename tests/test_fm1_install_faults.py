#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Installer faults and restart timing with a fake MIDI backend. No ports or USB hardware."""
from contextlib import redirect_stderr
import io
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from test_fm1_install_select import (Backend, Device, FM1, FM1_LDR, IMAGE, Link, fm, fm1,
                                     identity_packet, info, install, request_packet, untouched)
from test_fm1_install_two_units import OLD, TwoBackend, Unit, plug, unplug


class FaultLink(Link):
    def send(self, packet):
        if self.backend.target == self.device.mode:
            if packet == fm.UPGRADE and self.backend.fault == 'start':
                return False
            if self.on_reply and self.backend.fault == 'final':
                return False
            if packet not in (fm.HS_QUERY, fm.UPGRADE) and self.backend.fault == 'send':
                return False
        return super().send(packet)

    def read(self, timeout):
        if self.backend.target == self.device.mode and self.q and self.q[0] == request_packet(0, 64):
            if self.backend.fault == 'interrupt':
                raise KeyboardInterrupt
            if self.backend.fault == 'read':
                raise RuntimeError('MIDI read failed')
        return super().read(timeout)

    @property
    def lost(self):
        return (self.backend.fault == 'disconnect' and self.device.mode in self.device.upgrades and
                not self.q and self.device.mode == self.backend.target)


class FaultDevice(Device):
    def receive(self, packet, link, backend):
        if packet == fm.UPGRADE and self.mode == backend.target:
            self.upgrades.append(self.mode)
            link.q.append(request_packet(0, 64))
            if backend.fault == 'outside':
                link.q.append(request_packet(len(IMAGE) - 1, 2))
            if backend.fault == 'oversize':
                link.q.append(request_packet(0, fm.MAXDATA + 1))
            if backend.fault == 'current':
                link.q.append(request_packet(0xE0000002, 8))
            if backend.fault == 'final':
                addr = fm.FINISH_CHECK if self.mode == 'app' else fm.FINISH_WRITE
                link.q.append((request_packet(addr, 8), lambda: None))
            if backend.fault == 'noise':
                link.q.extend([identity_packet(self.app)] * 10)
            return
        super().receive(packet, link, backend)


class FaultBackend(Backend):
    def __init__(self, target, fault):
        super().__init__(FaultDevice(OLD, FM1_LDR, 'FM-1'))
        self.links = []
        self.target, self.fault = target, fault

    def open(self, name, out):
        link = FaultLink(self, self.devices[0], name)
        self.links.append(link)
        return link

    def input_names(self):
        if self.fault == 'enumerate' or (self.fault == 'verify' and self.devices[0].written):
            raise OSError('MIDI unavailable')
        return super().input_names()


def test_transfer_faults():
    with patch.dict(fm.DELAY, idle_check=0.001, idle_write=0.001):
        for stage in ('app', 'loader'):
            for fault, expected in (('start', 'could not'), ('final', 'disconnected'),
                                    ('send', 'disconnected'), ('disconnect', 'disconnected'),
                                    ('timeout', 'stopped answering'), ('noise', 'stopped answering'),
                                    ('outside', 'outside the package'), ('oversize', 'outside the package'),
                                    ('read', 'MIDI read failed'), ('interrupt', 'interrupted')):
                backend = FaultBackend(stage, fault)
                code, out, err = install(backend, FM1, FM1_LDR)
                assert code == (130 if fault == 'interrupt' else 4), (stage, fault, code, err)
                assert expected in err and 'done:' not in out and 'restarting' not in out, (stage, fault, err)
                assert 'Traceback' not in err
                assert backend.devices[0].written is None
                assert all(link.closed for link in backend.links), (stage, fault)
                if stage == 'app':
                    assert 'loader' not in backend.devices[0].upgrades


def test_midi_errors():
    code, _, err = info(FaultBackend(None, 'enumerate'))
    assert code == 4 and 'MIDI unavailable' in err and 'Traceback' not in err
    backend = FaultBackend(None, 'verify')
    code, out, err = install(backend, FM1, FM1_LDR)
    assert code == 7 and 'written but not verified' in err and 'done:' not in out
    assert backend.devices[0].written == FM1 and all(link.closed for link in backend.links)
    backend = FaultBackend(None, None)
    backend.output_names = lambda: ['Other Synth']
    code, _, err = info(backend)
    assert code == 3 and 'No unique MIDI output for: FM-1' in err and not backend.links


def test_boot_area_already_current():
    backend = FaultBackend('app', 'current')
    code, out, err = install(backend, FM1, 'ota-FM-1_015')
    assert code == 6 and 'application-only' in err and 'done:' not in out, err
    assert backend.devices[0].upgrades == ['app'] and all(link.closed for link in backend.links)


def test_cancellation():
    backend = FaultBackend(None, None)
    with patch.object(fm, 'load_package', return_value=(FM1, FM1_LDR, IMAGE)):
        code = fm.main(['pkg.fwsc'], backend=backend, out=io.StringIO(), ask=lambda prompt: False)
    assert code == 1 and untouched(backend.devices[0]) and all(link.closed for link in backend.links)


def test_selection_changes():
    dev = fm1()
    backend = Backend(dev)
    dev.port = 'FM-1 [index 1]'
    def confirm(_prompt):
        dev.port = 'FM-1 [index 0]'
        return True
    err = io.StringIO()
    with patch.object(fm, 'load_package', return_value=(FM1, FM1_LDR, IMAGE)), redirect_stderr(err):
        code = fm.main(['pkg.fwsc'], backend=backend, out=io.StringIO(), ask=confirm)
    assert code == 2 and 'ports changed' in err.getvalue() and untouched(dev)


def test_real_package_rejection():
    dev = fm1()
    data = bytearray(fm.BLOCKS * fm.BLK + 64)
    for i in range(fm.BLOCKS):
        data[i * fm.BLK + fm.KEEP] = (ord(FM1[i]) + i + 1) & 255 if i < len(FM1) else 0x7D
    assert fm.product_of(data) == FM1
    err = io.StringIO()
    with TemporaryDirectory() as folder, redirect_stderr(err):
        path = Path(folder) / 'broken.fwsc'
        path.write_bytes(data)
        code = fm.main([str(path), '--yes', '--force'], backend=Backend(dev), out=io.StringIO())
    assert code == 2 and 'validation failed' in err.getvalue() and not dev.handshakes and untouched(dev)


@patch.dict(fm.DELAY, wait_reboot=0.025, retry=0.001)
def test_fast_unverified_return():
    for identity in ('FM-1_000', 'FM-1_015', 'FM-1_016'):
        dev = Unit(OLD, 'FM-1', boot=1, after=identity)
        code, out, err = install(TwoBackend(dev), FM1, FM1_LDR)
        assert code == 6 and 'reports ' + identity in err and 'did not come back' not in err, err
        assert 'done:' not in out and dev.load_queries == 0
        # A bystander on the same identity that was there before proves nothing.
        bystander = Unit(identity, 'FM-1 JamesOS')
        dev = Unit(OLD, 'FM-1')
        dev.on_restart.append(lambda: unplug(dev))
        code, out, err = install(TwoBackend(dev, bystander), FM1, FM1_LDR, '--port', 'FM-1')
        assert code == 5 and 'did not come back' in err and not bystander.load_queries, err


def test_finish_timestamp():
    # A five-second-old bystander is not newly booted, even after a thirty-second write.
    # Conversely, closing the endpoint can take seconds during a restart.
    class Clock:
        now = 0.0

        def monotonic(self):
            self.now += 0.0001
            return self.now

        def sleep(self, seconds):
            self.now += seconds

    class DelayedLink(Link):
        def send(self, packet):
            if self.device.mode == 'loader' and packet == fm.UPGRADE:
                clock.sleep(30.0)
            return super().send(packet)

        def close(self):
            if self.name.endswith(' OTA') and self.device.written:
                clock.sleep(2.0)
            super().close()

    class TimedBackend(TwoBackend):
        def open(self, name, out):
            return DelayedLink(self, super().open(name, out).device, name)

    for accepted in (True, False):
        clock = Clock()
        dev = Unit(OLD, 'FM-1', boot=1)
        other = Unit(FM1, 'FM-1 JamesOS')
        unplug(other)
        if accepted:
            dev.on_restart.append(lambda: setattr(dev, 'halves', int(2 * fm.HALVES_PER_S)))
        else:
            other.halves = int(5 * fm.HALVES_PER_S)
            dev.on_restart += [lambda: unplug(dev), lambda: plug(other)]
        with patch.object(fm, 'time', clock):
            code, out, err = install(TimedBackend(dev, other), FM1, FM1_LDR, '--port', 'FM-1')
        assert code == (0 if accepted else 5), (accepted, code, err)
        assert ('done:' in out) == accepted and untouched(other)
        assert clock.now >= 32


if __name__ == '__main__':
    real_load = fm.load_package
    for name, test in list(globals().items()):
        if name.startswith('test_') and callable(test):
            fm.load_package = real_load
            test()
            print(f'{name}: passed')
