<p align="center">
  <img src="docs/images/cover.png" alt="Cardbox: Compose, Arrange, Record, Design. A clip groovebox for the M-VAVE FM-1" width="100%">
</p>

<p align="center">
  <b>C</b>ompose · <b>A</b>rrange · <b>R</b>ecord · <b>D</b>esign<br>
  <i>Open-source firmware that turns the little M-VAVE FM-1 into a pocket groovebox that thinks like a DAW.</i>
</p>

<p align="center">
  <img alt="version 0.6" src="https://img.shields.io/badge/version-0.6-e2262e?style=flat-square">
  <img alt="status: early beta" src="https://img.shields.io/badge/status-early%20beta-e8ba4a?style=flat-square">
  <img alt="licence GPL-3.0" src="https://img.shields.io/badge/licence-GPL--3.0-125c3e?style=flat-square">
  <img alt="for the M-VAVE FM-1" src="https://img.shields.io/badge/for-M--VAVE%20FM--1-e8ba4a?style=flat-square">
  <img alt="5 lanes, 8 drums, 5 synth engines" src="https://img.shields.io/badge/lanes-5-0c0d10?style=flat-square">
</p>

<p align="center">
  <a href="https://github.com/alex32125/cardbox/releases/download/v0.6/cardbox_v0.6.fwsc"><img alt="Download the firmware, v0.6 beta" src="https://img.shields.io/badge/download%20firmware-v0.6%20beta-e2262e?style=for-the-badge"></a>
  <a href="https://github.com/alex32125/cardbox/releases/tag/v0.6"><img alt="Release notes for v0.6" src="https://img.shields.io/badge/release%20notes-v0.6-125c3e?style=for-the-badge"></a><br>
  <sub>⬇️ <a href="https://github.com/alex32125/cardbox/releases/download/v0.6/cardbox_v0.6.fwsc"><code>cardbox_v0.6.fwsc</code></a> · 596 KB · early beta</sub>
</p>

