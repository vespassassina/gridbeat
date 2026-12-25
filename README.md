# Gridbeat

Instruments you play as pictures, for the M-VAVE FM-1: drum machines, bass, drones, and bases to play over.

<img src="docs/img/screen.png" width="240" alt="Gridbeat on the FM-1's screen">

## Where it comes from

Gridbeat is inspired by [h1](https://github.com/jakehandy/h1) by Jake Handy (MIT), and adapts its interface.

**Kept from h1:** the looper, the layers, the sequencer, the arpeggiator, the metronome, USB audio, the way the
controls work. That is Jake Handy's work and it is very good.

**Changed:** h1's instruments and recorded sounds are gone. Every sound here is synthesised by our own code.

**Added:**
- 17 instruments, each with eight algorithms, each algorithm with its own animation
- three drum machines, two of them after the TR-808 and TR-909 (synthesised from published figures, no samples)
- per-sound level, tune and decay, on a drum screen laid out like a small groove box
- ready-made bases (house, hip hop, dub, waltz)
- instructions on the screen

It stands on [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and felucca-bsp, from
Felucca by Leo Kuroshita, Hügelton Instruments.

## Instruments

ACID, BLOOM, CANON, CHIP, CHOIR, DISC WARS, DRONE, EIGHT, ENSEMBLE, FM, GROWL, KALIMBA, LIGHTCYCLE, NINE,
RUBBER, STRING, SYNTH.

## How it works

Press **OCT- and OCT+ together** for the instructions on the screen.

| Control | Does |
|---|---|
| PRESETS | instrument |
| ALGORITHM | its sound, eight each |
| KNOB 1 to 4 | shape it |
| SELECT | tempo |
| REC | record a loop; again to end it; once more for a new layer |
| PLAY | start and stop |
| PLAY held | layers: mute, solo, volume, delete; song parts |
| PLAY held, turn PRESETS | listen to a base. REC keeps it, HOME drops it |
| SEQ | step sequencer |
| HOME held | silence |
| OCT- and OCT+ held | the USB port hosts a MIDI keyboard (needs a powered hub) |

### Drum machines

On EIGHT, NINE and CHIP the black keys pick a sound and the white keys are the sixteen steps.
KNOB 1 is level, KNOB 2 tune, KNOB 3 decay (kick, snare, hats, cymbal). EDIT switches to the kit knobs.
Hold SAVE to reset the sound, longer for the whole machine.

### USB audio

The FM-1 shows up as a USB audio input with ten channels: the master on 1 and 2, then four stereo stems.

## Install

You need an FM-1, a USB data cable and Python 3. Back up what you care about first: flashing replaces the
firmware on the device.

1. Download `gridbeat.fwsc` from the releases page, or build it (below).
2. Get the flasher and its packages:

```bash
git clone --recursive https://github.com/vespassassina/gridbeat.git
```

```bash
cd gridbeat && python3 -m venv .venv && .venv/bin/pip install mido python-rtmidi pyusb libusb-package
```

3. Plug the FM-1 in, then:

```bash
.venv/bin/python base/tools/fm1_install.py gridbeat.fwsc
```

`--info` reads what is on the device and changes nothing. An interrupted install resumes when run again.

**Not tested with this firmware:** installing from the official M-VAVE V15, or going back to it. We have
flashed it over other fm1-base firmwares. Know your way back before you flash.

## Build

macOS or Linux, with docker or podman for the device build.

```bash
./tools/setup.sh
```

```bash
./build.sh
```

The result is `app/build/gridbeat.fwsc`. `./build.sh --host` builds the simulator. Tests:

```bash
tests/run_tests.sh
```

## Layout

- `core/` sounds, pictures and the interface, plain C
- `app/` the FM-1 side: keys, screen, audio, USB
- `tests/` the tests
- `base/` fm1-base, a submodule

## Licence

MIT. See [LICENSE](LICENSE).
