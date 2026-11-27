# Cardbox: a player's guide

Cardbox turns the M-VAVE FM-1 into a clip groovebox: one **drum lane** and four **synth lanes**, and everything you
play goes straight into an **arrangement** timeline. This guide gets you from power-on to a finished loop, then
covers the effects, the reverb in detail. For the full list of every parameter, see [SPEC.md](SPEC.md).

![Cardbox's screens](screenshots/cardbox_features.png)

## 1. Getting around

**Hold HOME** in any view to see its controls. That help card is the quickest reference on the unit.

| Button | Does |
| --- | --- |
| **HOME** (tap) | back to the Arrangement, the home view |
| **HOME** (hold) | this view's help |
| **SEQ** | the Clip view (note cards, piano roll, drum grid) |
| **EDIT** | the Sound view (engine, filter, envelopes, LFOs) |
| **FX** | the FX view: delay, lane FX, reverb |
| **SCL** | scale lock |
| **ARP** | the arpeggiator |
| **GLO** (tap / hold) | the Mixer / Global settings |
| **ENV**, **LFO** | jump to the envelope or LFO pages of the Sound view |
| **OCT− / OCT+** | octave of the keys |
| **PLAY**, **REC** | transport; REC tapped twice undoes the last take |
| **SAVE** (twice) | stores the whole project |

Pressing a view's button again goes back to the Arrangement. In every edit view, the same controls apply:

- **SELECT** turns the page. The cards at the top show which page you're on.
- **ALGO** picks the lane (or the drum, in the drum lane's Sound view).
- **KNOB 1..4** set the four values on the chips along the bottom, from left to right.
- **PRESETS** steps through the built-in sounds in the Sound view, and zooms in the Arrangement and Clip views.

The lanes are suits: the **joker** (gold) is DRUMS, then **spades, hearts, diamonds, clubs** for SYN 1..4.

> Hold **OCT− and OCT+ together for 5 seconds** only if you mean to: that's the recovery gesture, and it sends the
> unit to its boot mode.

## 2. Your first loop in two minutes

1. **Hear the demo:** HOME+ARP opens SONGS; on DEMO SONG press EDIT, then EDIT again within 3 s. Press PLAY. This
   replaces the song in memory, so store your own first if it matters (in SONGS: NEW SONG, then SAVE).
2. **Start fresh:** HOME+EDIT twice clears the song (your sounds and mixer stay).
3. **Drums:** with the DRUMS lane selected (ALGO), press **REC** then **PLAY**, and play the pads. Hits are
   quantized and written as a clip at the cursor. Press PLAY again to stop.
4. **Bass:** ALGO to SYN 1, press EDIT and pick a sound with PRESETS (try FM BASS), go back with HOME, and record
   it the same way. Notes keep the length you held them.
5. **Fix a note:** SEQ opens the clip. Move with SELECT; a key writes its note at the cursor, the same key again
   removes it; KNOB 1..3 set note, velocity and length.
6. **Arrange:** in the Arrangement, HOME+SEQ copies a clip and HOME+PLAY pastes it (linked). KNOB 1/2 set its
   length and position; KNOB 3/4 set the loop.
7. **Save:** SAVE, then SAVE again. Nothing is kept across a power-off until you do.

## 3. The FX view

Press **FX**. It has three pages (SELECT turns them):

| Page | Applies to | KNOB 1 | KNOB 2 | KNOB 3 | KNOB 4 |
| --- | --- | --- | --- | --- | --- |
| **DELAY** | all lanes | TIME (1/16 .. 1/2, synced) | FEEDBACK | TONE | WIDTH (ping-pong) |
| **LANE FX** | the selected lane | DELAY SEND | DRIVE | CRUSH | LO-FI |
| **REVERB** | send: the selected lane; the rest: all lanes | SEND | SIZE | DAMP | WIDTH |

Each lane passes through its own drive, crush and lo-fi first, then sends to the delay and the reverb. The delay
and the reverb are shared, so one room and one echo glue the song together.

## 4. The reverb

The reverb puts your song in a room. Every lane has its own **SEND**, how much of it goes into the room, and the
room itself (**SIZE**, **DAMP**, **WIDTH**) is shared by all five lanes.

![The reverb page](screenshots/18b_fx_reverb.png)

### The controls

- **SEND** (this lane, 0..127): how much of the lane goes into the reverb. 0 is dry, and the reverb stays off for
  that lane. Pick the lane with **ALGO** while on this page; the big name in the middle shows which one you're
  setting. The dry sound is never turned down: the room is added on top.
- **SIZE** (all lanes): how long the room rings, from a small booth (about half a second) to a big hall (several
  seconds).
- **DAMP** (all lanes): how quickly the highs die away. Low values give a bright, metallic room like a tiled
  bathroom or a plate. High values give a soft, dark room, more like wood and curtains.
- **WIDTH** (all lanes): from a mono reverb in the centre (0) to a wide stereo room (127).

New songs start with every send at 0 (no reverb), SIZE 70, DAMP 60, WIDTH 110. The demo song uses some reverb on
everything except the bass.

### Quick recipes

| Sound | SIZE | DAMP | WIDTH | Sends |
| --- | --- | --- | --- | --- |
| **Tight room** for drums that still feel live | 20 | 70 | 80 | DRUMS 20..30 |
| **Plate on a snare-heavy beat** | 60 | 20 | 110 | DRUMS 35 |
| **Lush pad** | 110 | 70 | 127 | pad lane 70..90 |
| **Ambient wash** | 127 | 90 | 127 | pad and lead 90+, drums 10 |
| **Keys in a hall** | 90 | 55 | 110 | E.PIANO lane 45..60 |
| **Lo-fi dream** | 100 | 100 | 60 | lead 60, with LO-FI on that lane |

### Tips for a clean mix

- **Keep the bass and kick mostly dry.** Low end in a reverb turns to mud. Leave SYN 1 (bass) at 0. If the kick
  needs space, give the drums a small send (10..25) and a small SIZE.
- **One room, different distances.** The room is shared, so the send sets how far away each lane sounds: a little
  sounds close, a lot sounds far. Lead and keys around 30..50, pads 60+.
- **Darken long tails.** A big SIZE with a low DAMP can hiss and ring. Raise DAMP as SIZE goes up.
- **Delay into reverb.** The two run side by side. A delay send plus a reverb send on the same lane gives echoes
  that bloom and fade, which suits leads.
- **Drive and crush come first.** A lane's DRIVE, CRUSH and LO-FI are applied before its sends, so the reverb
  hears the dirty sound. Crush a lane and send it to a dark room for a vintage feel.
- **The tail rings out.** Stopping the song doesn't cut the reverb: notes fade naturally. It stops on its own
  after a few seconds of silence and costs nothing while it rests.

### Saving

The reverb's settings (each lane's send, SIZE, DAMP, WIDTH) are part of the project: **SAVE twice** keeps them.
Songs saved before the reverb existed load with every send at 0, so they sound exactly as before.

## 5. More to explore

- **Scale lock (SCL):** pick a root and scale. FOLD makes every key play in key.
- **Arpeggiator (ARP):** per synth lane, with MODE, RATE, OCTAVES, GATE and LATCH. Clips store the chord, so a take
  plays back through the arp again.
- **Mixer (tap GLO):** level, pan, mute, solo per lane, and each drum's level.
- **Global (hold GLO):** tempo, swing, quantize, metronome, count-in, MIDI clock (USB or TRS) and channels.
- **Metronome anywhere:** HOME+LFO.
- **MASTER pot:** the output level. It isn't saved: the pot itself is the level.
