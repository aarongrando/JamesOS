#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""tools/fm1_install.py with two units of one model, fake MIDI only (no port is opened, no hardware).

Every unit on one build answers with the same identity, and port names and indexes change while a unit
restarts, so the first unit of the model that answers after the restart need not be the written one. The
installer counts the units of the model before the install and as the write ends, and takes only a new
one. These tests hold it to that, with the written unit still booting (absent for a while after its
restart) and other units connected all along, plugged in during the write or as it restarts, unplugged
during it, or waiting in the same update loader."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_fm1_install_select as sel  # noqa: E402  (sets the short delays; its tests run only as __main__)
from test_fm1_install_select import FM1, FM1_LDR, Backend, Device, install, untouched  # noqa: E402

fm = sel.fm
OLD, OTHER = 'FM-1_9260001', 'FM-1_9269578'


class Unit(Device):
    """a Device that can be unplugged, and that is absent for `boot` port listings after its restart;
    on_restart hooks run as the write ends, on_boot hooks when it answers again"""

    def __init__(self, app, port, boot=0, **kw):
        super().__init__(app, FM1_LDR, port, loader_port=port + ' OTA', **kw)
        self.present, self.boot, self.booting, self.on_restart, self.on_boot = True, boot, 0, [], []

    def restart(self, package):
        super().restart(package)
        self.booting = max(self.boot, 1)
        for hook in self.on_restart:
            hook()


BOOT_AFTER_MID_CENSUS = 8      # listings: the written unit is still absent when the installer asks again as the write ends


class TwoBackend(Backend):
    def input_names(self):
        names = []
        for d in self.devices:
            if not getattr(d, 'present', True):
                continue
            if getattr(d, 'booting', 0):
                d.booting -= 1
                if not d.booting:
                    for hook in getattr(d, 'on_boot', ()):
                        hook()
                continue
            names.append(d.port_name())
        return names + self.other_ports

    def output_names(self):
        return self.present_names()

    def present_names(self):
        return [d.port_name() for d in self.devices
                if getattr(d, 'present', True) and not getattr(d, 'booting', 0)] + self.other_ports

    def open(self, in_name, out_name):
        assert in_name == out_name
        self.opened.append(in_name)
        dev = next((d for d in self.devices if getattr(d, 'present', True) and not getattr(d, 'booting', 0)
                    and d.port_name() == in_name), None)
        if dev is None:
            raise OSError('not a device')
        return sel.Link(self, dev, in_name)


def plug(dev):
    dev.present = True


def unplug(dev):
    dev.present = False


def test_other_build_listed_first_is_not_taken():
    """The other FM-1 runs another build and answers first, connected all along or plugged in during the write."""
    for plugged_during_write in (False, True):
        b_unit = Unit(OTHER, 'FM-1 JamesOS')            # listed first
        a_unit = Unit(OLD, 'FM-1', boot=4)
        backend = TwoBackend(b_unit, a_unit)
        if plugged_during_write:
            unplug(b_unit)
            a_unit.on_restart.append(lambda: plug(b_unit))
        code, out, err = install(backend, FM1, FM1_LDR, '--port', 'FM-1')
        assert code == 0, (plugged_during_write, err)
        assert a_unit.written == FM1 and untouched(b_unit) and f'done: the FM-1 runs {FM1}' in out


