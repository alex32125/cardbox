# CARDBOX — specification (v0.1)

(Named DREAMBOX until 2026-11-18. The source files keep their `dbx_` prefix and the store keeps its app ID, so
projects saved under the old name load.)

## What it is

CARDBOX is a clip-based groovebox for the M-VAVE FM-1. A song is an arrangement of five lanes: one **Drums** lane
(eight synthesized analog-style drums) and four **Synth** lanes (two-oscillator subtractive synths, each mono or up to
4-voice poly). There are no patterns and no session/launch view: you press REC and play the keys (or send MIDI in), and
what you play is quantized and written straight into the timeline as **clips** of 1–8 bars on the selected lane. Clips
can then be edited step by step, moved, copied and resized in the arrangement. The project (arrangement, clips, drum
kit, four synth sounds, mixer, settings) is kept across a power-off. MIDI clock in and out keeps it in time with a DAW;
every lane can also send its notes out over USB-MIDI.

## Concepts

- **Lane:** one of 5 — `DRUMS`, `SYN1`..`SYN4`. Each has a colour, a level, pan, mute and solo.
- **Clip:** a 1–8 bar loop of events belonging to one lane. A drum clip holds hits of all 8 drums (drum, tick,
  velocity). A synth clip holds notes (note, tick, velocity, length). Up to 126 events per clip (four clips fill
  one 4 KB flash record).
- **Placement:** a clip on a lane at a start bar with a length in bars. A clip can be placed several times (linked:
  editing one edits all); "make unique" copies it.
- **The opening (3.4 s, any key skips it):** the name over five empty tracks; the lanes rise in them one by one as
  rounded bars in their colours (easing out, like a level meter settling); then "CLIP GROOVEBOX" and the version.
- **The look (modern graphite):** flat and dark: a near-black background, rounded surfaces with no borders (a
  hairline where two must part), soft white type, teal for values and what is on. The five lanes have clean
  saturated hues (drums red, SYN 1 blue, SYN 2 lime, SYN 3 amber, SYN 4 violet) and show as a round dot of their
  colour. The cursor is yellow, the playhead and REC coral. Values are sliders (a thin track, a fill, a round thumb);
  no pixel art.
- **Arrangement (a timeline):** each lane is a flat band with thin lines at the bars (brighter every four, the beats
  when zoomed in); clips are rounded blocks in a dimmed lane colour with a solid strip of it along the top and their
  notes sketched in light dashes; the lane chips show a line icon (four pads for the drums, or the synth's waveform)
  and the lane number; the cursor is a set of thin yellow corners on its bar. On the ruler, a coral marker is the
  playhead (a yellow one sits at the cursor when stopped), and the loop is a teal span with a tick at each end.
- **Zoom (PRESETS, Arrangement and Clip view):** soft: four levels to each doubling (Arrangement 1 .. 64 bars
  across, Clip view 1 beat .. 8 bars), every detent counts (at most two levels a frame), and the view glides to the
  new width over a few frames with the cursor held where it is on the screen. No dialog box: for a second the bar
  shows a gauge in place of the position (a track, a teal marker; left is zoomed in; on a synth lane the note cards
  are its first notch). Both views start anywhere (not on whole bars or pages) and scroll with their cursor, a
  quarter of the view ahead of it. The Arrangement's level is stored (settings version 3; older records' levels are
  converted).
