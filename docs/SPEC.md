# CARDBOX — specification (v0.2)

(Named DREAMBOX until 2026-11-18. The source files keep their `dbx_` prefix and the store keeps its app ID, so
projects saved under the old name load.)

## What it is

CARDBOX is a clip-based groovebox for the M-VAVE FM-1. A song is an arrangement of five lanes: one **Drums** lane
(eight synthesized analog-style drums) and four **Synth** lanes (two-oscillator subtractive synths, each mono or up to
4-voice poly). There are no patterns: you press REC and play the keys (or send MIDI in), and
what you play is quantized and written straight into the timeline as **clips** of 1–8 bars on the selected lane. Clips
can then be edited step by step, moved, copied and resized in the arrangement. The project (arrangement, clips, drum
kit, four synth sounds, mixer, settings) is kept across a power-off. MIDI clock in and out keeps it in time with a DAW;
every lane can also send its notes out over USB-MIDI. A launch view (THE TABLE) plays clips live and records the
performance back into the arrangement, and a chord input mode makes one key a chord.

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
  lane's colour), a dot at each step, hits as flat round dots (a soft ring round the larger ones). A step written pops. Step input on drums moves one
  grid step per hit: the step length (KNOB 3, the x1 in the info line) is a synth note's, so drums neither use nor
  change it and their info line shows the grid alone (a step length left long on a synth threw the cursor to the end).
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
- **SAVE (any view): the song loader, to pick where the song goes.** The cursor starts on the song's own row when
  it is a library song, else on NEW SONG (the library full: on the first song, with NO FREE SLOT: STORE OVER ONE).
  SAVE again saves it there (below) and closes the loader ("SONG 03 SAVED"); ARP or HOME closes it without saving.
  So saving is two presses as before, and every save is a library song. HOME+SAVE stays DELETE CLIP (EMPTY SLOT in
  THE TABLE).
- **SONGS (HOME+ARP, to load; ARP, HOME or HOME+ARP close it):** the same song loader, the cursor on the song's
  own row (else DEMO SONG); a save here keeps it up. Rows: DEMO SONG (built in), each song
  in the library (SONG 01..17 with its bars, tempo and meter; the one in memory marked gold) and NEW SONG while a
  number and a block are free; SELECT, ALGO or KNOB 1 picks one. EDIT loads it in place of the song in memory
  (asks first: EDIT again; on NEW SONG it starts an empty one), SAVE saves the song in memory there (on NEW SONG
  as the lowest free number; over its own row at once; over another song it asks first: SAVE AGAIN) and always as
  the working song too (its records, which power-on loads), even when the library copy does not fit ("SAVED. NO
  SPACE FOR A SONG COPY"); REC deletes it (asks first), SEQ sends the song in memory over USB (below). Under the rows, the space: a chip a block of flash (17), gold where songs are, bright for the
  selected one; "n OF 17 BLOCKS FREE" and the blocks the song in memory needs. PLAY still plays.
- **The library:** store slots 19..35, 17 blocks of 4 KB. A song is its stream (below) cut into blocks of 4060
  bytes, each with a 16-byte head (magic "CBX1", the song's number, the part and how many, the save it belongs to,
  bars, tempo, meter); a short song takes one block, the largest possible all 17. A song is the newest save whose
  parts are all there; a save takes free blocks first, so one cut off by a power loss leaves the one before. The
  song in memory keeps its own records (slots 0..18) and loads at power-on as before; the settings' `song` byte
  (the old reserved `_r1`) says which library song it is, so SAVE opens the loader on that row. The low-battery
  save (short stack) writes only these working records, not a library copy.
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

## Chord input

One key plays a whole chord. Per synth lane, on the Scale view's second page (SCL, then SELECT: SCALE LOCK |
CHORD), because SCALE chords are built from the song's scale.

- **Page CHORD, its chips:** KNOB 1 **CHORD** (OFF, SCALE, MEMORY); KNOB 2 **TYPE** (TRIAD, 7TH, SUS2, SUS4, 6TH,
  ADD9; SCALE, and the chords with no scale); KNOB 3 **INVERT** (ROOT, 1ST, 2ND, 3RD: each moves the lowest note up
  an octave; 3RD on a three-note chord plays as the 2ND); KNOB 4 **VOICING** (CLOSE; DROP 2: the second note from
  the top an octave down; WIDE: the lowest an octave down). ALGO picks the lane, as in the rest of the view. In the
  middle: what the lane's last key plays, its notes named (C4 E4 G4) and lit gold on an octave (the lowest red);
  above it the lane, or ONE NOTE A KEY (OFF), MONO: CHORDS NEED POLY, SYNTH LANES ONLY (the drums).
