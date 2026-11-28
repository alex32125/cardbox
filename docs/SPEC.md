# CARDBOX — specification (v0.2)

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
- **The opening (3.4 s, any key skips it):** a heist in six shots: a card dealt face down; turned over, the
  jack of spades, a spy in a fedora; a hard cut to him aiming the pistol at you; the muzzle flash; the card bursting
  into red in three steps; CARDBOX on red with the shot through its corner, "CLIP GROOVEBOX", the five suits and the
  version. The pictures are drawn at build time (`tools/gen_heist_art.py`). It has sound: the drum voices of the kit in memory on its shots (a soft hat
  as the card is dealt, a rim as it turns, a low tom on the close-up, kick, snare and clap for the shot, the hats and
  toms as it bursts, kick and open hat under the title, a rim for the subtitle), through the MASTER pot; nothing
  goes out over MIDI and a skipped opening stops them.
- **The look (the heist deck, Design canvas "Cardbox Heist UI"):** a high-stakes card table lit for a robbery. Ink
  black, poker felt green, off-white "bone" type and card faces, one gunshot red (REC, the playhead, warnings, the
  opening) and gold for the cursor and what is on. Titles and values in Bebas Neue, labels in Inter Tight. The lanes
  are suits of a four-colour deck: the joker (gold) plays drums, spades (bone), hearts (red), diamonds (blue) and
  clubs (green) SYN 1..4; each lane shows as its suit, its card in the Arrangement. No boxes: the Sound, FX, Scale
  and ARP views put their four values on poker chips on a felt rail, in the order of KNOB 1..4 (the rim arc is the
  amount, from the top for a bipolar value; the value in the centre; the knob being turned rings gold for a second);
  their pages are a hand of cards (backs up, the one shown face up and raised). The mixer's levels are stacks of
  chips. A value shown for a moment (a preset, a length) is a card dealt onto the table; a question that wants a
  second press runs across the screen as red tape; a notice is a rubber stamp, red for good news.
- **The bar:** the lane's suit and name, the title (the view's, or the page's where pages are cards), the position,
  the battery and the transport. For a second after a turn it shows MASTER (a speaker and ten chips) or the zoom in
  place of the title.
- **Battery: the chip stack.** The battery's reading (ADC channel 3) in 0..3 bars by the stock firmware's thresholds,
  drawn as a stack of 0..3 poker chips seen edge on (bone). **Short-stacked** (one chip left, on battery) the chip is
  red and flashes; with none left a red outline flashes where it stood. The FM-1 has no charger line: while a USB
  host powers it (and charges the battery) the player **buys back in**: gold chips stack up one at a time beside a
  gold bolt. Global's last line is the battery check: the stack, USB POWER or ON BATTERY, and a rough percentage (it
  reads high while charging).
- **Cash out before you bust:** on reaching the last chip the song is saved for the player (what changed since the
  last SAVE; a stamp says SHORT-STACKED: SONG SAVED), once the transport is stopped (a flash erase fades the audio
  ~50 ms); on losing the last chip it saves again at once, even while playing (LAST CHIP GONE: SONG SAVED). Each
  saves once a hand; USB power (or a full stack) starts a new hand. A save also sets the busted flag (the settings'
  spare reverb byte, 0 in older records; a library song's load keeps the unit's own), so the **next power-on deals a
  BUSTED card** first: BUSTED, three spilled chips, YOUR SONG WAS SAVED (2.6 s, a low tom; any press skips it with
  the opening). It is dealt once: cleared in flash as it shows, and by USB power with the next save. The FM-1 cannot
  tell a dead battery from its power switch, so a unit switched off while short-stacked shows it too.
