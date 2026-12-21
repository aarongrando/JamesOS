# Stereo USB capture for one part

The optional firmware flag `--define BR_USB_TRACK_CAPTURE=1` adds TRACK 1,
TRACK 2, TRACK 3 and KIT to **TEMPO → USB AUDIO** (knob 4). The build
default is off. No new USB interface or saved setting is needed.

Choose a part before recording, then record one stereo pass at 44.1 or
48 kHz. The speakers and headphones still play the whole mix. The tap
reads the selected contribution to the mixer, including its pan and
track processing. It excludes shared returns, bus compression, master
processing, punch effects on the mix and MASTER gain. Centered dry rows
use the mixer's signed division by four. KIT records all the drums
together. The USB input clamp still applies. Adding these recordings
together won't recreate a processed master.

Stop recording before switching sources. The next audio half starts
with a fresh FIFO and resampler. Packets already in hardware or the
recorder cannot be recalled. Return to MASTER or FULL to record the mix.
Loading a project also clears the temporary choice. Only the last
MASTER or FULL selection is saved, including a turn through FULL on
the way from MASTER to TRACK 1.

A JCP client can use the existing knob GET and SET messages on MIX
(page 3), screen 2, knob index 3. Read the label and range first.
Proceed only with USB AUDIO and range 0 through 5. The values in order
are MASTER, FULL, TRACK 1, TRACK 2, TRACK 3 and KIT. Sending a larger
value to a build that only offers 0 and 1 could select FULL.

## Offline checks

With Plaits initialized and the project's host Python, run from the checkout root

```sh
python3 tests/run_suite.py --config fm1 --only run_usb_audio_full,run_stream_meter_after_publish,run_jcp
python3 tests/usb_track/proof.py
python3 tests/usb_track/proof.py --sanitize
```

The opt-in runner compiles both switch positions. It exercises the firmware
mixer, device commit and USB packet code without hardware. The reference
copies a part before summing. The recording reads it after the worker
joins, before the next block can reuse the rows. A skipped silent row
may still contain old samples and must contribute silence. The sanitizer
run instruments the C fixtures and mixer with AddressSanitizer and UBSan
and reuses the host engine objects.

Under `build/usb-track-proof`, `source-TRACK-RATE.s16` contains simulated
USB packets as stereo signed little-endian PCM. Source 0 is the mix.
Sources 1 through 4 are the three synth parts and the kit.
`local-*.s32` contains the corresponding shifted I²S samples.

The checks compare master packets, local samples, mixer state and per-track
audio. They also cover worker refusal and timeout, counter wrap, source
and format changes, host pauses, variable arrival times, control changes
and project reload. Host worker execution is serial. USB transport and
real-time deadlines still need a device.