- **SCALE:** the key, after scale lock (SNAP or FOLD), is the chord's root; the other notes are the scale's degrees
  above it (TRIAD 3rd and 5th, 7TH adds the 7th, SUS2 / SUS4 the 2nd / 4th for the 3rd, 6TH the 6th, ADD9 the 9th).
  The quality follows the scale: in C major D plays D minor, B plays B diminished, D 7TH plays D F A C. With the
  scale OFF (chromatic) the chords are major (D: D F# A).
- **MEMORY:** hold two to four keys in the CHORD page and turn PRESETS: the shape is learned (a stamp: LEARNED C4
  D#4 G4), kept as its notes' distances above the lowest. Every key then plays that shape on its own note; scale
  lock moves the key, not the shape. Until a shape is learned, MEMORY plays a major triad (the page says MEMORY:
  HOLD KEYS, PRESETS). One key held, or a spread over four octaves: not learned, and a stamp says why.
- **Size:** at most four notes, every one inside 0..127. A lane has one voice of its own and shares four with the
  other POLY lanes, so a four-note chord takes its own voice and three shared ones: two lanes playing four-note
  chords at once steal from each other (oldest first, as ever). On a MONO lane a key plays its one note.
- **Where it sits:** the keys -> scale lock -> chord -> arp -> voices. With the arp on, one key arpeggiates its
  chord (the arp's held notes are the chord's). MIDI in plays as it is sent (a keyboard plays its own chords), and
  clips do not go through it: they already hold the notes.
- **Recording:** a take writes the chord's notes, each with the key's velocity and length, so the note cards, the
  piano roll, the DAW and MIDI out see real chords and the clip plays the same with CHORD OFF. Step input in the
  Clip view writes the whole chord on the cursor's card; the same key again takes out the notes it would write.
  MIDI out sends the chord's notes (or what the arp plays).
- **Inside:** `chord_notes` (dbx_model.c) builds a chord from the settings alone; the audio ISR calls it on a key
  press (dbx_seq.c key_down, which keeps the notes with the key so its release ends exactly those) and the main
  loop for step input and the page.
- **Stored:** per lane, eight bytes appended to the settings record: mode, type, inversion, voicing, then the
  learned shape (how many notes, three distances). An older record loads with CHORD OFF; a damaged shape is
  dropped.
- **Tests:** SCALE in C major on each degree; every TYPE on C and the 7TH on D; each inversion and voicing; a chord
  at the top of the range; no scale: major; MEMORY before and after learning, one key not learned; one key on three
  voices and all released; MONO; a take writing D F A together; step input writing and taking out C E G; the arp
  over a chord; the settings across a power cycle, from before chords, and out of range; the page and the help.

## Performance mode: THE TABLE

A launch view in the manner of a DAW's session view, and a way to record a performance into the arrangement.
**HOME+FX** or a **tap on HOME in the Arrangement** opens it (HOME, FX or HOME+FX close it, so HOME taps go
Arrangement, THE TABLE, Arrangement; the HOME LED is lit in both; the title bar says THE TABLE). The two are the
modes: a menu (Clip, Sound, FX, Scale, ARP, the Mixer) closed with its own button or a HOME tap goes back to
whichever was open last, the Arrangement or THE TABLE (FX in THE TABLE still closes it to the Arrangement). The arrangement stays the song;
THE TABLE is how it is played live and how a played version is written back.

- **The grid:** five lanes (columns, their suits on top: bright while THE TABLE has the lane, the selected one
  underlined) by eight slots (rows). A slot holds a clip of the pool (an index, or empty): nothing is copied, so a
  slot costs one byte and editing its clip anywhere changes it here. A clip only a slot holds (recorded into it) is
  kept. A row across the lanes is a **scene**.
- **The look:** each slot a card on the felt. Empty: a faint outline with its number. A clip: face down (the deck's
  red back, its length in bars). Playing: face up with its lane's suit and edge, a ribbon along its bottom for how
  far it is. Queued: its edge flashes gold on the half beat until it fires; a stop queued flashes the playing card
  red; the slot being recorded into has a red edge. The cursor's card has a gold edge. The line under the table:
  what the cursor's slot holds (SLOT 3  CLIP 4  2 BARS, or EMPTY), or the recording; the launch quantize at its right.
- **Controls:** ALGO picks the lane, SELECT the slot (the row). The **five lowest white keys** (F3 .. C4 on the
  panel, whatever the octave) are the five lanes: each launches its lane's slot in the cursor's row and selects
  that lane (their LEDs: the lanes with a clip in the row, lit steady, no blinking); **HOME + one of the eight lowest
  white keys** launches that row (every lane's slot in it; an empty one stops its lane). Stopped, a launch starts the song from the cursor's bar with it, and only what is launched plays: every other lane starts stopped, not the arrangement's (OCT+ hands them back; with REC armed they write rests). **OCT-** stops the selected lane at the
  next launch point, **OCT+** hands every lane back to the arrangement there. A playing slot pressed again stops
  at the next launch point (pressed while that stop waits, it plays on). An empty slot without REC says how to fill it. MIDI in still plays the selected lane.
- **Editing a slot (SEQ):** SEQ opens the cursor slot's clip in the Clip view (the info line says SLOT 7  CLIP 7);
  an empty slot first gets a new, empty one-bar clip that only the slot holds. Everything the Clip view does works
  on it (step input stopped, the knobs, the zoom; step input past its end makes it a bar longer, up to 8); there is
  no placement, so what works on one (split, glue, copy, delete, the length's placement) finds none and the
  arrangement is never touched. The playhead shows while THE TABLE plays that slot. ALGO there shows the other
  lanes' slots in the same row (a note on an empty one makes its clip). SEQ again goes back to THE TABLE; HOME (or
  any other view) leaves it as usual. Not while a slot is recording (REC ends that first).
- **Filling slots:** KNOB 1 picks the cursor slot's clip from the pool (EMPTY, then the lane's clips in order; it
  will not drop a clip only that slot holds); **HOME+REC captures**: the clip each lane plays at the arrangement's
  cursor bar goes into the cursor's row, a scene made from that moment of the song (empty where a lane has nothing);
  HOME+SAVE twice empties the cursor's slot (its clip goes too when nothing else shows it; the question says so).
  KNOB 2 sets the **launch quantize** (NOW, 1 BEAT, 1 BAR (the default), 2 BARS, 4 BARS), KNOB 3 the lane's level
  and KNOB 4 its reverb send, for playing the mix. The demo song deals four rows: the groove (drums, bass), with the
  pad, everything, and a break (pad and piano).
- **Recording into a slot:** REC, then a key on an empty slot (stopped, the song starts, with the count-in if it is
  on) records a new clip there from its launch point: while it records the keys play the lane (ALGO stays), takes
  as ever (quantized, notes with their lengths, chords; timed on a clock the loop does not turn back). REC again
  ends it (REC goes off), as do STOP and leaving THE TABLE: its length is the bars it ran, rounded up, except a bar
  only begun (less than a beat), 1 .. 8 bars, and it loops from there as a clip of the pool. Nothing in the
  arrangement changes.
- **Playback:** a lane follows THE TABLE from a launch until it is handed back (OCT+) or the song stops (STOP hands
  every lane back); meanwhile the arrangement's clips on it are silent. A launched clip plays from its start and
  loops; the launch points are counted from the song's start, so clips launched apart stay in time with each other
  and with the MIDI clock, and the loop going round starts them again from their starts. Leaving THE TABLE keeps
  them playing. Lanes nobody launched play the arrangement, except when a launch started the song: then they start stopped.
- **Recording the performance (REC armed and playing):** every launch writes a linked placement of its clip into
  the arrangement on its lane at the bar it starts (a launch between bar lines, NOW or 1 BEAT, from the next one:
  the line under the table says REC: LAUNCHES ON BARS while that quantize is set), and the placement grows bar by
  bar while it plays, a beat behind the playhead (a placement longer than its clip loops it). A stop writes a rest
  (the bars it passes are cleared); handing the lane back writes nothing more. What the lane held there is cut where
  the performance reaches it, and a placement starting under it goes. A clip already playing when recording starts
  is written from its next pass. The whole performance is placements, no events: it takes no clip space. REC tapped
  twice undoes it like a take. A lane whose 64 placements are used says FULL TABLE and its lane.
- **Odd meters:** 1 BAR follows the time signature (a 7/8 bar is 336 ticks).
- **Inside:** the main loop queues a request per lane (`sq.tb_q`: a slot, stop or back); the audio ISR fires it at
  the launch point (dbx_seq.c tb_launch, tb_fire) and plays the lane's clip itself (tb_play), and tells the main
  loop each launch and each new pass (a ring), which writes the performance (dbx_ui.c table_follow) and times a
  slot's take.
- **Stored:** the grid (40 bytes) and the launch quantize, appended to the settings record (an older record loads
  with an empty table and 1 BAR), so the library and the SysEx dump carry it with the song; slots are checked
  against the clips on load. NEW SONG empties it.
- **Tests:** the view, its LED and help; the demo's rows; a row launched from stopped (the song starts, empty lanes
  silent); 1 BAR, 1 BEAT and NOW (OCT-) firing on their lines, OCT+ back at the next bar, in 4/4 and 7/8; the MIDI
  clock unbroken; STOP handing every lane back; capture, emptying, KNOB 1 and 2; a performance (two rows, rests, a
  placement cut and one gone, no new clips) and its undo; a slot's take (its length, its note, the arrangement
  untouched, its loop); the table across a power cycle; HOME tapped (Arrangement and THE TABLE in turn); SEQ on an
  empty slot (a new clip, the Clip view on it), a step into it (the arrangement untouched), SEQ back, SEQ on a filled
  slot (no new clip); white key 3 launching the lead's slot in the cursor row; HOME+FX and FX. Screens: build/shots/table*.png.

