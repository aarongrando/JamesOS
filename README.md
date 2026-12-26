# JamesOS

<p align="center">
  <img src="assets/jamesos-start.png" alt="JamesOS" width="200">
</p>

JamesOS is independent, open-source firmware for the **M-VAVE FM-1**. It turns the FM-1 into a complete groovebox: polyphonic synths, a drum kit, and a sequencer and song arranger that carry a song from the first loop to the last bar. **JamesOS-K** brings the same sounds and workflow to **SMK-37 family keyboards**, such as the M-VAVE SMK-37 Pro.

A [Gjelly](https://gjelly.com/JamesOS) project by Aaron Grando, a.k.a. James Os.

**[Install or update](https://gjelly.com/JamesOS/install/ptr)** · **[FM-1 manual](https://gjelly.com/JamesOS/manual)** · **[SMK-37 Pro manual](https://gjelly.com/JamesOS/manual-k)** · **[What's new](https://gjelly.com/JamesOS/whats-new)** · **[Command line](https://github.com/aarongrando/jamesos-cli)**

## Public Test Realm · 1.1 · Build 9256

This is the release candidate for JamesOS 1.1.

Runs on every M-VAVE FM-1, older and newer, and as JamesOS-K on the SMK-37 Pro, SMK-37 Elite, Donner Starrykey 37 Play and EROK MKE-P37.

The [PTR guide](https://gjelly.com/JamesOS/ptr) lists the current build for each instrument. Open the [installer](https://gjelly.com/JamesOS/install/ptr) in Chrome or Edge and connect your instrument with a USB data cable. The installer selects the matching package. Keep your instrument switched on and connected until the update finishes.

**Back up your projects first.** Projects saved with build 9256 need a compatible 1.1 build. Stable 1.0.1 and PTR 3989 cannot open them.

## FM-1 drums

Tap **EDIT** to reach **KIT LEVEL** and tap it again to open **KIT SHAPE**. Use SELECT to choose a drum. The four knobs set SOUND, PITCH, DECAY and TONE for that row. To lock a parameter on a step, hold SEQ and press HOME. Hold a step and turn the knob, then press SEQ to return to the grid.

## JamesOS-K drums

Tap **FADER BANK** to reach **KIT SHAPE**. Each top knob selects a sound for one drum. Use K5 to select a row and K6 through K8 to change pitch, decay and tone. On the drum track, tap **NOTE REPEAT** and hold a lit pad. Turn K7 to change the sound on that step alone.

See [keyboard controls](docs/CONTROLS.md) and [parameter locks](docs/PARAMETER-LOCKS.md) for step editing, patterns and live playing.

## Source

The [build instructions](docs/BUILD.md) describe the compiler, SDK and per-instrument commands. The [source archive](https://github.com/aarongrando/JamesOS/releases/tag/v1.1-ptr-9256) includes the Plaits files. After cloning this repository, run `git submodule update --init firmware/plaits`.

To [report an issue](https://github.com/aarongrando/JamesOS/issues), include PTR and the build number on the TEMPO screen in the title. Include your model, what you did and what you heard or saw.

## Licence and credits

JamesOS firmware is **GPL-3.0-only**. See [LICENSE](LICENSE). Third-party components keep their own terms, listed in [Third-party notices](docs/legal/THIRD-PARTY-NOTICES.md).

Built on [Dinghy](https://github.com/zvenson/dinghy) by zvenson and [Felucca](https://github.com/hugelton/Felucca) by Leo Kuroshita and Hügelton Instruments, with [SLOOP](https://github.com/isod89/sloop-fm1) contributions. MIDI out and the USB AUDIO setting began in [HomoHabilis's fork of JamesOS](https://github.com/HomoHabilis/JamesOS). The JamesOS Plaits package is GPL-3.0-only as a whole; the Plaits, Braids and stmlib files by Emilie Gillet keep their MIT notices. [m-bootloader](https://github.com/jvitkauskas/m-bootloader) is MIT. JamesOS-K's SMK-37 input and display support derive from M. Geisler's Felucca SMK-37 port. The HD interface uses Chakra Petch under the SIL Open Font License; see the [font notice](docs/legal/HD-FONT-NOTICE.md).

JamesOS and JamesOS-K are independent community projects, unaffiliated with M-VAVE or Mutable Instruments.
