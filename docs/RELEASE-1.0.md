# JamesOS / JamesOS-K 1.0.1, build 3597

JamesOS 1.0 makes the FM-1 a complete instrument: polyphonic synths, a drum kit, and a sequencer and arranger that carry a song from the first loop to the last bar. JamesOS-K 1.0 brings the same to SMK-37 family keyboards.

It installs over JamesOS 1.0b and over M-VAVE's original firmware, and the projects saved on the instrument carry over.

JamesOS 1.0.1, build 3597, is a minor update that follows 1.0, build 3539. A POLY track stays polyphonic while the sequencer plays, notes that arrive over MIDI can feed the arpeggiator, and notes from another instrument no longer hang or go missing. It installs over builds 3536 and 3539 as an application update, and nothing else changes.

## How to update

- Save your work into a named slot on the instrument.
- Open the installer at [gjelly.com/JamesOS/install](https://gjelly.com/JamesOS/install) in Chrome or Edge on a desktop computer.
- Connect the instrument with a USB data cable.
- Follow the steps on screen. The installer chooses the right package for your instrument.
- Keep the instrument switched on and connected until the installer reports that it is done.

An interrupted update can leave the instrument unresponsive.

## Before you update

- Press SAVE first. After the update the instrument starts from the last saved project. Changes made since the last SAVE are lost, and so are patterns that were not saved.
- The update keeps the saved projects where they are. Projects saved with 1.0b load in 1.0. Settings that are new in 1.0 start at their defaults.
- Projects saved with 1.0 cannot be opened by 1.0b.
- A slot the firmware cannot read is only replaced when you save into it.
- A 1.0b project that used the BRAIDS kit loads with the PLAITS kit and keeps its knob values. The screen shows BRAIDS KIT NOW PLAITS. Its drums will sound different.
- An instrument on 1.0b or the original firmware also gets m-bootloader 3.0 with this update. After that the installer cannot put 1.0b back.
- SMK-37 family: a keyboard on a 1.0b build before 3122 takes two installs. The installer first updates it to 1.0b build 3124, then installs 1.0.
- FM-1: an instrument that still runs 1.0a cannot take 1.0 directly. Return it to the original firmware first, then install 1.0.
- SMK-37 family: the knobs change. K1 to K4 are the HOME knobs on every page and K5 to K8 the knobs of the page shown. The [manual](https://gjelly.com/JamesOS/manual-k) has the new layout.

## Sequencer

- A step on a synth track holds up to four notes. The highest note can be up to 31 semitones above the lowest.
- Hold a step. The first key sets its note. Further keys add a note or take one away.
- The step shows +1, +2 or +3 after its note, and a chord's step block lists its notes.
- Copy, shift and clear carry the whole chord. Chords are saved with the project.
- While the sequence plays, the extra notes of a chord sound on chord voices shared by the synth tracks. When no voice is free, or the processor has no room for one, a step plays fewer of its notes, the lowest first.
- Chords played while recording are recorded as chords. A note played within 80 ms of a held recorded note joins its step.
- A POLY track stays polyphonic while the sequence plays. Each note held on the keys or received over MIDI takes a chord voice, the first too, so held notes and the track's steps do not cut each other off. A held note ends at its own note-off.
- Chords received over MIDI on top of a playing pattern no longer make the sound break up. The notes of a chord played at once onto new voices start a few milliseconds apart. Near the instrument's limit a chord may play with fewer notes: a note that finds no free voice plays on the track's own voice.
- Removed the POLYPHONY OFF DURING PLAYBACK message.
- On the step grid, hold SEQ and press REC to clear the selected track. The screen shows TRACK CLEARED. There is no undo.
- Added a click track. Hold GLO and press PLAY to switch it on or off. With it on, PLAY sounds four clicks first and the sequence starts one bar later. PLAY during the count cancels it. The click is not part of the USB audio.

## Arranger

- Pattern changes and the end of a song land exactly on the bar line. The last hit of a song no longer repeats.
- ARRANGE has a second screen, BLOCK. Press SEQ to reach it. Its knobs set MUTES, FILL, SONG A and SONG B for the block under the cursor, or for the selected blocks.
- MUTES silences the drums, the synths or everything for one block. The first seven white keys of the FM-1, or pads 1 to 7 of an SMK-37 keyboard, mute single tracks and drum lanes.
- FILL switches the fill state on for the last 1, 2 or 4 bars of a block. Steps with a FILL or NO FILL condition follow it.
- SONG A and SONG B are two values that each block carries. They appear in the PATCH source list.
- SAVE, LOAD and INIT stop playback and go ahead. They no longer ask you to stop first. Only an external MIDI clock still makes them wait.

## Modulation and MIDI

- LFOs can follow the tempo. Turn RATE past the fastest free rate to reach 16 synced lengths, from 1/16 to 16 bars. A synced LFO is locked to the bar while the sequence plays.
- MPE, receive only. On the MIDI 1 screen the fourth knob picks the MPE track, or OFF. Each note then has its own pitch bend. Pressure moves COLOR and CC 74 moves TIMBRE. Per-note bend, pressure and CC 74 work when the MPE track is selected and in POLY, with the sequencer stopped and the arpeggiator off.
- With MPE off, pitch bend on a track's channel bends that track by two semitones.
- Notes received over MIDI can feed the arpeggiator.
- With a POLY track selected and the sequencer stopped, notes for the other tracks and the drums play. Polyphony steps aside while they arrive and returns a few seconds after the last.
- Drums sent as notes with no length all sound, even when several are struck together.
- A note struck again while it still sounds ends at its first note-off. With HOLD on, pressing a held key again ends the note sustained on that key first.
- After SAVE or LOAD, a note whose note-off was lost ends at its next strike.
- MIDI clock pulses delivered at the same instant are all counted, and playback goes on. It used to stop until the next Start.
- FM-1: if the instrument on the MIDI IN jack sends Active Sensing, unplugging it ends the notes it held.

## Sound and effects

- The delay is one shared effect. Its settings are the same for every track and each track has its own send. The FX screens are in the order SENDS, DRIVE, MODULATION, DELAY, REVERB.
- The reverb is quieter in its tail. The hiss under long decays is gone and the tail fades out cleanly.
- The drum track is the PLAITS kit only. TOM and PERC use the modal engine. There are nine starting kits.
- Many synth and drum engines do less work for the same sound.
- With Polyphony on, the effect tails of the other tracks now end when nothing can be heard. An idle instrument no longer reports effects as still ringing, which could hold back SAVE and the project list.

## Punch effects

- Each key or pad of a punch effect picks one of its modes. The newest key held sets the mode. Sliding to another key changes the mode without restarting the effect.
- FM-1 keys: LOOP 1/2, 1/4 and 1/8 bar. ECHO 1/16 and 1/8. FILTER low-pass, high-pass and low-pass sweep. TREM 1/8 and 1/16.
- SMK-37 pads: each column is an effect, and its four pads are the modes.
- The PUNCH page is now one screen: FEEDBACK, AMOUNT and DEPTH. It shows the mode in use.

## Bootloader and clock

- JamesOS and JamesOS-K now run from m-bootloader 3.0. The update keeps the space reserved for saved projects untouched.
- The firmware sets the 396 MHz clock itself at start-up. The option to set a 396 MHz clock profile on SMK-37 family keyboards is gone, because it is no longer needed.
- A 1.0 instrument takes application updates only. Its bootloader is not written again.

## Screens

- The TEMPO screen shows the version with the build number, for example V1.0.1 BUILD 3597.
- The ARP page's cue line shows HOLD [ARP] ARP ON/OFF.
- The FX MOD RATE picture turns at the rate of the effect.
- The update, rescue and start-up screens use the same typeface as the rest of the instrument.

## FM-1

- Added Chord Entry. On the step grid of a synth track, hold the top right F# key with a step. Every key is then a note, and keys held together are the chord. OCT- and OCT+ change the octave. Press the F# key again to store the chord.
- Press EDIT while holding a step to turn the knobs into CHORD, EXTEND, VOICING and SPREAD. Press EDIT again to return to the step's own knobs.
- While a step is being edited, the black keys add or remove their sharps in the chord, as the white keys do.

## SMK-37 family keyboards

- Added Chord mode. Tap CHORD to switch it on or off. Every key plays a chord on the selected synth track. The drum track is not affected.
- In Chord mode the pads choose the chord: DIM, MIN, MAJ, SUS, 6, m7, M7 and 9. Other pads lock the chord, switch Key Mode, and move the voicing down or up.
- Switching Chord mode on also switches Polyphony on for that track.
- Added the CHORD screen. It shows the chord name large, with its notes, a keyboard, and VOICING, KEY, SCALE and LOCK.
- Added the CHORD PLAY screen, with the play styles SIMPLE, ADVANCED and FREE.
- HOLD and the sustain pedal hold whole chords. The arpeggiator takes every note of a chord. MIDI out sends the whole chord.
- K1 to K4 are the four main HOME knobs on every page. K5 to K8 are the knobs of the page shown.
- Added a HOME settings page: MASTER, WHEEL, ENGINE and PADS.
- The mod wheel has eight targets: the global filter, global heat, timbre, harmonics, morph, osc mix, and the rates of LFO 1 and LFO 2.
- With PADS set to DRUMS, the pads play the drum kit on every page that leaves them free.
- The master level starts full. The faders set the levels.
- SCALE now reaches the two patch pages, after the three LFO pages.
- Step entry from the keys. Hold keys and tap a step pad to place them on that step. Hold a step pad and play keys to set its notes and velocity.
- Hold a step pad and press CHORD to set the step's chord with the knobs.
- Fixed short notes that nobody played. A key could sound for an instant at full velocity while other keys were held.
- JamesOS-K now sets up its project storage on a keyboard that still holds data from the original firmware there. SAVE no longer shows STORE LOCKED on those keyboards.
- On the arranger's BLOCK screen, pads 1 to 7 mute tracks and drum lanes for the block and light where it mutes.
- Chord mode sounds the whole chord while the sequence plays.
- The hint MONO: SEQUENCER RUNNING is gone.

## From your computer

- JamesOS 1.0 speaks JCP, the JamesOS Control Protocol. Software on a computer can read and change settings, steps, patterns, the arrangement and project slots while the instrument plays. The protocol is open: see [the control protocol](https://gjelly.com/JamesOS/protocol).
- A program can read and set the engine a track plays, and which of its three sounds each drum lane plays. Setting an engine changes nothing else on the track.
- `jamesos` is a command line built on it. One line reads or changes one musical thing, and the answer is what the instrument now holds: see [the command line](https://gjelly.com/JamesOS/cli).
- `tools/fm1_install.py`, for installing from this source tree, can be used with other instruments of the same model connected. After the restart it tells the instrument it wrote from the others by how long each has been running, and says so when it cannot tell which one came back.

## Known issues

- The click track setting and the MPE track are not saved. Both are off at power-on.
- The click has no count-in under an external MIDI clock.
- With external clock, JamesOS can join two to three beats late if a master starts clock and playback together.
- Tracks with different step rates can drift at some tempos.
- Drum retrigger repeats can land up to 4.9 ms early.

## Files

Builds: FM-1 `FM-1_9673597`, SMK-37 family `SMK-37 Pro_9653597`. Each instrument has two packages: one with the bootloader, for an instrument on 1.0b or the original firmware, and one without, for an instrument already on m-bootloader. The FM-1 has a third, for an FM-1 on the original V16 firmware: it also clears the space for saved projects, which V16 fills with its own data. The installer at https://gjelly.com/JamesOS/install picks the right one. The files and their SHA-256 sums are attached to the [GitHub release](https://github.com/aarongrando/JamesOS/releases/tag/v1.0.1).