## Performance FX (built, 2026-11-28)

Four FX on the whole mix, for playing a song live: **hold HOME and turn a knob**, in any view (HOME + a knob has no
other meaning). Each is off at 0; the value stays where it is left when HOME is let go, so an FX keeps going until
it is turned back to 0 (**HOME + ENV** turns all four off at once: HOME + SAVE deletes a clip).
A knob turned while HOME is held counts as a combination, like HOME + a button: it closes the help card if the 500 ms
hold has opened it, and letting HOME go then does not jump to the Arrangement. While HOME is held after a knob turn
the body shows a card of what the four do (an FX that is on has its name in gold) and the four as chips on the
rail (GLITCH 1/8 .. 1/64, FILTER LP / OFF / HP with its arc from the middle, STOP its time, THROW 0..100); the knob
turned last rings gold. Once HOME is let go, the bar's lower edge stays gold while any FX is on. The song keeps time
underneath all of them (the sequencer, the MIDI clock and recording run on), so letting go lands on the beat.
Code: `firmware/app/dbx_pfx.c` (knobs, chips), `dbx_dsp.c` `pfx_run` and `dly_throw` (the sound).

- **KNOB 1 GLITCH (beat repeat):** OFF, then 1/8, 1/16, 1/32, 1/64 (a detent each): the slice of the mix just before
  a line of that grid plays over and over, a stutter that gets faster as the knob goes up. Turned to another
  length it catches a new slice at the next line (at once while the transport is stopped); back to OFF the live
  sound returns in 5 ms. Every pass fades in and out over 5 ms (an eighth of the slice for a short one), so nothing
  clicks and the stutter has its edges.