- **Arrangement (a timeline):** each lane is a band of felt with thin lines at the bars (brighter every four, the beats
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

- **Output:** stereo, 44.1 kHz, integer/fixed-point DSP (no doubles). No audio input on the FM-1.
- **Drums lane (8 voices, one per drum, retriggered):** analog-style synthesized kick, snare, clap, closed hat, open
  hat, low tom, high tom, rim, balanced at the same LEVEL (the kick +3 dB, the clap -7 dB against the raw voice). Four pages per drum: DRUM (TUNE, DECAY, TONE, LEVEL), SHAPE (SNAP/NOISE, DRIVE, PAN,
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
- **FX (the FX view, three pages):** DELAY (all lanes: TIME synced 1/16..1/2, FEEDBACK, TONE, WIDTH), LANE FX
  (the selected lane: DELAY SEND, DRIVE, CRUSH, LO-FI), REVERB (SEND for the selected lane; SIZE, DAMP, WIDTH for
  all). Each lane runs through its drive, crush and lo-fi, then sends to the shared delay and reverb. The reverb is
  a four-line feedback delay network (38..63 ms lines, Hadamard mix) after two all-pass diffusers a side: SIZE is
  the loop gain (about 0.6 .. 7 s to -60 dB), DAMP a low-pass in each line's loop, WIDTH mono .. full stereo. Its
  buffers are 16-bit in the pool (23 KB); the tail decays to exact zeros, and it rests when silent and unsent.
  Defaults: every send 0, SIZE 70, DAMP 60, WIDTH 110. How to use it: [GUIDE.md](GUIDE.md).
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

- Tempo 40..240 BPM, swing 50..75 % on 1/16.
- **Time signature (Global: TIME SIG, per song):** 2/4, 3/4, 4/4, 5/4, 6/4, 7/4, 3/8, 5/8, 6/8, 7/8, 9/8, 10/8,
  11/8, 12/8, in that order on the knob (stored as indexes: the first six as in v0.2, the rest appended; an odd x/8
  bar ends on an eighth, which a MIDI file carries as it is). A bar is 144..672 ticks; the beat is a quarter, or an
  eighth in x/8: the
  metronome, the count-in, the beat lines and bar.beat follow it. Clips keep their bars; changing the meter while
  playing keeps the playhead's place in its bar. Stored in the settings' reserved byte (`meter`, 0 = 4/4, so older
  records load as 4/4).
- The clock counts samples in the audio ISR (sample-accurate); 96 ticks per quarter note.
- Recording: REC + PLAY (optional 1-bar count-in, metronome; HOME+LFO turns the metronome on or off anywhere; REC
  tapped twice undoes the last take). Hits are quantized as set and written into the clip at
  that position on the selected lane; if there is no clip there, one is made (length rounded up to whole bars, max 8;
  longer takes continue in a new clip). A take is as long as the recording, rests included: its clip follows the
  playhead to the bar where recording ends (a STOP within the first beat of a bar does not add that bar), so a take
  ending in rests or with a rest bar in the middle stays one clip of its full length. In a loop range, recording
  overdubs each pass, and the take covers the loop. Synth note lengths come from key release; a note held over bar
  lines keeps its length, and notes still held at STOP (or REC off) are written up to that point. Pre-roll: a hit up
  to ~200 ms before recording begins (just before the count-in's downbeat, together with PLAY, or before REC while
  playing) is recorded on the take's first tick; a synth note struck then and still held starts there.
- MIDI clock: internal (sends clock, start, stop, song position over USB) or follows USB or TRS clock in.
- **New song (HOME+EDIT, twice within 3 s; the first press asks, as red tape):** every clip and placement goes, the
  loop returns to bars 1..4 and the cursor to bar 1; the sounds, mixer, tempo and Global's settings stay. Nothing is
  stored until SAVE, so a song cleared by mistake is still in flash until then (power off without saving).
- **SONGS (HOME+ARP; ARP, HOME or HOME+ARP close it):** the song loader. Rows: DEMO SONG (built in), each song
  in the library (SONG 01..17 with its bars, tempo and meter; the one in memory marked gold) and NEW SONG while a
  number and a block are free; SELECT, ALGO or KNOB 1 picks one. EDIT loads it in place of the song in memory
  (asks first: EDIT again; on NEW SONG it starts an empty one), SAVE stores the song in memory there (on NEW SONG
  as the lowest free number; over a song it asks first), REC deletes it (asks first), SEQ sends the song in memory
  over USB (below). Under the rows, the space: a chip a block of flash (17), gold where songs are, bright for the
  selected one; "n OF 17 BLOCKS FREE" and the blocks the song in memory needs. PLAY still plays.
- **The library:** store slots 19..35, 17 blocks of 4 KB. A song is its stream (below) cut into blocks of 4060
  bytes, each with a 16-byte head (magic "CBX1", the song's number, the part and how many, the save it belongs to,
  bars, tempo, meter); a short song takes one block, the largest possible all 17. A song is the newest save whose
  parts are all there; a save takes free blocks first, so one cut off by a power loss leaves the one before. The
  song in memory keeps its own records (slots 0..18) and loads at power-on as before; the settings' `song` byte
  (the old reserved `_r1`) says which library song it is, and SAVE then updates that copy too ("SONG 03 SAVED").
- **The song stream (version 1, little-endian; the library's format and the SysEx dump's):** u16 n + n bytes of
  the settings record; u16 n + n bytes of the sounds record; u16 placements, each lane, clip, start bar, bars; u8
  clips, each index, lane, bars, n, then n events of 8 bytes (tick u16, key, velocity, length u16, 0 u16). A
  reader takes what it knows of each record and skips the rest (append-only, as the records).
- **SEND (SEQ in SONGS):** the song in memory as one SysEx message to the USB host: `F0 7D 'C' 'B' 'X' 01`, the
  stream's length in three 7-bit bytes (low first), the stream packed 7-in-8 (a byte of the top bits, bit i for
  the i-th, then the low 7 bits of up to seven bytes), the sum of the stream's bytes & 0x7F, `F7`. The audio ISR
  sends it, at most 8 packets a block while the USB ring has room; the transport stops and no notes go out while
  it runs; 2 s without progress (no host) stops it. OpenMelodies SongMaker imports it (File > Import from
  Cardbox: over Web MIDI, or a .syx file; the browser emulator offers the dump as a .syx download).
- **Demo song (SONGS, its first row, EDIT twice; the first press asks):** replaces the song in memory with a
  built-in one, 8 bars at 112 BPM looped: a drum beat, an FM BASS line (SYN 1), an arpeggiated SUPERSAW lead from bar 5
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

The song library: slots 19..35 (above, "The library"). The song in memory:
- settings (tempo, swing, quantize, metronome, clock source, MIDI channels, mixer, FX, scale, arp, reverb): 1
  record; the reverb's fields (`rev`, `rsend`) are appended at its end, so an older, shorter record loads with
  the reverb at its defaults (every send 0)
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
the five synth engines and the deeper sound pages, the opening, the arpeggiator, the heist look, the battery gauge.

Finished (2026-11-27), each covered by tests/app_test.c:
- **POLY and the shared voices:** eight synth voices: each lane has its own (MONO plays only it, with its note stack,
  glide and legato) and four are shared. A POLY lane plays each note on a voice of its own (its own first, then a
  free shared one), up to four at once; a fifth note takes the lane's oldest, and with nothing free the oldest
  releasing, then sounding, voice of those it may use (so two POLY lanes share the four). A clip's chords play whole.
  Each PLUCK voice has its own string (2048 samples each, eight in the pool).
- **Undo of the last take (REC tapped twice):** each pass of recording copies the arrangement when it starts and each
  clip before the take first changes it; undo puts them back exactly (a clip the take made is free again). It works
  while nothing else was edited since the take and the take touched at most 8 clips; otherwise it says why.
- **Count-in (Global: COUNT-IN 1 BAR):** REC + PLAY clicks a bar first (the first beat accented) while the song waits;
  the bar shows the beats to go in red; nothing is recorded until the song runs.
- **MIDI clock in (Global: MIDI CLOCK USB or TRS):** 24 clocks a quarter move the song (4 ticks each); START plays from
  the top, CONTINUE from where it stopped, STOP stops, SONG POSITION moves it while stopped. Only the chosen source is
  followed. The time between clocks, averaged, sets the tempo (Global shows EXT and it; the delay follows it).
- **The metronome from anywhere:** HOME+LFO turns it on and off (a stamp says CLICK ON / CLICK OFF), as well as
  Global's METRONOME row.
- **Reverb (FX view, page 3 REVERB):** a send per lane and a shared room (SIZE, DAMP, WIDTH), stored with the
  settings; the demo song sends drums, lead, pad and piano to it. Tests: the page and its knobs, a kick that rings
  on after its own sound, the tail ending in exact silence, the values across a power cycle, an older settings
  record loading with the reverb at its defaults, the FX help card's layout.

Added (2026-11-27), each covered by tests/app_test.c (songs_test):
- **SONGS and the library:** the loader (load, store, store as new, delete, each asking where it loses something),
  the space meter, a song of every size up to 17 blocks, a song stored and loaded back exactly, the library across
  a power cycle, SAVE updating a library song's copy, half a newer save left by a power loss.
- **Time signature:** Global's TIME SIG row (the rows now scroll: nine), 3/4 and 6/8 bars, the playhead kept in its
  bar when the meter changes while playing.

Added (2026-11-28), each covered by tests/app_test.c:
- **Fourteen time signatures:** TIME SIG walks 2/4 .. 7/4 then 3/8 .. 12/8 and stops at both ends; 7/4 (672
  ticks), 3/8 (144), 7/8 (336).
- **Fixes:** the take's pre-roll (a kick just before the count-in ends, a pad together with PLAY: recorded on 1.1.1;
  one half a second before: not); step record on an empty bar writes at the cursor, not on the bar's first step;
  the drum kit's balance (kick up, clap down).
- **SEND:** the dump checked byte for byte against the stream; written to build/shots/demo_song.syx, which
  SongMaker's importer (js/io/cardbox-import.js) reads back to the same song.
- **The opening's sounds:** eleven hits, ringing out to exact silence.

Added (2026-11-28, v0.3), covered by tests/app_test.c (battery):
- **The chip stack:** three chips on battery; short-stacked while playing waits for STOP, then saves once with the
  busted flag; the last chip flashes red; losing it saves again at once, even playing, and outlines its place; the
  next power-on deals the BUSTED card, clears it in flash, then plays the opening from its start; the power-on after
  that has no card; USB power clears the flag and stacks gold chips. Screens: build/shots/batt_*.png.

## Open questions

- Undo depth (v1: the last take only).
- Whether clips longer than 8 bars or more than one project are wanted later.
- Exact key layout of the 8 drum pads (lowest white keys vs. a split across the keyboard).
- Per-step parameter changes (p-locks), automation lanes.

## Out of scope for v1

Chorus, a session/launch view, song chains other than the
arrangement, samples, Bluetooth/WiFi. Loading a song sent from a computer (SysEx in is the update protocol's).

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