- **Clip (note cards, a synth lane's default):** five big cards, one per grid step, the cursor's in the middle and
  wider (while playing, the playhead's, so they scroll by). Each card is a raised dark
  surface: bar.beat above the card on a beat; a corner index (a dot of the lane's colour and the top note), the notes
  that start on it in white (the middle card's first one in the large face, louder ones brighter, "+n" top right when
  more than fit), a velocity line and a lane-coloured length ribbon that runs on into the
  next card while the note sounds. The cursor's card is lifted with a yellow edge (the playhead's red); a rest is an
  empty slot (a hairline edge, a short dash), a step a note only holds through a faded card, past the clip's end an empty
  place. A step just written flips over (back, then face). Below: a map of
  the whole clip (its notes by pitch, the cards' window, the cursor, the playhead). Step input is unchanged: a key
  writes its note on the cursor's card, and the cards move on when every key is up. PRESETS zooms out of the cards
  into the piano roll (1 beat .. 8 bars, soft steps) and back in.
- **Clip (piano roll):** a drawn keyboard down the left (a held key lights up in the lane colour, C keys named, the
  scale's root in teal), notes as flat capsules whose brightness is their velocity, beats as bands that take turns,
  the clip's end shaded, the cursor a yellow line. **Drums:** each drum's name (the selected one with a bar of the
  lane's colour), a dot at each step, hits as flat round dots (a soft ring round the larger ones). A step written pops.
- **Sound:** the page and preset; four windows, each a parameter's name, its value in the large face, and a slider
  for its amount (from the middle for a bipolar value).
- **Mixer:** five lane windows (a level fader, pan, M and S) and eight drum windows.
- **Global (GLO held):** eight rows, the selected one raised, with a yellow bar.

## Sound

- **Output:** stereo, 44.1 kHz, integer/fixed-point DSP (no doubles). No audio input on the FM-1. No effects in v1.
- **Drums lane (8 voices, one per drum, retriggered):** analog-style synthesized kick, snare, clap, closed hat, open
  hat, low tom, high tom, rim. Four pages per drum: DRUM (TUNE, DECAY, TONE, LEVEL), SHAPE (SNAP/NOISE, DRIVE, PAN,
  VELO), SWEEP (pitch SWEEP amount and SWP TIME, NOISE COL, CHOKE group OFF/A/B/C: a hit fades the others in its
  group out in ~4 ms; the hats are in A by default) and TONE 2 (a second sine, a fifth up by default, its level and
  T2 PITCH). Velocity scales level and tone.
- **Synth lanes (4 instruments, 8 voices shared, voice stealing oldest-first):** per instrument:
  - ENGINE (what makes the sound, before the filter), each with its own parameters on the ENGINE pages:
    - ANALOG: two oscillators (the OSC page: saw, square/PW, triangle, sine; osc 2 detune ±50 cents, coarse ±24),
      SUB (a square one or two octaves down), SYNC (osc 2 hard-synced to osc 1), RING (ring modulation)
    - FM: a sine carrier and modulator, RATIO (x0.5 .. x14), INDEX, IDX ENV (the filter envelope sweeps the index),
      FEEDBACK, FINE
    - PLUCK: a Karplus-Strong string (2048 samples a lane in the pool), RING (its decay, 0.05 .. 10 s at any pitch),
      BRIGHT, PICK (the picking point), BODY; every note re-plucks, legato too
    - SUPERSAW: seven detuned saws, SPREAD, CENTER (the middle saw against the six), SUB
    - ORGAN: drawbars 16', 8', 4', 2', PERC (a fading 3rd-harmonic click on each note), VIBRATO (6.5 Hz)
  - mode: MONO (with GLIDE 0..1 s, legato) or POLY (up to 4 voices); osc MIX, NOISE
  - FILTER: resonant state variable, cutoff, resonance, envelope amount, key tracking; FILTER 2: TYPE (2-pole low,
    high, band, 4-pole low), DRIVE in front of it, VEL>CUT (velocity opens it)
  - ENV: amp ADSR, filter ADSR, and a MOD ENV (attack, decay, a ± amount, to PITCH / CUTOFF / PW / TIMBRE)
  - LFO (shape tri / square / S&H, rate 0.05..20 Hz, depth to pitch / cutoff / PW) and LFO 2 (the same shapes, an
    amount to PITCH / CUTOFF / PW / LEVEL / TIMBRE). TIMBRE is each engine's main control: ANALOG the osc mix, FM the
    index, PLUCK the ring, SUPERSAW the spread, ORGAN the 4' drawbar
  - OUTPUT: LEVEL, velocity sensitivity, PW and LFO > PW
  - Pages: ENGINE, ENGINE 2 (when the engine has more than three), OSC (ANALOG only), MIX, FILTER, FILTER 2,
    AMP ENV, FILT ENV, MOD ENV, LFO, LFO 2, OUTPUT. SELECT skips the pages the engine does not use; ENV steps
    through the three envelopes, LFO between the two LFOs. Choosing an engine sets its own parameters to defaults.
- **Mixer:** level and pan per lane, mute, solo; drum levels inside the Drums lane.
- **MASTER pot:** the output level, squared for an audio taper (half way ~ -12 dB, fully down silent); read every
  frame, smoothed, and ramped across each audio block so turning it never clicks. Not stored: the pot is the level.
  For a second after it turns, in any view, the bar shows a speaker and a teal gauge of the knob's position in
  place of the position (over the zoom's gauge).
- **Built-in presets:** 128 synth sounds and 10 drum kits (written in `tools/gen_presets.py`). Synths: the
  original thirteen (BASS, LEAD, PAD, PLUCK, KEYS on ANALOG; E.PIANO, BELL, FM BASS on FM; GUITAR, HARP on PLUCK;
  SUPER on SUPERSAW; ORGAN, JAZZ ORG on ORGAN), then basses, leads, pads, keys, plucked strings, bells, organs,
  supersaws and effects. Kits: ANALOG, TIGHT, BOOM, PUNCH, TECHNO, HOUSE, LO-FI, ELECTRO, IRON, MINIMAL. PRESETS in
  the Sound view steps through them; the box shows the name and its place ("SOUND 14 / 128"). Preset numbers are
  stored, so the first 13 and the first 2 kits never change and new ones only go at the end. The Sound view names
  the preset a lane started from, or its engine once another is chosen.

## Timing and sequencing

- Tempo 40..240 BPM, swing 50..75 % on 1/16, 4/4 only.
- The clock counts samples in the audio ISR (sample-accurate); 96 ticks per quarter note.
- Recording: REC + PLAY (optional 1-bar count-in, metronome). Hits are quantized as set and written into the clip at
  that position on the selected lane; if there is no clip there, one is made (length rounded up to whole bars, max 8;
  longer takes continue in a new clip). A take is as long as the recording, rests included: its clip follows the
  playhead to the bar where recording ends (a STOP within the first beat of a bar does not add that bar), so a take
  ending in rests or with a rest bar in the middle stays one clip of its full length. In a loop range, recording
  overdubs each pass, and the take covers the loop. Synth note lengths come from key release; a note held over bar
  lines keeps its length, and notes still held at STOP (or REC off) are written up to that point.
- MIDI clock: internal (sends clock, start, stop, song position over USB) or follows USB or TRS clock in.
- **Demo song (HOME+ARP, twice within 3 s; the first press asks):** replaces the song in memory with a built-in
  one, 8 bars at 112 BPM looped: a drum beat, an FM BASS line (SYN 1), an arpeggiated SUPERSAW lead from bar 5
  (SYN 2, UP+DOWN over two octaves), PAD chords (SYN 3), an E.PIANO tune on bars 3..6 (SYN 4). The MIDI channels,
  clock, notes-out, key velocity and count-in are kept; SAVE stores it like any song.
- **Arpeggiator (ARP button: the ARP view; per synth lane, ALGO picks the lane):** page 1 ARP (on/off), MODE (UP,
  DOWN, UP+DOWN, RANDOM, AS PLAYED), RATE (1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32), OCTAVES (1..4); page 2 GATE (10..100 %
  of a step), LATCH (the chord stays after the keys let go, until a new one starts), a preview of the pattern's first
  eight steps and the notes held. Every note that would play the lane goes through it: the keys, MIDI in and the
  arrangement's clips. While playing it steps on the song's grid; stopped, on its own clock from the first note.
  Takes record the notes held (the chord), not the arp's, so a clip plays back through the arp again; MIDI out sends
  what the arp plays. The ARP LED is lit in the view or while the selected lane's arp is on.

## What is stored (flash store: 36 records of 4 KB)

One project:
- settings (tempo, swing, quantize, metronome, clock source, MIDI channels, mixer): 1 record
- sounds (drum kit + 4 synth instruments): 1 record, version 2 (16 bytes a drum, 64 a synth: room to grow); a
  version 1 record (8 and 32) is converted on load, the new parameters at their defaults
- arrangement (placements: up to 64 per lane, loop range): 1 record
- clips: up to 64 clips of up to 126 events (1012 bytes each), 4 clips per record: 16 records (slots 3..18)

Saved on SAVE (confirmed); loaded at power-on; damaged or foreign records fall back to defaults.

## MIDI

- **In (USB and TRS):** notes play the selected lane, and record into it while recording (drums by the GM drum map:
  36 kick, 38 snare, 39 clap, 42 closed hat, 46 open hat, 45 low tom, 50 high tom, 37 rim, and the GM notes 35..50
  without a voice by their nearest (35 kick, 40 snare, 41 / 43 low tom, 44 closed hat, 47 / 48 high tom, 49 open
  hat); also the FM-1's own pad layout, the white keys F3..F4 (53..65), so a keyboard around middle C plays the pads;
  synths chromatic). Notes on the drum lane's channel (ch 10) always play the drums, whatever lane is selected.
  Optional: per-lane channels for the synth lanes so a DAW can play each lane. Clock, start, stop, continue, song
  position.
- **Out (USB):** clock and start/stop when internal; each lane's notes on its own channel (Drums ch 10, SYN1..4 ch
  1..4 by default; on/off in Global).
- TRS MIDI IN is on.

## Built so far (the skeleton, 2026-11-17)

Done and covered by `tests/app_test.c` on the host: every view and control above; the 8 drum voices with their
parameters; one synth voice per synth lane (mono with glide; all pages: 2 oscillators, filter, 2 envelopes, LFO);
the transport with metronome, swing, loop range and MIDI clock / start / stop out; playback of the arrangement;
live recording of keys and MIDI into clips with quantize (synth notes with their held length, takes that grow a clip
bar by bar); step editing; copy / paste linked / make unique / delete; the mixer with mute and solo; MIDI notes out per
lane; the project saved in 19 flash records and checked on load.

Also built: split and glue, the FX (a tempo-synced ping-pong delay in the pool, 2 x 32768 samples; per-lane send,
drive, crush, lo-fi), scale lock (SNAP and FOLD), the note cards (the piano roll one zoom step out), the soft zoom,
the five synth engines and the deeper sound pages, the opening, the arpeggiator, the modern graphite look.

SOON (shown as such on the device): POLY mode and the shared 8-voice pool, undo of the last take, count-in, MIDI clock
in.

## Open questions

- Undo depth (v1: the last take only).
- Whether clips longer than 8 bars or more than one project are wanted later.
- Exact key layout of the 8 drum pads (lowest white keys vs. a split across the keyboard).
- Per-step parameter changes (p-locks), automation lanes.

## Out of scope for v1

Reverb and chorus, a session/launch view, song chains other than the
arrangement, samples, multiple projects, time signatures other than 4/4, Bluetooth/WiFi.

## Milestones

1. **Skeleton:** all four views drawn; every control wired to something visible; PLAY/STOP with a running playhead
   and metronome; one drum (kick) and one synth voice sounding from the keys; settings saved and loaded.
2. **Drum engine:** all 8 drums with their parameters; pads with velocity; Sound view for drums.
3. **Clips and recording:** the arrangement data model, REC into the Drums lane with quantize, playback of clips,
   undo of the last take; clips stored.
4. **Synth engine:** 2-osc subtractive voice, mono/poly, 8 shared voices, all pages; recording on synth lanes with
   note lengths.
5. **Editing:** Clip edit view (drum grid, piano roll), copy/paste/link/unique/delete, clip length and move, loop range.
6. **Mixer and MIDI:** mixer view, MIDI notes in/out per lane, clock in/out, song position.
7. **Presets and polish:** built-in sounds and kits, the manual, budgets checked on the unit.