- **KNOB 2 FILTER (DJ filter):** two ways from the middle. The chip's centre (64) is OFF; down from there a
  low-pass sweeps from 16 kHz to ~150 Hz, up from there a high-pass sweeps from ~20 Hz to ~6 kHz, both with a
  mild peak (Q 1, never a whistle). A state variable filter (as the synth's) on the master; the cutoff glides
  (~4 ms), and near the middle the filtered sound is mixed in from the dry, so turning it never steps.
- **KNOB 3 STOP (tape stop):** turned up from 0 the mix slows and pitches down to a halt; the knob sets how long
  that takes (fast at the top: 1.5 s at 1 .. 0.1 s at 127); below a fifth of the speed it fades out, so it ends
  silent. It stays silent while the song runs on underneath. Back to 0 it spins up again (100 ms, the pitch rising)
  while the live sound crossfades in over the same 100 ms. It reads GLITCH's buffer; with both up, STOP is heard
  over GLITCH.
- **KNOB 4 THROW (dub throw):** every lane (as mixed, after its own FX) is sent into the delay by the knob's amount
  on top of the lanes' own sends, and the delay's feedback rises from its set value towards 0.97 at the top: a
  wash that keeps going on its own. Its amount glides there and back over 50 ms; turned back to 0 the tail rings
  out at the FX view's feedback. While THROW is up the delay runs its loop with a soft clip (`dly_throw`, at most
  1), so 0.97 with everything sent in cannot run away; once it is down the delay's idle check works as before.
- **Where they sit:** lanes -> their FX and sends (THROW adds to the delay send here) -> dry + delay + reverb +
  click -> GLITCH / STOP (they catch here) -> FILTER (so a filter can be swept over a stutter or a stop) -> MASTER.
