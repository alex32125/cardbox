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
| **HOME+FX** (or tap HOME in the Arrangement) | THE TABLE: launch clips live (section 6) |
| **SCL** | scale lock; SELECT: the CHORD page (section 5) |
| **ARP** | the arpeggiator |
| **GLO** (tap / hold) | the Mixer / Global settings |
| **ENV**, **LFO** | jump to the envelope or LFO pages of the Sound view |
| **OCT− / OCT+** | octave of the keys |
| **PLAY**, **REC** | transport; REC tapped twice undoes the last take |
| **SAVE** (twice) | saves the song: the first press opens SONGS on its slot, the second saves it there |
| **HOME+ARP** | SONGS, to load a song or the demo |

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
   replaces the song in memory, so save your own first if it matters (SAVE, then SAVE again).
2. **Start fresh:** HOME+EDIT twice starts a new song: no clips, and the sounds, mixer and FX back to their
   defaults, so every song starts from the same place. (In the Mixer or FX view, HOME+EDIT twice resets only that
   view.)
3. **Drums:** with the DRUMS lane selected (ALGO), press **REC** then **PLAY**, and play the pads. Hits are
   quantized and written as a clip at the cursor. Press PLAY again to stop.
4. **Bass:** ALGO to SYN 1, press EDIT and pick a sound with PRESETS (try FM BASS), go back with HOME, and record
   it the same way. Notes keep the length you held them.
5. **Fix a note:** SEQ opens the clip. Move with SELECT; a key writes its note at the cursor, the same key again
   removes it; KNOB 1..3 set note, velocity and length.
6. **Arrange:** in the Arrangement, HOME+SEQ copies a clip and HOME+PLAY pastes it (linked). KNOB 1/2 set its
   length and position; KNOB 3/4 set the loop.
7. **Save:** press SAVE: SONGS opens with the cursor on your song's slot (NEW SONG for a song that has none yet).
   Press SAVE again to save it there ("SONG 01 SAVED") and you're back where you were. To put it in another slot,
   move with SELECT first; over another song, SAVE asks once more. ARP or HOME closes SONGS without saving.
   Nothing is kept across a power-off until you save; the song you saved last is the one that's there at power-on.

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

## 5. Chords from one key

In the Scale view (**SCL**), **SELECT** turns to the **CHORD** page. It works on the selected synth lane, and the
lane must be POLY (Sound view, MODE).

| KNOB 1 CHORD | KNOB 2 TYPE | KNOB 3 INVERT | KNOB 4 VOICING |
| --- | --- | --- | --- |
| OFF, SCALE, MEMORY | TRIAD, 7TH, SUS2, SUS4, 6TH, ADD9 | ROOT, 1ST, 2ND, 3RD | CLOSE, DROP 2, WIDE |

- **SCALE:** each key plays the chord of the song's scale built on it. Set the scale to C MAJOR, and C, D and E
  give you C major, D minor and E minor without any theory.
- **MEMORY:** hold a chord of 2 to 4 keys and turn **PRESETS**. From then on every key plays that shape from its
  own note.
- The page shows what the last key played. Takes record the chord's notes, and step input writes the whole chord on
  the cursor's card (the same key again takes it out). Turn the arp on and one key arpeggiates the chord.

## 6. Playing live: THE TABLE

**HOME+FX**, or a tap on **HOME** in the Arrangement, opens THE TABLE: the five lanes across, eight slots down,
each slot a clip on a card. Tap HOME again to go back to the Arrangement.

1. **Play the demo live:** load the demo (HOME+ARP, EDIT twice), then HOME+FX. Its first four rows are ready.
   **HOME + the lowest white key** plays row 1, and the song starts. Starting from THE TABLE, only the clips you
   launch play (OCT+ brings the arrangement back in). Hold HOME and press the 3rd white key: at the
   next bar, everything comes in.
2. **One lane at a time:** SELECT picks the row. The **five lowest white keys** are the five lanes (drums, then
   the four synths): each launches its lane's clip in that row; press it again to stop it at the next launch point. **OCT-** stops the selected lane, **OCT+** hands
   every lane back to the arrangement.
3. **When things start:** KNOB 2 sets the launch quantize (NOW, 1 BEAT, 1 BAR, 2 BARS, 4 BARS). Cards waiting to
   start flash gold.
4. **Fill slots:** KNOB 1 puts any of the lane's clips in the cursor's slot. **HOME+REC** captures the arrangement's
   cursor bar as a whole row. **REC, then a key on an empty slot**, records a new clip right there: play it, then
   press REC again to end it. **SEQ** opens the cursor slot's clip in the Clip view to step notes in (an empty
   slot gets a new one-bar clip); SEQ again comes back. HOME+SAVE twice empties a slot.
5. **Record your performance:** press **REC**, then launch. Every launch is written into the arrangement as linked
   clips, bar by bar; a stopped lane is written as a rest. It costs no clip space. **REC tapped twice** undoes it.

KNOB 3 and 4 ride the lane's level and reverb send while you play. Keep the quantize on 1 BAR or longer when you
record, so the arrangement plays back exactly what you played.

### Performance FX: hold HOME, turn a knob

In any view, **hold HOME and turn KNOB 1..4** for four FX on the whole mix. The chips come up while HOME is held;
let go and the FX stay on (the bar's lower edge turns gold) until you turn them back. **HOME+ENV** turns all off.

| Knob | FX | What it does |
| --- | --- | --- |
| 1 | GLITCH | Repeats the last 1/8, 1/16, 1/32 or 1/64 of the mix, on the beat: turn it up for a faster stutter. |
| 2 | FILTER | Off in the middle. Turn left for a low-pass sweep, right for a high-pass. |
| 3 | STOP | Tape stop: the mix slows to a halt (1.5 s at the bottom, 0.1 s at the top). Back to 0 spins it up. |
| 4 | THROW | Sends everything into the delay and turns its feedback up for a wash. Back to 0 and it rings out. |

The song keeps running underneath, so letting go lands on the beat. They are not saved, and a take on a sound lane
records only the notes you play. To keep the moves, use the AUTO lane (below).

### The AUTO lane: automating the FX and levels

The sixth lane (the violet one under SYN 4) holds the moves of the four performance FX and the five lane levels.

- **Record moves:** select the AUTO lane (ALGO), press REC and PLAY, then hold HOME and turn the knobs (or turn a
  lane's level in the Mixer). The moves are written into an AUTO clip as the song plays, like a take.
- **Draw them in:** press SEQ on the AUTO lane with the song stopped. KNOB 1 picks what to automate (GLITCH,
  FILTER, STOP, THROW, or a lane's level), SELECT moves the cursor, KNOB 2 sets the value at the cursor, and any key
  adds or removes a lock there. A value holds until the next lock.
- **Play:** the clip moves the FX and levels as it plays, and they go back to your knobs when you stop. Turning a
  knob by hand always wins while you turn it. AUTO clips loop, copy and launch from THE TABLE like any other.

## 7. More to explore

- **Scale lock (SCL):** pick a root and scale. FOLD makes every key play in key.
- **Arpeggiator (ARP):** per synth lane, with MODE, RATE, OCTAVES, GATE and LATCH. Clips store the chord, so a take
  plays back through the arp again.
- **Mixer (tap GLO):** level, pan, mute, solo per lane, and each drum's level.
- **Global (hold GLO):** tempo, swing, quantize, metronome, count-in, MIDI clock (USB or TRS) and channels.
- **Metronome anywhere:** HOME+LFO.
- **MASTER pot:** the output level. It isn't saved: the pot itself is the level.
