# Seedbank

**A one-button generative synth for Akai MPC standalone. ROLL invents a genre-shaped idea (key, chords, lead, chords, bass, texture, drums and FX) that plays in sync with the MPC, with a live pixel screen.**

![Seedbank](images/seedbank.png)

## Download

Download **[`seedbank-1.0.0-mpc.zip`](https://github.com/Echoscape/seedbank/raw/main/download/seedbank-1.0.0-mpc.zip)** (also in the [`download`](download/) folder). Unzip it and copy the
`ECHOSCAPE - VST - Seedbank` folder into **VST2 Plugins** on your MPC drive.

## Demos

Offline renders, 8 bars each: [Hyperpop](demos/Seedbank-demo-Hyperpop.mp3) · [Future Bass](demos/Seedbank-demo-Future-Bass.mp3) · [Slushwave](demos/Seedbank-demo-Slushwave.mp3)

## Screenshots

**Parts: level, tone, length, octave, mute, lock, dice**

![Parts: level, tone, length, octave, mute, lock, dice](images/parts.png)

**Sends and drums**

![Sends and drums](images/sends.png)

**Master FX**

![Master FX](images/fx.png)

**Setup**

![Setup](images/setup.png)

## Details

A one-button generative synth for the Akai MPC. Press **ROLL** and Seedbank makes up a whole musical
idea from a random seed:

- a key and scale
- a chord progression
- up to five parts: lead, chords, bass, texture and drums
- for each part, one of ten synth engines plus a pattern
- FX that suit the genre

The idea plays in time with the MPC. Hold a pad to move it to another key. A 32 × 12 pixel screen
shows what's playing.

It's inspired by one-button random synths like the RND (Cyma Forma / Bambounou). Seedbank uses
none of their code, firmware or sounds: every engine, pattern and visual is original.

## Genres

Hyperpop · Botanica · RnB · Nu Disco · Future Bass · Trap · Digicore · Synthwave · Slushwave ·
Nuwave · Future RnB · **Any** (picks a genre at random on each roll)

Each genre shapes:
- **Harmony:** which scales, progressions and chord extensions (7ths, 9ths) it uses, and how long
  each chord lasts.
- **Engines:** which engines each part tends to get.
- **Patterns:**
  - Lead: arp, melody, chip arp or delayed plucks.
  - Chords: pad, stabs, offbeat, chops or strum.
  - Bass: roots, octaves, 808 slides, acid, funk or pulse.
  - Texture: echo plucks, sparkle, vox chops, drone or counter-melody.
- **Drums:** the drum style.
- **FX ranges:** delay, reverb, chorus, crush, pump, wobble, drive, lofi and swing.

**Engines:** Analog, FM, Acid, Noise, Vox (formant), Pluck (Karplus-Strong), SuperSaw, Additive,
Chip (pulse, 4-bit volume steps) and 808.

## Playing it

| Control | What it does |
| --- | --- |
| **ROLL** | Makes a new idea. Locked parts are kept. |
| **PREV / NEXT** | Steps through the last 64 rolls. |
| **MUTATE** | Rewrites the patterns of one or two unlocked parts. The sounds stay. |
| **Lock / Dice** (PARTS page) | Lock keeps a part through rolls. Dice re-rolls only that part. |
| **Lock Key** | Keeps the key and progression when you roll. |
| **Pads** | The pad you hold sets the key; the chords and every part follow. With **Latch** on, the key stays after you let go. |
| **Run** | **Always**: plays straight away, synced to the MPC when it's playing. **Transport**: plays only while the MPC plays. **Pad Hold**: plays while you hold a pad. |
| **Density** | Thins out the patterns below 50%. Above 50% it adds ghost notes. |
| **Genre** | Changing it rolls a new idea in that genre. Each built-in program is a genre preset. |
| **Visual** | Life, Rain, Bars, Tunnel, Roll, Scope, Dust or Steps. **Auto** lets each idea pick one. |

Every roll sets:
- the FX (delay, reverb, chorus, crush, pump, wobble, drive, lofi)
- each part's echo and space sends
- the swing

It also puts Tone, Length and Octave back in the middle. Your part levels are left alone.

A project remembers its idea as seeds, so it plays the same idea when you reopen it. To keep
several ideas, save each one as a program.

## Pages

| Key | Page | What's on it |
| --- | --- | --- |
| F1 | SEEDBANK | Pixel screen, idea table, ROLL, prev/next/mutate, genre, visual, density, run, pads |
| F1 | PARTS | For each synth part: level, tone, length, octave, mute, lock, dice |
| F2 | SENDS | Echo and space sends, drums (level, tone, length, on, mute, lock, dice), groove |
| F2 | FX | Delay, reverb + chorus, colour (drive, crush, lofi, wobble), pump |
| F3 | SETUP | Genre, visual, run, pads, latch, lock key, output |

The sub-pages show a smaller copy of the screen and a ROLL button too.


## Honest notes

- It assumes 4/4. Ideas loop over 2–8 bars.
- **CPU:** on a desktop it uses about 1.5–2.7% of one core with all five parts and the FX running.
  Pads made of 6 voices of FM or SuperSaw are the heaviest. On the MPC, expect several times
  that. Mute parts you don't need.
- **Levels:** each new idea is loudness-matched part by part. Seedbank renders each part silently
  for a moment to measure it, so ROLL takes a fraction of a second.
- **Pixel screen:** each pixel is a read-only parameter (384 of them), updated about 12 times a
  second. If the MPC's screen feels sluggish, set Visual to Bars or Steps.
- **Test host warnings:** the SDK's host test warns that sound continues after all-notes-off.
  That's expected with Run = Always, because the pattern keeps playing; voices are released, and
  any held pad keys are cleared unless Latch is on. It also warns that the saved state changes
  between saves; that's because the pixel screen keeps moving.

## Requirements

- MPC OS 3.10.1 or newer.
- On the MPC, go to **Preferences → Enhancements (Beta)** and turn on **Enable Enhancements** and
  **External Plugin Support**.
- Seedbank is an instrument, so it does not run on the MPC Sample.

## Building from source

These are plugins for Akai's MPC plugin builder SDK.

1. Copy this repository's contents into `plugins/Seedbank/` inside the SDK.
2. Build with `python3 tools/build.py "plugins/Seedbank"`.
3. Package with `python3 tools/package.py "plugins/Seedbank"`.

The skin is generated by `tools/make_skin.py`, and `tools/preview.py` renders the mock-ups in
`images/`. `tools/render.cpp` is a desktop harness for offline renders.

## About

Made by **ECHOSCAPE**: [thumpermusic.us](https://www.thumpermusic.us/)

Seedbank is inspired by one-button random synths such as the RND by Cyma Forma and Bambounou. It contains none of their code, firmware or sounds, and it isn't affiliated with or endorsed by them. Akai and MPC are trademarks of inMusic Brands. Seedbank is an independent plugin and isn't affiliated with or endorsed by inMusic.

## Support ECHOSCAPE

If you enjoy this, you can support ECHOSCAPE and find more music and plugins here:

- **Bandcamp:** [thumper1.bandcamp.com](https://thumper1.bandcamp.com/)
- **Ko-fi:** [ko-fi.com/jamiestarrmusic](https://ko-fi.com/jamiestarrmusic)