def test_same_build_connected_all_along():
    """A unit on the package's own build, there before and after: counted, never taken for the written one."""
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=4)
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 0 and a_unit.written == FM1 and untouched(b_unit), err
    # ... and if the written unit never comes back, the unit on the same build is no proof that it did.
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1')
    a_unit.on_restart.append(lambda: unplug(a_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 5 and 'did not come back' in err and untouched(b_unit), err


def test_same_build_plugged_in_during_write():
    """A unit on the package's build plugged in during the write is counted when the write ends."""
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=4)
    unplug(b_unit)
    a_unit.on_restart.append(lambda: plug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 0 and a_unit.written == FM1 and untouched(b_unit), err
    # ... and if the written unit then never comes back, that unit is no proof that it did.
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1')
    unplug(b_unit)
    a_unit.on_restart += [lambda: plug(b_unit), lambda: unplug(a_unit)]
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 5 and 'did not come back' in err and 'done' not in out, err


def test_same_build_plugged_in_as_it_restarts():
    """Two new units on the package's build after the write: which one was written cannot be told."""
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=8)
    unplug(b_unit)
    a_unit.on_boot.append(lambda: plug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 7 and 'cannot be told' in err and a_unit.written == FM1 and untouched(b_unit), err
    assert 'done' not in out


def test_resumed_install_with_another_unit_appearing():
    """Resuming in update mode, the unit's previous firmware is not known: any new unit of the model may be it."""
    b_unit = Unit(OTHER, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=8, mode='loader')
    unplug(b_unit)
    a_unit.on_boot.append(lambda: plug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1 OTA')
    assert code == 7 and OTHER in err and FM1 in err and a_unit.written == FM1 and untouched(b_unit), err
    # Alone, the same resume is verified as before.
    a_unit = Unit(OLD, 'FM-1', boot=3, mode='loader')
    code, out, err = install(TwoBackend(a_unit), FM1, FM1_LDR)
    assert code == 0 and a_unit.written == FM1, err
    # ... and so is the resume while another unit, of any build, is plugged in during the write.
    b_unit = Unit(OTHER, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=3, mode='loader')
    unplug(b_unit)
    a_unit.on_restart.append(lambda: plug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1 OTA')
    assert code == 0 and a_unit.written == FM1 and untouched(b_unit), err


def test_written_unit_back_on_its_old_build():
    """The write did not take: the unit comes back on its previous build while another unit runs the package's."""
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=2, after=OLD)
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 6 and f'reports {OLD}' in err and untouched(b_unit), err
    # The same while a unit of a third build is plugged in: that one cannot be the written unit, and the
    # written unit's old build is reported.
    c_unit = Unit('FM-1_9265555', 'FM-1 3rd')
    unplug(c_unit)
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=8, after=OLD)
    a_unit.on_boot.append(lambda: plug(c_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit, c_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 6 and f'reports {OLD}' in err and 'FM-1_9265555' in err and untouched(b_unit) and untouched(c_unit), err


def test_written_unit_in_rescue_with_another_unit_appearing():
    b_unit = Unit(OTHER, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=8, after='FM-1_000')
    unplug(b_unit)
    a_unit.on_boot.append(lambda: plug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 6 and 'reports FM-1_000' in err, err      # the other unit cannot be the written one


def test_unit_unplugged_during_install():
    """A unit on the package's build is unplugged during the write and the written unit comes back on that build:
    either may be answering, so the result is unverified, never done, never "did not come back". (No more
    units answer on that build than before the install, so none is asked how long it has run.)"""
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=2)
    a_unit.on_restart.append(lambda: unplug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 7 and 'stopped answering during the install' in err and 'done' not in out, err
    assert b_unit.load_queries == 0 and a_unit.load_queries == 0
    # ... and when the written unit does not come back, nothing on that build answers: "did not come back".
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1')
    a_unit.on_restart += [lambda: unplug(b_unit), lambda: unplug(a_unit)]
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 5 and 'did not come back' in err and 'stopped answering' in err, err


def test_loader_twin_refused_before_anything_is_sent():
    """Another unit waiting in the same update loader: the old code could write the package to that one."""
    b_unit = Unit(OTHER, 'FM-1 2nd', mode='loader')
    b_unit.loader_port = 'FM-1 2nd OTA'
    a_unit = Unit(OLD, 'FM-1')
    backend = TwoBackend(b_unit, a_unit)
    code, out, err = install(backend, FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 2 and 'Nothing was written' in err and FM1_LDR in err, err
    assert untouched(a_unit) and not b_unit.upgrades and b_unit.written is None


def test_loader_twin_appearing_while_waiting():
    """A second unit enters the same loader while this one does: nothing is written to either."""
    b_unit = Unit(OTHER, 'FM-1 2nd')
    a_unit = Unit(OLD, 'FM-1')
    real = a_unit.to_loader

    def both_to_loader():
        real()
        b_unit.mode = 'loader'
    a_unit.to_loader = both_to_loader
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 4 and 'cannot be told' in err and 'Nothing was written' in err, err
    assert a_unit.written is None and b_unit.written is None and a_unit.upgrades == ['app'] and not b_unit.upgrades


def test_loader_twin_plugged_in_before_own_loader_shows():
    """Another unit in the same loader is plugged in while this one switches to its loader: the package may
    go to that one, but the install is never reported done while this one still answers as the loader."""
    b_unit = Unit(OTHER, 'FM-1 2nd', mode='loader')
    b_unit.loader_port = 'FM-1 2nd OTA'
    a_unit = Unit(OLD, 'FM-1')
    unplug(b_unit)
    real = a_unit.to_loader

    def slow_loader():                    # A's loader takes a few listings to show; B is plugged in meanwhile
        real()
        a_unit.booting = 6
        plug(b_unit)
    a_unit.to_loader = slow_loader
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code in (4, 7) and 'done' not in out, (code, err)
    assert code == 4 or 'still answers as the update loader' in err, err
    assert a_unit.written is None


def test_written_unit_back_at_once():
    """The written unit answers again before the installer has finished asking round as the write ends
    (7 Dec 2026, an FM-1 on m-bootloader with two other units connected: "did not come back: power-cycle
    it" for a unit that was back and fine). It is counted with the units that were there, and told from them
    by how long it has run: it started after the write ended."""
    for others in ((), (OTHER,), (FM1,), (OTHER, FM1), (OLD,)):
        for boot in (1, 2, 3):
            bystanders = [Unit(build, f'FM-1 bystander {i}') for i, build in enumerate(others)]
            a_unit = Unit(OLD, 'FM-1', boot=boot)
            code, out, err = install(TwoBackend(*bystanders, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
            assert code == 0 and f'done: the FM-1 runs {FM1}' in out, (others, boot, code, err)
            assert a_unit.written == FM1 and all(untouched(b) for b in bystanders)
            assert all(b.handshakes and b.served == 0 for b in bystanders)
            # how long it has run is asked of units on the package's build only (and only when the count
            # alone does not settle it): never of a bystander on another build
            assert all(b.load_queries == 0 for b in bystanders if b.app != FM1)
    # ... also when a unit of the package's build was plugged in during the write: that one has run longer.
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=1)
    unplug(b_unit)
    a_unit.on_restart.append(lambda: plug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 0 and f'done: the FM-1 runs {FM1}' in out and untouched(b_unit), err
    # A unit of the package's build that does not say how long it has run (1.0a, or no reply):
    # nothing tells it from one plugged in, and the installer says what it said before.
    a_unit = Unit(OLD, 'FM-1', boot=1)
    a_unit.halves = None
    code, out, err = install(TwoBackend(a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 5 and 'did not come back' in err and 'done' not in out, err
    # One that does not say at first is asked again at the next round.
    a_unit = Unit(OLD, 'FM-1', boot=1)
    a_unit.deaf = 2
    code, out, err = install(TwoBackend(a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 0 and a_unit.load_queries == 3, (code, a_unit.load_queries, err)
    # The same build installed again: the unit's old build is the package's, and it is asked once a round.
    a_unit = Unit(FM1, 'FM-1', boot=1)
    code, out, err = install(TwoBackend(a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 0 and a_unit.load_queries == 1, (code, a_unit.load_queries, err)


def test_unit_with_cleared_counters_is_not_the_written_one():
    """A unit of the package's build connected all along, whose load counters a bench tool has cleared: it
    looks as if it had just started. No more units answer on that build than before the install, so none
    of them can be the written one, and none is asked."""
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    b_unit.halves = 0
    a_unit = Unit(OLD, 'FM-1')
    a_unit.on_restart.append(lambda: unplug(a_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 5 and 'did not come back' in err and 'done' not in out, err
    assert b_unit.load_queries == 0 and untouched(b_unit)
    # ... and with the written unit back at once, two say they have just started: unverified.
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    b_unit.halves = 0
    a_unit = Unit(OLD, 'FM-1', boot=1)
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 7 and 'started after the write ended' in err and 'done' not in out, err


def test_only_jamesos_is_asked():
    """The question goes to units on a JamesOS build only. M-VAVE's firmware and a unit in rescue are never
    asked, whatever the written unit ran before."""
    assert fm.counts_halves(FM1) and fm.counts_halves('SMK-37 Pro_9653594')
    for text in ('FM-1_016', 'FM-1_015', 'FM-1_000', 'SMK-37 Pro_106', 'SMK-37 Pro_000', 'ota-FM-1_904', '', None):
        assert not fm.counts_halves(text), text
    stock = 'FM-1_015'
    b_unit = Unit(stock, 'FM-1 JamesOS')
    b_unit.halves = 0
    a_unit = Unit(stock, 'FM-1', boot=1, after=stock)       # the write did not take: back at once on M-VAVE's
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code != 0 and 'done' not in out and b_unit.load_queries == 0 and a_unit.load_queries == 0, (code, err)


def test_written_unit_back_at_once_on_its_old_build():
    """The write did not take and the unit is back at once on the build it ran before: that is what is
    reported, not "did not come back"."""
    for others in ((), (FM1,), (OLD,)):
        bystanders = [Unit(build, f'FM-1 bystander {i}') for i, build in enumerate(others)]
        a_unit = Unit(OLD, 'FM-1', boot=1, after=OLD)
        code, out, err = install(TwoBackend(*bystanders, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
        assert code == 6 and f'reports {OLD}' in err and 'did not come back' not in err, (others, code, err)


def test_two_units_started_after_the_write():
    """Another unit of the package's build is switched on as the write ends, and the written unit is back at
    once: two started after the write ended, and which was written cannot be told. The same on the build
    the written unit ran before, when the write did not take."""
    b_unit = Unit(OLD, 'FM-1 JamesOS')
    b_unit.halves = 5
    a_unit = Unit(OLD, 'FM-1', boot=1, after=OLD)
    unplug(b_unit)
    a_unit.on_restart.append(lambda: plug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 7 and 'started after the write ended' in err and 'done' not in out, err
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    b_unit.halves = 5
    a_unit = Unit(OLD, 'FM-1', boot=1)
    unplug(b_unit)
    a_unit.on_restart.append(lambda: plug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 7 and 'started after the write ended' in err and 'done' not in out, err
    assert a_unit.written == FM1 and untouched(b_unit)


def test_known_limit_another_unit_started_after_the_write():
    """A limit this check brings: another unit of the package's build that was not connected before the
    install and started after the write ended (switched on while the installer waits for the restart; from
    a quarter of a second before the write's end counts too), or whose counters were cleared after it, is
    listed when the installer asks round while the written unit is not back on the package's build. It
    says it started when the written unit would have, and it is taken for it. The code before counted a
    unit that appeared by the write's end as plugged in during the write and said "did not come back"; it
    took such a unit for the written one only when it appeared after that round."""
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    b_unit.halves = 5
    a_unit = Unit(OLD, 'FM-1')
    unplug(b_unit)
    a_unit.on_restart += [lambda: plug(b_unit), lambda: unplug(a_unit)]
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 0 and untouched(b_unit), (code, err)


def test_asked_once_while_the_same_units_answer():
    """How long a unit has run is asked once, and again only when who answers has changed."""
    # A unit of the package's build plugged in during the write, running for a minute; the written unit never
    # comes back. One question, and a minute is not "after the write ended".
    for was in (OLD, FM1):                       # FM1: the same build installed again, still one question a round
        b_unit = Unit(FM1, 'FM-1 JamesOS')
        b_unit.halves = int(60 * 44100 / 256)
        a_unit = Unit(was, 'FM-1')
        unplug(b_unit)
        a_unit.on_restart += [lambda: plug(b_unit), lambda: unplug(a_unit)]
        code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
        assert code == 5 and 'did not come back' in err and 'done' not in out, (was, code, err)
        assert b_unit.load_queries == 1, (was, b_unit.load_queries)
    # The written unit comes back late, as a new unit: the count settles it, and nobody is asked again.
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=BOOT_AFTER_MID_CENSUS)
    unplug(b_unit)
    a_unit.on_restart.append(lambda: plug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 0 and b_unit.load_queries == 1 and a_unit.load_queries == 0, (code, b_unit.load_queries, err)


def test_asked_again_when_who_answers_changes():
    """The written unit is back at once and counted as the write ends, is gone when the installer first asks
    round (its port moved) and answers again later; a unit of the package's build was plugged in during the
    write. The first question finds only that one, running long; the written unit is asked when it is back."""
    b_unit = Unit(FM1, 'FM-1 JamesOS')
    a_unit = Unit(OLD, 'FM-1', boot=1)
    unplug(b_unit)
    a_unit.on_restart.append(lambda: plug(b_unit))
    verify = fm.Updater.verify

    def gone_for_a_while(self, *args, **kw):
        a_unit.booting = 6
        return verify(self, *args, **kw)
    fm.Updater.verify = gone_for_a_while
    try:
        code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    finally:
        fm.Updater.verify = verify
    assert code == 0 and f'done: the FM-1 runs {FM1}' in out, (code, err)
    assert (b_unit.load_queries, a_unit.load_queries) == (2, 1), (b_unit.load_queries, a_unit.load_queries)


def test_package_build_is_asked_first():
    """The written unit is back at once on the package's build, and a unit on the build it ran before says
    it has just started (switched on as the write ended): the package's build is asked first, and its one
    unit that started after the write is the written one. The other is not asked."""
    b_unit = Unit(OLD, 'FM-1 JamesOS')
    b_unit.halves = 5
    a_unit = Unit(OLD, 'FM-1', boot=1)
    unplug(b_unit)
    a_unit.on_restart.append(lambda: plug(b_unit))
    code, out, err = install(TwoBackend(b_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 0 and f'done: the FM-1 runs {FM1}' in out, (code, err)
    assert b_unit.load_queries == 0 and a_unit.load_queries == 1 and untouched(b_unit)


def test_started_after():
    """started_after: by the halves counted against the time since; None when the unit does not say or the
    port now answers as another unit."""
    a_unit, b_unit = Unit(FM1, 'FM-1'), Unit(OTHER, 'FM-1 JamesOS')
    up = fm.Updater(TwoBackend(a_unit, b_unit))
    since = fm.time.monotonic() - 10.0
    assert fm.STARTED_SLACK <= 0.25
    for halves, want in ((0, True), (int(10 * fm.HALVES_PER_S), True),
                         (int((10 * 1.02 + fm.STARTED_SLACK) * fm.HALVES_PER_S) + 60, False),
                         (int(11 * fm.HALVES_PER_S), False), (sel.RUNNING_LONG, False), (None, None)):
        a_unit.halves = halves
        assert up.started_after('FM-1', FM1, since) is want, (halves, want)
    # the rate, written out: ten seconds are 1,722 halves of 256 frames at 44.1 kHz, and 1,800 with the allowance
    for halves, want in ((1722, True), (1790, True), (1900, False)):
        a_unit.halves = halves
        assert up.started_after('FM-1', FM1, since) is want, (halves, want)
    a_unit.halves = 0
    assert fm.parse_halves(sel.load_packet(7)) == 7
    assert fm.parse_halves(sel.load_packet(7, legacy=True)) == 7
    good = bytes(fm.unpack7(sel.load_packet(7)[1:-1]))
    assert good[3] == 44 and len(good) == 6 + 44 + 1
    assert fm.parse_halves(b'\xF0' + fm.pack7(good) + b'\xF7') == 7
    other = bytearray(good)
    other[2] = 0x61                                                  # another command's reply, sound otherwise
    assert fm.parse_halves(b'\xF0' + fm.pack7(bytes(other)) + b'\xF7') is None
    assert fm.parse_halves(b'\xF0' + fm.pack7(good + b'\x00') + b'\xF7') is None    # a byte more than it declares
    bad = bytearray(fm.unpack7(sel.load_packet(7)[1:-1]))
    bad[-1] ^= 1                                                     # a wrong checksum, a short reply, another command
    assert fm.parse_halves(b'\xF0' + fm.pack7(bytes(bad)) + b'\xF7') is None
    assert fm.parse_halves(b'\xF0' + fm.pack7(bytes(bad[:20])) + b'\xF7') is None
    assert fm.parse_halves(sel.identity_packet(FM1)) is None
    assert up.started_after('FM-1 JamesOS', FM1, since) is None      # that port answers as another build
    assert up.started_after('FM-1 gone', FM1, since) is None
    assert a_unit.served == 0 and b_unit.served == 0


def test_census_asked_again_when_ports_move():
    """A port list that changes during a census (an index moving on macOS) makes it ask again."""
    a_unit, b_unit = Unit(OLD, 'FM-1'), Unit(OTHER, 'FM-1 JamesOS')
    backend = TwoBackend(b_unit, a_unit)
    calls = []
    real = backend.input_names

    def moving():
        calls.append(1)
        if len(calls) == 2:              # the second listing of the first census differs: B left and came back
            return [a_unit.port]
        return real()
    backend.input_names = moving
    seen = fm.Updater(backend).census('FM-1')
    assert sorted(i.text for i, _ in seen) == sorted([OLD, OTHER]) and len(calls) >= 4, (seen, calls)


def test_other_model_never_counts():
    """An SMK-37 Pro plugged in during the write is not an FM-1, whatever it runs."""
    s_unit = sel.smk()
    s_unit.port = 'FM-1 2nd'
    a_unit = Unit(OLD, 'FM-1', boot=8)
    s_unit.present = False
    a_unit.on_boot.append(lambda: plug(s_unit))
    code, out, err = install(TwoBackend(s_unit, a_unit), FM1, FM1_LDR, '--port', 'FM-1')
    assert code == 0 and a_unit.written == FM1 and untouched(s_unit), err


if __name__ == '__main__':
    real_load = fm.load_package
    for name, fn in list(globals().items()):
        if name.startswith('test_') and callable(fn):
            fm.load_package = real_load
            fn()
            print(f'{name}: passed')
    print('fm1_install with two units of one model passed (fake MIDI only)')
