#!/usr/bin/env python3
"""Duplicate MIDI endpoint names remain individually addressable, without hardware."""
import sys
import types
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
PORTS = ['FM-1', 'FM-1']
class Input:
    def get_ports(self): return list(PORTS)
    def ignore_types(self, **kw): pass
    def open_port(self, index): self.index = index
    def close_port(self): pass
    def set_callback(self, cb): self.callback = cb
    def cancel_callback(self): pass
class Output:
    def get_ports(self): return list(PORTS)
    def open_port(self, index): self.index = index
    def close_port(self): pass
    def send_message(self, data): self.message = data
sys.modules['rtmidi'] = types.SimpleNamespace(MidiIn=Input, MidiOut=Output)
import fm1_install as fm
import fm1_rtmidi_indexed as indexed
fm.DELAY['open'] = 0
backend = indexed.IndexedBackend()
names = backend.input_names()
assert names == ['FM-1 [index 0]', 'FM-1 [index 1]']
assert backend.output_names() == names
assert fm.pair_output(names[1], backend.output_names()) == names[1]
for suffix in ([' [index 0]', ' [index 1]'], [' 0', ' 1'], [' 22:0', ' 23:1']):
    inputs = ['FM-1 JamesOS' + suffix[0], 'FM-1' + suffix[1]]
    assert fm.port_matches('FM-1', inputs) == ([inputs[1]], [inputs[0]])
    outputs = ['FM-1' + suffix[0], 'FM-1 JamesOS' + suffix[1]]
    assert fm.pair_output(inputs[1], outputs, inputs) == outputs[0]
shifted = ['Interface [index 0]', 'FM-1 [index 1]', 'FM-1 [index 2]']
for i in range(2):
    assert fm.pair_output(shifted[i+1], names, shifted) == names[i]
    assert fm.pair_output(shifted[i+1], names[:1], shifted) is None
assert fm.pair_output('FM-1', ['Other Synth']) is None
link = backend.open(names[1], names[1])
assert link.inp.index == link.out.index == 1
assert link.send(b'\xf0\x01\xf7') and link.out.message == [0xf0, 1, 0xf7]
link._rx(([0xf0, 2, 0xf7], 0.0))
assert link.read(0) == b'\xf0\x02\xf7' and not link.lost
# A unit coming back ahead of this one moves every index, but the open endpoint is the same: not lost.
PORTS[:0] = ['FM-1 JamesOS']
assert backend.input_names() == ['FM-1 JamesOS [index 0]', 'FM-1 [index 1]', 'FM-1 [index 2]']
assert not link.lost
del PORTS[:]                                 # every port of this name gone: lost
PORTS.append('FM-1 JamesOS')
assert link.lost
link.close()
print('PASS: duplicate MIDI endpoint names remain distinct; moving indexes do not lose a link')
