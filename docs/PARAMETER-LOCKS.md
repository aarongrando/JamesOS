# Parameter locks

A parameter lock sets one of a track's HOME parameters when a step comes
round. It works on the three synth tracks and on the drum kit as a whole
(not on single drum lanes).

- The step does not have to play a note. A step with no note and a lock
  only sets the parameter.
- The parameter stays where the lock put it. Steps without locks change
  nothing, so later notes play with the locked value until another lock
  or a knob moves it.
- The parameters are the eight knobs of HOME's two pages: TIMBRE,
  HARMONICS, MORPH, OSC MIX (the kit: GATE), FILTER, RESONANCE, ENV DEPTH
  and KEY TRACK.

## On the FM-1

1. Open the sequencer and choose the track and the bank of steps.
2. Hold SEQ and press HOME. HOME opens and the white keys stay the steps
   of that bank instead of playing notes. The cue line reads
   `STEP + KNOB: LOCK`.
3. Hold a step and turn a knob. The parameter is locked on that step at
   the value shown. Pressing a step also brings its locked values to the
   knobs.
4. Press HOME again for the second page (the filter).
5. Hold a step and press OCT- to remove that step's locks. With no step
   held, OCT- and OCT+ change the bank.
6. Press SEQ to return to the sequencer. The keys play notes on HOME again.

On the step keys a note is bright, a step without a note that holds locks
is at half brightness, the beat starts (1, 5, 9 and 13) are lower and the
other steps are faint. A lock on a beat start shows as a lock.

## On JamesOS-K (SMK-37 Pro)

1. Choose a track with the arrows. Hold SEQ, tap KNOB BANK, then release
   SEQ. The cue reads `PAD + KNOB: LOCK`. The pads now select steps 1–16
   in the current bank. You can still play the piano keys.
2. Hold a pad and turn K1–K4 for the main sound controls. K5–K8 edit the
   page on screen. Tap KNOB BANK to switch between the main and filter
   pages. Tapping a pad recalls its locked values.
3. Hold a pad and press OCT- to erase all locks for that step. With the
   pads released, OCT- and OCT+ change banks.
4. Press SEQ to return to the grid. On both grids a lock without a note
   appears at half brightness. The cursor and playing step take priority.

## Patterns

Shifting a track moves its locks with its steps. Clearing a track removes
them. A pattern holds 63 locks across its four tracks.

Each pattern has its own locks, and they are saved with the project. A pattern
used for the first time starts as a copy of the one before it, locks included.

## Storage

The locks are part of the pattern. They use the 256 bytes of each pattern
that held the retired per-step drum voice (`kit_note`), so patterns and
projects do not grow. The bytes are 64 little-endian words:

| Word | Meaning |
| --- | --- |
| 0 to 62 | One lock each: bits 0-5 step, bits 6-7 track, bits 8-10 parameter (0 to 7 in the order above), bits 16-31 the value (signed). `0xffffffff` is a free entry. |
| 63 | `0x4b434f4c` when the block holds locks. Any other value means the pattern has none. |

A pattern from older firmware has no marker in word 63 and loads with no
locks. Older firmware does not read the block as locks.
