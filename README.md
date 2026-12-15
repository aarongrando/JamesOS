# JamesOS

<p align="center">
  <img src="assets/jamesos-start.png" alt="JamesOS" width="200">
</p>

JamesOS is independent, open-source firmware for the **M-VAVE FM-1**. It turns the FM-1 into a complete groovebox: polyphonic synths, a drum kit, and a sequencer and song arranger that carry a song from the first loop to the last bar. **JamesOS-K** brings the same sounds and workflow to **SMK-37 family keyboards**, such as the M-VAVE SMK-37 Pro.

A [Gjelly](https://gjelly.com/JamesOS) project by Aaron Grando, a.k.a. James Os.

**[Install or update](https://gjelly.com/JamesOS/install/ptr)** · **[FM-1 manual](https://gjelly.com/JamesOS/manual)** · **[SMK-37 Pro manual](https://gjelly.com/JamesOS/manual-k)** · **[What's new](https://gjelly.com/JamesOS/whats-new)** · **[Command line](https://github.com/aarongrando/jamesos-cli)**

## Public Test Realm

The `ptr` branch holds the source for the JamesOS Public Test Realm. This is where you can play the newest features on your FM-1. The stable release, JamesOS 1.0.1, is on [`main`](https://github.com/aarongrando/JamesOS/tree/main).

**1.1 PTR · Build 3986**

| Product | Device | Firmware identity |
| --- | --- | --- |
| JamesOS | M-VAVE FM-1 | `FM-1_9673986` |

**Back up your projects before installing.** What you save on the Public Test Realm may not open on JamesOS 1.0.1.

[What's in it](https://gjelly.com/JamesOS/ptr) · [Firmware and source downloads](https://github.com/aarongrando/JamesOS/releases/tag/v1.1-ptr-3986)

## Sync the FM-1 to another instrument

Open **TEMPO** with **OCT− + GLO**. Set **CLOCK SOURCE** on knob 3 to **CLK/PLAY**. Send MIDI Start and clock over USB or MIDI IN. The FM-1 plays step one on the first clear clock pulse while it measures the tempo. Route the clock to the FM-1 only once. A burst of pulses can delay the start.

- **Start** plays from the beginning. **Continue** resumes a paused pattern or song.
- A **Song Position Pointer of zero** cues the beginning for the next Start or Continue. It keeps the measured tempo. A later position displays **SPP NOT SUPPORTED**. Send Start to play from the beginning.
- **Song mode** starts with the opening block’s pattern and mutes, even when another pattern was selected. Queued pattern changes get priority if the screen is busy at the bar line.
- Choose **CLOCK** to follow tempo and start playback by hand.

## Light and colour on the FM-1

On HOME, look at the black gaps between the peaks of **TIMBRE**. Light fades over four pixels around the wave, even as the white glint moves. Turn **DRIVE TONE**, switch the **HEAT** type or shorten **DELAY TIME**. The steps, small numbers and spaces inside each shape are easier to read.

- **Colour follows the icon.** Assign an LFO to an FX send. A gold send keeps a gold glow, even on a green track.
- **Curves.** The same soft light follows the envelope, filter and compressor curves. The mixer labels keep their raised lettering.

## Playing the 1.1 PTR

**QuickSave while the loop plays.** Start with a project saved in a slot and use the FM-1’s internal clock. Hold REC and press SAVE. When you see **SAVE ON STOP**, try a new bass line or turn a few knobs. The queued save keeps the version you heard when you pressed SAVE. Press REC + SAVE again to cancel. Otherwise stop, let the sound fade and wait for **SAVED** before switching off. If you follow MIDI clock, stop before saving.

- **Faster screen updates.** The FM-1 redraws smaller areas as you edit a graph or change pages. The SAVE browser reads the highlighted slot first.
- **A new starting sound.** INIT opens with a polyphonic ANALOG VCF patch on track 1, tape delay and Space reverb. Saved projects keep their own sounds.
- **More room for voices.** Plaits and the effects use less processing time. Two synth tracks can start in the same audio block after silence when the engines and available processing time allow it. The six-operator FM engines decode factory patches on demand.

## Coming from JamesOS 1.0.1?

- **Hold a chord and start the sequencer.** POLY tracks share voices across pages and during playback. You can play chords on SPEECH, PARTICLES and STRING, and on tracks with MODEL modulation.
- **Recall the saved mix mid-loop.** Hold OCT− and press SAVE to bring back the saved sounds, kit and master effects. Keep your current steps, mutes and tempo.
- **Connect another instrument.** Send notes from the keys, sequencer, arpeggiator and drum kit over USB MIDI. Choose OFF, CLOCK, CLK/PLAY or SEND for CLOCK SOURCE. More knobs respond to MIDI CC, including filters, sends and LFOs.
- **Record at full level.** Set USB AUDIO to FULL on TEMPO to record independently of the MASTER knob. Choose MASTER to follow the knob.
- **Also in 1.1** are shaded pixel graphics, smoother modulation, tempo-synced TREM and the `jamesos silence` command for a stopped instrument.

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

The application update works over JamesOS 1.0, 1.0.1 and earlier PTR builds. The installer also supports M-VAVE V15, JamesOS 1.0a and 1.0b, and Felucca 1.8.2 through 1.8.5. It guides you through an extra step on early 1.0a builds.

### Existing projects

The PTR update leaves saved projects in place. From M-VAVE V16, install [JamesOS 1.0.1](https://gjelly.com/JamesOS/install) first. That step clears the V16 project slots. The [stable installer](https://gjelly.com/JamesOS/install) also takes an FM-1 back to JamesOS 1.0.1.

## Accessibility

The [FM-1 Screen Reader](https://charlesvestal.github.io/fm1-reader/) reads page names, selected items, control values and messages over USB MIDI. Open it in Chrome or Edge and choose **Connect**.

## Known issues

See [Playing at the limits](https://gjelly.com/JamesOS/ptr#known) for details on voice allocation and MIDI behavior.

To [report a problem](https://github.com/aarongrando/JamesOS/issues), put PTR and the build number from the TEMPO screen in the title, and include your device, the steps that lead to it and what happened.

## Build from source

See [Build instructions](docs/BUILD.md) for the build commands for 3986. Both products are built with the open pi32v2 LLVM compiler and the pinned AC79 SDK. The Plaits engines are a Git submodule. Run `git submodule update --init firmware/plaits` after cloning.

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
