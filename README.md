# JamesOS

<p align="center">
  <img src="assets/jamesos-start.png" alt="JamesOS" width="200">
</p>

JamesOS is independent, open-source firmware for the **M-VAVE FM-1**. It turns the FM-1 into a complete groovebox: polyphonic synths, a drum kit, and a sequencer and song arranger that carry a song from the first loop to the last bar. **JamesOS-K** brings the same sounds and workflow to **SMK-37 family keyboards**, such as the M-VAVE SMK-37 Pro.

A [Gjelly](https://gjelly.com/JamesOS) project by Aaron Grando, a.k.a. James Os.

**[Install or update](https://gjelly.com/JamesOS/install)** · **[FM-1 manual](https://gjelly.com/JamesOS/manual)** · **[SMK-37 Pro manual](https://gjelly.com/JamesOS/manual-k)** · **[What's new](https://gjelly.com/JamesOS/whats-new)** · **[Command line](https://github.com/aarongrando/jamesos-cli)**

## Public Test Realm

This is the `ptr` branch: the source of the JamesOS Public Test Realm, where changes reach JamesOS first while they are still moving. The stable release, JamesOS 1.0.1, is on [`main`](https://github.com/aarongrando/JamesOS/tree/main).

**1.1 PTR · Build 3610**

| Product | Device | Firmware identity |
| --- | --- | --- |
| JamesOS | M-VAVE FM-1 | `FM-1_9673610` |

This build is for the FM-1. **Back up your projects before you install it:** what you save on a Public Test Realm build may not open on JamesOS 1.0.

[What's in it](https://gjelly.com/JamesOS/ptr) · [Firmware and source downloads](https://github.com/aarongrando/JamesOS/releases/tag/v1.1-ptr-3610)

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

1. Save your work into a named slot on the instrument.
2. Open the [Public Test Realm installer](https://gjelly.com/JamesOS/install/ptr) in Chrome or Edge on a desktop computer.
3. Connect your instrument with a USB data cable and follow the installer. It chooses the right package for your instrument.
4. Keep it switched on and connected until the installer reports that it is done.

This build installs on an FM-1 over JamesOS 1.0, a released 1.0b build or M-VAVE's original V15 firmware. A first install also replaces the bootloader with m-bootloader 3.0, and the installer asks you to confirm first; after that it cannot put 1.0b back. Changing firmware can overwrite saved data, and an interrupted update can leave the instrument unresponsive.

### Existing projects

The install keeps the saved projects where they are. A project saved on a Public Test Realm build may not open on JamesOS 1.0, and taking it back to 1.0 is not promised. An FM-1 on the original V16 firmware takes [JamesOS 1.0](https://gjelly.com/JamesOS/install) first. An FM-1 that still runs 1.0a returns to the original V15 firmware first. To go back to the release, install JamesOS 1.0 from [its installer](https://gjelly.com/JamesOS/install).

## Accessibility

The [FM-1 Screen Reader](https://charlesvestal.github.io/fm1-reader/) reads page names, selected items, control values and messages over USB MIDI. Open it in Chrome or Edge and choose **Connect**.

## Known issues

What is known about this build is under [Known for now](https://gjelly.com/JamesOS/ptr#known) on the Public Test Realm page.

To [report a problem](https://github.com/aarongrando/JamesOS/issues), put PTR and the build number from the TEMPO screen in the title, and include your device, the steps that lead to it and what happened.

## Build from source

See [Build instructions](docs/BUILD.md) for the build-3610 commands and the host tests. Both products are built with the open pi32v2 LLVM compiler and the pinned AC79 SDK. The Plaits engines are a git submodule: run `git submodule update --init firmware/plaits` after cloning.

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

Built on [Dinghy](https://github.com/zvenson/dinghy) by zvenson and [Felucca](https://github.com/hugelton/Felucca) by Leo Kuroshita and Hügelton Instruments, with [SLOOP](https://github.com/isod89/sloop-fm1) contributions. MIDI out and the USB AUDIO setting began in [HomoHabilis's fork of JamesOS](https://github.com/HomoHabilis/JamesOS). The JamesOS Plaits package is GPL-3.0-only as a whole; the Plaits, Braids and stmlib files by Emilie Gillet keep their MIT notices. [m-bootloader](https://github.com/jvitkauskas/m-bootloader) is MIT. JamesOS-K's SMK-37 input and display support derive from M. Geisler's Felucca SMK-37 port. The HD interface uses Chakra Petch under the SIL Open Font License; see the [font notice](docs/legal/HD-FONT-NOTICE.md).

JamesOS and JamesOS-K are independent community projects, unaffiliated with M-VAVE or Mutable Instruments.