- **Budgets:** GLITCH and STOP share one buffer of the mix at half rate (22.05 kHz, read back with linear
  interpolation): 2 x 4800 16-bit frames, 19 KB of the pool (382416 of 391168 B after it; build.py wants 8 KB
  free), 0.22 s. A slice is at most 0.21 s: 1/8 fits from 142 BPM, 1/16 from 71; a longer one is held at 0.21 s
  (as the delay holds long times), still started on its line. The buffer fills while HOME is held or an FX is up
  (`pfx_arm`), so a slice caught at once is already there; it stops filling before it would write over what
  GLITCH or STOP read. ISR cost (tests/target_budget.txt): `pfx_run` 631 (about a third of one synth voice) only
  while something is up, `dly_throw` 107 in place of the delay's 83 while THROW is up; all four off and at rest,
  one test a block and the mix bit-exact (`pfx_run` is not called). The grid comes from `pfx_clock` in
  `app_audio`, block-accurate (0.73 ms).
- **Not stored:** a live gesture, not in the settings record (nothing to save is marked), off at power-on.
  Recording takes the notes as played, not the FX (a take sounds dry when played back); MIDI out sends the notes.
- **Tests (tests/pfx_test.c, in tests/run_tests.sh):** FILTER low (2 kHz down 30 dB, 60 Hz through) and high
  (200 Hz down 30 dB), across at once without a step, back at rest in the middle; GLITCH waiting for its line,
  its 1/16 length at 60 (held), 120 and 240 BPM, caught at once while stopped and repeating with its period, its
  way out without a click; STOP at 127 stopped after 0.1 s and silent, its spin-up without a click, at 1 half
  speed after 0.75 s and stopped by 1.5 s with the buffer held; THROW at the top with 30 s of a full mix bounded,
  then rung out to an idle delay; HOME + KNOB 1..4 in the FX view, the chips (build/shots/pfx_chips*.png, layout
  lint), HOME's release keeping the view and the values, nothing marked to save, the gold edge
  (pfx_on_bar.png), HOME + ENV, the help card giving way to the chips; the MIDI clock unbroken while playing
  with GLITCH, STOP and THROW up, and everything at rest (bit-exact) after.

## What is stored (flash store: 36 records of 4 KB)

The song library: slots 19..35 (above, "The library"). The song in memory:
- settings (tempo, swing, quantize, metronome, clock source, MIDI channels, mixer, FX, scale, arp, reverb, chords,
  THE TABLE): 1 record; the reverb's fields (`rev`, `rsend`), then the chords (`chord`) and THE TABLE (`tbl`, `tq`)
  are appended at its end, so an older, shorter record loads with them at their defaults (every send 0, CHORD OFF,
  the table empty)
- sounds (drum kit + 4 synth instruments): 1 record, version 2 (16 bytes a drum, 64 a synth: room to grow); a
  version 1 record (8 and 32) is converted on load, the new parameters at their defaults
- arrangement (placements: up to 64 per lane, loop range): 1 record
- clips: up to 64 clips of up to 126 events (1012 bytes each), 4 clips per record: 16 records (slots 3..18)

Saved on SAVE (in the song loader, with a library copy) and by the low-battery save; loaded at power-on; damaged
or foreign records fall back to defaults.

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
- **SAVE opens the loader (2026-11-28, save_test):** on NEW SONG for a new song or the demo, on the song's own row
  for a library song; SAVE again into a free slot (the next number) or over its own slot without a question, over
  another song only after SAVE AGAIN; the loader closes; ARP closes it with nothing written; HOME+ARP still loads
  (a save there keeps the loader up); the library full; the working song back at power-on; the Arrangement's
  help card's layout.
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

Added (2026-11-28), covered by tests/app_test.c (chord_test, table_test):
- **Chord input** and **THE TABLE**, above. The audio ISR's budget: their rare paths (chord_notes, tb_launch,
  tb_play, clip_events) are listed in tests/target_budget.txt.

## Open questions

- Undo depth (v1: the last take only).
- Whether clips longer than 8 bars or more than one project are wanted later.
- Exact key layout of the 8 drum pads (lowest white keys vs. a split across the keyboard).
- Per-step parameter changes (p-locks), automation lanes.
- Chord input: a STRUM (the chord's notes spread over 0..100 ms) as a fifth value or a third page; whether MIDI in
  should go through CHORD too (built: the keys only).
- THE TABLE: whether a lane handed back by OCT+ should rejoin the arrangement at once or at the next launch point;
  more than eight rows (scrolling); follow actions (a slot that launches the next after n passes).
- Performance FX: a momentary mode (an FX only while HOME is held, for GLITCH and STOP); a longer GLITCH buffer
  (1/8 at any tempo, 1/4 slices) if the delay's buffer were halved (2 x 16384, 0.37 s, frees 64 KB); GATE (a
  tempo-synced chop) as a fifth FX on a second HOME page; whether THROW should also feed the reverb.

## Out of scope for v1

Chorus, song chains other than the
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