> [!WARNING]
> **Version 0.6: early beta.** Cardbox is young. Expect rough edges and changes between versions, and back up
> anything you care about. Read [Safety](#%EF%B8%8F-safety) before you install it on your FM-1: the unit has one
> firmware bank and no recovery button. Found a bug? [Open an issue](https://github.com/alex32125/cardbox/issues). 🙏

---

## 👋 Hi, this is Cardbox

You hit **REC**, you play, and the music lands on a **timeline**, just like in your DAW. You don't program patterns,
juggle slots or build a song chain. You jam, the takes become clips, and you shape them into a song right there on
the device.

Cardbox has **one drum lane** (eight synthesized drums) and **four synth lanes** (five sound engines, an
arpeggiator, scale lock), plus **delay, reverb, drive, crush and lo-fi**. It all fits in a pocket synth with a
240 × 240 screen, dressed up as a high-stakes card table. 🃏

> Each lane is a suit: the **★ joker** plays drums, and **♠ ♥ ♦ ♣** are the four synths. Pages are a hand of
> cards, values sit on poker chips, and "SAVED!" lands like a rubber stamp.

## ✨ Why it's different: a DAW workflow in your pocket

Most grooveboxes are built around **patterns**: you program a loop into a slot, then chain slots into a song, and
when you get home you rebuild the whole thing in your DAW. Cardbox skips all that and works the way your DAW's
**arrangement view** does:

<p align="center">
  <img src="docs/images/workflow.svg" alt="Most grooveboxes: pattern, slots, chain, rebuild in the DAW. Cardbox: press REC and play, and it lands on the timeline as a clip" width="100%">
</p>

| | What it means for you |
| --- | --- |
| 🎙️ **Record straight to the timeline** | What you play is quantized and written as a clip at the playhead. Takes grow bar by bar, rests included, so a 6-bar idea stays one 6-bar clip. |
| 🔁 **Loop and overdub** | Set a loop range and keep layering, pass after pass, like loop recording in a DAW. |
| ↩️ **Undo the last take** | Tap REC twice. The arrangement and every clip the take touched go back exactly as they were. |
| ✂️ **Real clip editing** | Copy, paste (linked or unique), move, resize, split and glue clips. Then dive into a note-card step editor, a piano roll or a drum grid. |
| 🔌 **Plays nicely with your DAW** | It sends or follows MIDI clock, start/stop and song position over USB, TRS or Bluetooth. Each lane sends its notes on **its own MIDI channel**, so your DAW records drums and four synths onto separate tracks in one pass. |
| 🎹 **Arp-aware takes** | Takes record the chord you held, not the arp's notes, so you can change the arp later and the clip follows. Your DAW still receives what the arp plays. |

<p align="center">
  <img src="docs/images/daw-sync.svg" alt="Cardbox sends clock and per-lane notes over USB-MIDI to a DAW, or follows the DAW's clock" width="100%">
</p>

So you can **sketch a whole song on the couch**, plug in, press play, and it's in your DAW as five clean MIDI
tracks, in time. 🎉

## 🆕 New in 0.6: lights and the newer FM-1

- **The whole panel glows.** Every button now has the same soft backlight as the keys, so you can find your way
  around in the dark, and the buttons that are on still light up fully. **KEY LIGHT** (Global, last row) switches the
  glow for keys and buttons together: **GLOW** (the default) or **LIT ONLY**.
- **A light show at power-on.** A light runs across the keys from left to right, then the buttons swell up and
  settle into the glow (about 0.7 s).
- **Works with the newer FM-1 flash chip.** FM-1s made since late 2026 use a different flash chip, the UC25HQ80
  (flash ID `0xB36014`). Older Cardbox versions didn't recognise it, so they couldn't save songs or take updates on
  those units. 0.6 accepts both the original Puya chip and the new one.

## 🆕 New in 0.5: the Connections update

<p align="center">
  <img src="docs/screenshots/28_bluetooth.png" alt="Global: Bluetooth on, a computer connected" width="32%">
  <img src="docs/screenshots/29_usb_host.png" alt="Global: a MiniLab 3 connected over USB HOST" width="32%">
  <img src="docs/screenshots/27_table_16_rows.png" alt="THE TABLE, slots 9 to 16" width="32%">
</p>

- **Bluetooth MIDI (Global: BLUETOOTH).** Off until you turn it on. Your FM-1 shows up as **Cardbox XXXX** on a
  Mac, an iPhone or iPad, or a Windows BLE-MIDI host, with no pairing. Notes and clock go both ways, like USB, and
  **MIDI CLOCK BLUETOOTH** follows the other side's clock.
- **Play it from a Bluetooth keyboard (Global: BT DEVICE).** Put the cursor on BT DEVICE, turn a knob to the
  keyboard's name, and it connects. Devices that insist on pairing aren't supported yet.
- **Play it from a USB controller (Global: USB HOST).** Plug a class-compliant USB-MIDI controller, like a
  MiniLab 3, into the FM-1 and play the selected lane from it. The FM-1 can't power the controller, so put both on a
  **powered USB hub** or a powered OTG adapter. While USB HOST is on there's no computer on the port (no DAW, no
  update over USB). Plugged into a computer at power-on, Cardbox stays its device, so updates always get in.
- **THE TABLE has 16 rows.** Two pages of eight: SELECT past row 8 turns the page, and HOME + a white key launches
  the row on the page you see. Songs from 0.4 keep their eight rows.
- **Safe radio:** if the firmware ever crashes with Bluetooth on, the next start leaves it off and tells you, so a
  radio problem can't lock up your FM-1.
- **Browse sounds by style (Sound: PRESET page).** Every synth preset has a style (BASS, LEAD, PAD, KEYS, PLUCK, BELL,
  ORGAN, SUPER, FX). KNOB 1 picks the style, KNOB 2 steps through its list, and the PRESETS knob now stays inside the
  style: a supersaw is followed by the next supersaw, not by whatever number comes next.
- **The envelope pages draw the envelope.** AMP, FILT and MOD ENV show the attack, decay, sustain and release as a shape
  above the four knobs' numbers.
- **Keys that glow (Global: KEY LIGHT).** Every note key now glows dimly so you can find the keyboard in the dark;
  LIT ONLY gives the old look back.
- **Clear a bar (Clip view: HOME+SCL twice).** Empties the bar under the cursor; the rest of the clip stays.
- **One note of a chord (Clip view: HOME+ALGO).** The knobs edit the whole chord at the cursor as one, or just one
  of its notes (a longer bass note under a chord, the top note up a third).

## 🆕 New in 0.4

<p align="center">
  <img src="docs/screenshots/24_the_table.png" alt="THE TABLE: five lanes of clip slots" width="32%">
  <img src="docs/screenshots/25_chords.png" alt="The CHORD page: one key plays a chord" width="32%">
  <img src="docs/screenshots/26_performance_fx.png" alt="Performance FX: GLITCH, FILTER, STOP, THROW" width="32%">
</p>

- **THE TABLE (HOME+FX, or tap HOME): play live like a DAW's session view.** Five lanes by eight slots, each slot
  a clip. The five lowest white keys launch each lane's clip in the selected row, HOME + a white key a whole row,
  now or on the next beat, bar, 2 or 4 bars. Capture a row from the arrangement (HOME+REC), record a new clip
  straight into a slot or make one with SEQ and step it in, and press REC before you play to write the whole
  performance back into the arrangement as linked clips.
- **Chords from one key (SCL, then SELECT):** on a POLY lane each key plays a chord. **SCALE** builds it from the
  song's scale (triad, 7th, sus2, sus4, 6th, add9), **MEMORY** learns any shape you hold, with inversions and
  voicings. Takes record the chord's notes, and the arp plays them.
- **Performance FX: hold HOME, turn a knob.** Four FX on the whole mix, in any view: **GLITCH** (a beat repeat from
  1/8 to 1/64, locked to the beat), **FILTER** (low-pass to the left, high-pass to the right), **STOP** (a tape stop,
  1.5 s to 0.1 s) and **THROW** (everything into the delay for a wash). They stay on when you let go of HOME, and
  HOME+ENV turns them all off.
- **SAVE picks the slot:** SAVE opens SONGS on your song's own slot (NEW SONG for a new one), and a second SAVE
  stores it there, so a new song or the demo lands in the library instead of only in memory.

## 🆕 New in 0.3

- **Your battery is your chip stack.** The battery icon is a stack of up to three poker chips, one chip lost at each
  step down. On the last chip you're **short-stacked**: it turns red and flashes.
- **Cash out before you bust:** reaching the last chip saves your song for you (once you stop playing), and losing it
  saves again right away. A stamp tells you it happened.
- **BUSTED, your song was saved:** if the battery ran out, the next start deals a BUSTED card before the opening,
  so you know your work is safe.
- **Buying back in:** while USB powers (and charges) the FM-1, gold chips stack back up one at a time.
- **14 time signatures:** TIME SIG now walks 2/4 to 7/4, then 3/8 to 12/8 (7/8, 9/8, 11/8 and friends). Songs from
  v0.2 keep theirs, and SongMaker imports every one.
- **Fixes:** a hit just before recording starts (the count-in's downbeat, a pad pressed with PLAY) lands on the
  take's first tick instead of getting lost; step record on an empty bar writes at the cursor; the drum kit is
  better balanced (kick up, clap down).

## 🆕 New in 0.2

- **SONGS (HOME+ARP):** a song loader. Keep up to **17 songs** in the unit's flash, load, store over, store as new
  and delete them, with a **space meter** (17 blocks: what's used, what's free, what this song needs). The demo song
  is its first row.
- **Time signatures:** Global's new **TIME SIG** row: 4/4, 3/4, 2/4, 5/4, 6/8 and 12/8, per song. The metronome,
  count-in, beat lines and bar.beat follow it.
- **Send to OpenMelodies SongMaker:** in SONGS, **SEQ** sends the song over USB; in
  [SongMaker](https://openmelodies.ca/songmaker), **File > Import from Cardbox** receives it (or opens a `.syx`) with
  drums, the four synths, tempo, meter, levels and pans. The browser emulator offers the same dump as a download.
- **The opening has sound:** drum hits on the deal, the turn, the shot and the title.

## 🎛️ What's inside

<p align="center"><img src="docs/images/strip_play.png" alt="Arrangement, note cards, piano roll, drum editor" width="100%"></p>

**Play and edit:** an arrangement timeline with soft zoom; **note cards** (big, readable steps you write with the
keys); a piano roll; a drum grid; quantize, swing (50–75 %), count-in and a metronome.

<p align="center"><img src="docs/images/strip_sound.png" alt="FM engine, supersaw, organ drawbars, drum sweep" width="100%"></p>

**Sound:**
- **2 synth engines, everything on a page:** ANALOG, a subtractive synth (two oscillators with sync, ring
  modulation, a sub and a SUPER seven-saw wave), and FM, three operators in four algorithms (stack, branch, pair,
  additive).
- **Filter:** a resonant filter with four modes and drive.
- **Modulation:** three envelopes and two LFOs.
- **Voices:** mono with glide, or up to 4-voice poly from 8 shared voices.
- **Drums:** 8 analog-style voices with sweep, noise colour, a second tone and choke groups.
- **Presets:** 128 synth sounds and 10 drum kits.

<p align="center"><img src="docs/images/strip_mix.png" alt="Mixer, delay, reverb, arpeggiator" width="100%"></p>

**Mix and effects:**
- **Mixer:** level, pan, mute and solo per lane.
- **Delay:** a tempo-synced ping-pong delay.
- **Reverb:** a send per lane and a shared room with SIZE, DAMP and WIDTH.
- **Per-lane effects:** drive, crush and lo-fi.
- **Arpeggiator:** 5 modes, rates from 1/4 to 1/32 with triplets, latch.
- **Scale lock:** SNAP or FOLD, so every key plays in key.
- **Chords:** one key plays a chord from the scale or a learned shape.
- **Performance FX:** GLITCH, FILTER, STOP and THROW on the whole mix, from HOME + the four knobs.
- **Automation:** an AUTO lane whose clips move the performance FX and the lane levels: record HOME + knob moves or
  draw step locks, then loop, copy and launch them like any clip.
- **THE TABLE:** a 16-row launch view for playing clips live and recording the performance into the arrangement.
- **Connections:** MIDI over USB, TRS and Bluetooth, Bluetooth keyboards, and USB controllers through a powered hub.
- **The MASTER pot:** an output level that never clicks.

Want the full tour? There's a **[player's guide](docs/GUIDE.md)** (your first loop in two minutes, plus reverb
recipes), and every detail is in the **[spec](docs/SPEC.md)**.

<details>
<summary>📸 All the screens</summary>

![Cardbox's screens](docs/screenshots/cardbox_features.png)

The screenshots come from the test suite's demo song: `tests/run_tests.sh` writes `docs/screenshots/`,
`python tools/contact_sheet.py` makes the sheet, and `python tools/make_cover.py` makes the cover and the strips.
</details>

## 🚀 Try it

**1. In your browser, no hardware needed:** build the emulator and play with your computer keyboard or a MIDI
keyboard.

```sh
sh web/emu/build.sh && python3 -m http.server -d build/emu 8000   # then open http://localhost:8000/
```

**2. On your FM-1 (early beta):** read [Safety](#%EF%B8%8F-safety) first, then:

1. **Download** [`cardbox_v0.6.fwsc`](https://github.com/alex32125/cardbox/releases/download/v0.6/cardbox_v0.6.fwsc)
   from the [v0.6 release](https://github.com/alex32125/cardbox/releases/tag/v0.6). Its SHA-256 is in
   `SHA256SUMS.txt` next to it.
2. **Install** it over USB (needs `pip3 install mido python-rtmidi`):

   ```sh
   python3 tools/fm1_install.py cardbox_v0.6.fwsc
   ```

3. The opening shows **v0.6** when it starts. That's Cardbox! 🃏

Prefer to build it yourself? `./build.sh --release 0.6` makes the same package (see [Build from source](#%EF%B8%8F-build-from-source)).

Changed your mind? `python3 tools/fm1_install.py --stock` puts M-VAVE's official firmware back.

**First steps on the unit:** hold **HOME** in any view for its help card. Press **HOME+ARP** for the **SONGS** view,
then **EDIT** twice on DEMO SONG to load it, then **PLAY**. 🎶 **SAVE** opens the same view on your song's slot;
SAVE again stores it there. The SONGS view keeps up to 17 songs in the unit's flash (a meter shows the space left), and **SEQ** there sends the song to
[OpenMelodies SongMaker](https://openmelodies.ca/songmaker) over USB (File > Import from Cardbox).

## 🛠️ Build from source

```sh
sh .claude/skills/fm1-platform/scripts/setup_env.sh --emsdk   # once: toolchain, SDK files, Emscripten
./build.sh                                                     # build/cardbx.fwsc (= build/firmware.fwsc)
tests/run_tests.sh                                             # host tests, screenshots in build/shots/
```

You need Linux x86-64 (WSL works) or Docker on macOS. Details are in [BUILDING.md](BUILDING.md).

```
firmware/
  hal/        header-only HAL: every register access lives here          (platform, from Felucca)
  loader/     the update loader that writes a new app                     (platform, from Felucca; do not touch)
  src/        boot, main loop, audio ISR, USB-MIDI, update entry, flash,  (platform)
              display and drawing, panel map, MIDI helpers, record store
  app/        app.h: the contract; app.c and its files: this firmware
docs/         GUIDE.md (how to play it), SPEC.md (what it does), images/, screenshots/
tests/        host tests: the platform's update path, input, USB, store; the app on a simulated FM-1
web/          the web installer (with "Return to official V15") and the browser emulator
tools/        build, package, install, font and art generators
.claude/      Claude Code skills: fm1-platform (rules, budgets, tests, safety), graphify (code graph)
```

Hacking on it with Claude Code? The `fm1-platform` skill holds the rules, budgets and test loop for every change.

## ⚠️ Safety

The FM-1 has **one firmware bank and no recovery button**. If a firmware won't start, you need extra hardware to
recover the unit. So the order is always **host tests → browser emulator → careful install**, never the reverse.

- **Built-in ways back:**
  - **Boot guard:** after two failed boots, it sends the unit to the chip's boot mode (`WL80UBOOT`).
  - **Recovery gesture:** holding OCT− and OCT+ for 5 s does the same on purpose.
  - **Update entry:** it accepts a new package over USB while the firmware runs.
- **Recovery hardware:** keep [FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter) at hand for a
  first install. It's a Seeed XIAO RP2040 that reads and writes the flash from the boot mode. Back up the flash
  first.
- **Newer FM-1s (made since late 2026, flash ID `0xB36014`):** use Cardbox 0.6 or later. Older versions can't save
  or take updates on these units. If your unit runs a firmware that doesn't use M-VAVE's update protocol (for example
  Shrub), put M-VAVE's **V16** back with M-VAVE's M-Upgrade first, then install Cardbox. The V15 that
  `--stock` installs predates the new chip.
- **Back to stock while the firmware still starts:** `python3 tools/fm1_install.py --stock`, the web installer's
  "Return to official V15", or M-VAVE's own updater.

## 🙏 Credits and licence

Cardbox is built on the **FM-1 Firmware Kit**: the platform of [Felucca](https://github.com/hugelton/Felucca) by Leo
Kuroshita (Hügelton Instruments), as [M-Vave-OP1](https://github.com/janschulten/m-vave-op1) runs it. The browser
emulator's design comes from [X0X](https://github.com/charlesvestal/fm1-x0x). The fonts are Inter Tight and Bebas
Neue (SIL OFL).

**GPL-3.0-only**, as Felucca. Copyright (C) 2026 Alex Wang; the platform: Leo Kuroshita (Hügelton Instruments) and
the M-Vave-OP1 contributors. Third-party parts are listed in [LICENSING.md](LICENSING.md).

M-VAVE and FM-1 are trademarks of their respective owners. This firmware is not affiliated with or endorsed by them,
nor by Hügelton Instruments.
