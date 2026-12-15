# JamesOS

<p align="center">
  <img src="assets/jamesos-start.png" alt="JamesOS" width="200">
</p>

JamesOS is independent, open-source firmware for the **M-VAVE FM-1**. It turns the FM-1 into a complete groovebox: polyphonic synths, a drum kit, and a sequencer and song arranger that carry a song from the first loop to the last bar. **JamesOS-K** brings the same sounds and workflow to **SMK-37 family keyboards**, such as the M-VAVE SMK-37 Pro.

A [Gjelly](https://gjelly.com/JamesOS) project by Aaron Grando, a.k.a. James Os.

**[Install or update](https://gjelly.com/JamesOS/install)** · **[FM-1 manual](https://gjelly.com/JamesOS/manual)** · **[SMK-37 Pro manual](https://gjelly.com/JamesOS/manual-k)** · **[What's new](https://gjelly.com/JamesOS/whats-new)** · **[Command line](https://github.com/aarongrando/jamesos-cli)**

## Current release

**1.0.1 · Build 3597 · December 8, 2026**

| Product | Device | Firmware identity |
| --- | --- | --- |
| JamesOS | M-VAVE FM-1 | `FM-1_9673597` |
| JamesOS-K | SMK-37 family keyboards | `SMK-37 Pro_9653597` |

Both products share this source tree. Each has its own firmware packages and control layout. The browser [Project Editor](https://gjelly.com/editor) works with the FM-1.

[Release notes](docs/RELEASE-1.0.md) · [Firmware and source downloads](https://github.com/aarongrando/JamesOS/releases/tag/v1.0.1)

## Screens

### JamesOS · FM-1

<table>
  <tr>
    <td align="center"><a href="docs/images/1.0/fm1-chord-step.png"><img src="docs/images/1.0/fm1-chord-step.png" alt="JamesOS · FM-1: a step that holds a chord" width="320"></a><br>A chord on a step</td>
    <td align="center"><a href="docs/images/1.0/fm1-block.png"><img src="docs/images/1.0/fm1-block.png" alt="JamesOS · FM-1: the arranger's BLOCK screen" width="320"></a><br>BLOCK in the arranger</td>
  </tr>
  <tr>
    <td align="center"><a href="docs/images/1.0/fm1-lfo-sync.png"><img src="docs/images/1.0/fm1-lfo-sync.png" alt="JamesOS · FM-1: an LFO synced to one bar" width="320"></a><br>An LFO synced to one bar</td>
    <td align="center"><a href="docs/images/1.0/fm1-punch.png"><img src="docs/images/1.0/fm1-punch.png" alt="JamesOS · FM-1: punch effects in the LOOP 1/4 mode" width="320"></a><br>Punch effects</td>
  </tr>
</table>

### JamesOS-K · SMK-37 family

<table>
  <tr>
    <td align="center"><a href="docs/images/1.0/smk37-home.png"><img src="docs/images/1.0/smk37-home.png" alt="JamesOS-K: sound controls" width="320"></a><br>Sound controls</td>
    <td align="center"><a href="docs/images/1.0/smk37-chord.png"><img src="docs/images/1.0/smk37-chord.png" alt="JamesOS-K: the CHORD screen" width="320"></a><br>Chord mode</td>
  </tr>
  <tr>
    <td align="center"><a href="docs/images/1.0/smk37-step-edit.png"><img src="docs/images/1.0/smk37-step-edit.png" alt="JamesOS-K: editing a held step" width="320"></a><br>Step editing</td>
    <td align="center"><a href="docs/images/1.0/smk37-mixer.png"><img src="docs/images/1.0/smk37-mixer.png" alt="JamesOS-K: the mixer" width="320"></a><br>Mixer</td>
  </tr>
</table>

## Make sounds, patterns and songs

- **Synthesis:** 24 Plaits engines, 128 starting sounds, three synth tracks and a four-lane drum kit made with Plaits percussion. The engines are published on their own as [JamesOS Plaits](https://github.com/aarongrando/jamesos-plaits).
- **Polyphony:** every synth track can be polyphonic, while the sequence plays too, and a step can hold a chord of up to four notes. MPE controllers are supported. On SMK-37 family keyboards, Chord mode turns every key into a full chord.
- **Patterns and songs:** patterns of up to 64 steps with conditions, an arpeggiator, drum retrigger, and a song arranger of up to 64 blocks. Each block can mute tracks, play a fill and carry two song values that your sounds can follow.
- **Sound shaping:** track filters, envelopes, glide and a low-pass gate, two modulation patch slots per track, track LFOs and a global LFO. LFOs can follow the tempo.
- **Effects and mixing:** drive and modulation per track, a shared delay and a shared reverb with sends, master mix controls, and punch effects to play a song live.
- **Projects:** 12 named save slots. On the FM-1 the browser Editor backs up and restores project files.
- **From your computer:** JCP, an open control protocol, and the [jamesos command line](https://github.com/aarongrando/jamesos-cli) read and edit a song while it plays, for you, a script or an AI assistant.
- **Interface:** an HD display with control graphics, filter and envelope curves, and screen-reader support over USB MIDI.

## What's new in 1.0

Polyphony on every synth track, chords on a step, an arranger whose blocks have settings of their own, LFOs that lock to the tempo, a click track with a count-in, and punch effects with modes. On SMK-37 family keyboards, Chord mode and the main sound knobs under your hand on every page. Both products now start from [m-bootloader](https://github.com/jvitkauskas/m-bootloader) 3.0.

See the [release notes](docs/RELEASE-1.0.md) for details.

## Install or update

1. Save your work and make a backup. **On an FM-1 running M-VAVE V16, installation clears all 12 project slots.**
2. Connect your instrument with a USB data cable. Open the [installer](https://gjelly.com/JamesOS/install) in Chrome or Edge on a computer and choose **Find instruments**.
3. Check the instrument and version shown, then follow the prompts. Keep the instrument switched on and connected until the installer confirms the final restart.

**Already on JamesOS 1.0a?** You can upgrade without reinstalling M-VAVE firmware. On FM-1 builds 2012 and 2014, connect only that FM-1 and choose **Install both steps**. The installer goes through build 3124 first. Builds 2103, 2104, 2105 and 2108 update in one step.

**On Felucca 1.8.2 through 1.8.5?** Back up your projects and sounds, stop playback and close the Felucca editor. You can install directly on the FM-1. JamesOS cannot open Felucca projects or sounds. For other FM-1 firmware, see [MIDI MODE and M-Flasher](https://gjelly.com/JamesOS/manual#midi-mode).

The installer also supports JamesOS and JamesOS-K from 1.0b onward, M-VAVE V15 and V16, and MKE-P37 firmware 004. It asks before installing m-bootloader 3.0. Once that bootloader is installed, the installer cannot take you back to 1.0b. Interrupting an update can leave the instrument unresponsive.

### Existing projects

Updating JamesOS keeps your saved slots in place. For 1.0a projects, [convert a copy in the Editor](https://gjelly.com/JamesOS/manual#projects-from-1-0a) after updating. Keep the originals until you’ve checked the converted projects. Projects saved with 1.0b load in 1.0, but 1.0b cannot open projects saved with 1.0. Projects saved on the Public Test Realm may need the PTR to open.

## Accessibility

The [FM-1 Screen Reader](https://charlesvestal.github.io/fm1-reader/) reads page names, selected items, control values and messages over USB MIDI. Open it in Chrome or Edge and choose **Connect**.

## Known issues

- The click track setting and the MPE track are not saved. Both are off at power-on.
- The click has no count-in under an external MIDI clock.
- With external clock, JamesOS can join two to three beats late if a master starts clock and playback together.
- Tracks with different step rates can drift at some tempos.
- Drum retrigger repeats can land up to 4.9 ms early.

To [report a problem](https://github.com/aarongrando/JamesOS/issues), include your device, firmware build, the steps that lead to it and what happened.

## Build from source

See [Build instructions](docs/BUILD.md) for the build-3597 commands and the host tests. Both products are built with the open pi32v2 LLVM compiler and the pinned AC79 SDK. The Plaits engines are a git submodule: run `git submodule update --init firmware/plaits` after cloning.

| Directory | Contents |
| --- | --- |
| `firmware/` | Application, loader, hardware support and synthesis libraries; `firmware/plaits` is the [jamesos-plaits](https://github.com/aarongrando/jamesos-plaits) package |
| `assets/` | Inputs for generated firmware data |
| `tools/` | Build, packaging and device utilities |
| `tests/` | Host regression tests and comparison fixtures |
| `web/` | The firmware built for the browser |
| `docs/` | Build instructions, release notes and component notices |

## Licence and credits

JamesOS firmware is **GPL-3.0-only**; see [LICENSE](LICENSE). Third-party components keep their own terms, listed in [Third-party notices](docs/legal/THIRD-PARTY-NOTICES.md).

Built on [Dinghy](https://github.com/zvenson/dinghy) by zvenson and [Felucca](https://github.com/hugelton/Felucca) by Leo Kuroshita and Hügelton Instruments, with [SLOOP](https://github.com/isod89/sloop-fm1) contributions. The JamesOS Plaits package is GPL-3.0-only as a whole; the Plaits, Braids and stmlib files by Emilie Gillet keep their MIT notices. [m-bootloader](https://github.com/jvitkauskas/m-bootloader) is MIT. JamesOS-K's SMK-37 input and display support derive from M. Geisler's Felucca SMK-37 port. The HD interface uses Chakra Petch under the SIL Open Font License; see the [font notice](docs/legal/HD-FONT-NOTICE.md).

JamesOS and JamesOS-K are independent community projects, unaffiliated with M-VAVE or Mutable Instruments.
