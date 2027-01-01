# Basslayer

A mono bass synth plugin (VST3) for techno, built around a per-note pitch "whoop".

**Status: early development, stage 5.** A mono bass with sine, sharktooth and saw waves, whoop, slide, a 16-step lane, ratchets, a beat-synced kick duck, a timbre section with a bitcrusher and a clean top-end shelf, a resonant filter, two LFOs and presets.
Parameters may still change, so bounce to audio anything you want to keep.

## Install on a Mac (Apple Silicon, macOS 13 or later)

1. Open the **Actions** tab and click the newest run. Under Artifacts, download `Basslayer-macOS-AppleSilicon.zip`. You must be signed in to GitHub.
   If it is missing, GitHub had no Apple Silicon machine free. Use `Basslayer-macOS-AppleSilicon-untested.zip`: the same code, cross-compiled on an Intel Mac, so the automatic checks could not run on it.
2. Unzip it and move `Basslayer.vst3` to `~/Library/Audio/Plug-Ins/VST3`.
3. The plugin is not notarised by Apple, so clear the download flag in Terminal. Do this for every new version, **before** opening Live:

       xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Basslayer.vst3

4. In Live, open **Settings > Plug-Ins** and turn on the VST3 system folders. If Basslayer is missing, hold **Option** and click **Rescan**.

To update, quit Live first, replace the file, then repeat step 3.

## Notes

- Mono, last note wins. Notes restart the wave at phase 0, unless they slide.
- MIDI note 33 is 55 Hz, which Live shows as **A0**.
- Pitch, whoop and envelope settings are read when a note starts. Output, duck, drive, tone, harmonics and most other timbre settings move while a note sounds.

### Step lane

- The clip supplies the notes. Each note takes the settings of the nearest 1/16 step, so groove is fine. One lane is one 4/4 bar, counted from the bar line.
- It works only while the host is playing. While it is on, it replaces Whoop On, Whoop Direction and Whoop Velocity.
- **Slide** goes on the note you slide *to*. If the two notes touch, or the gap is under about a quarter of a step, the sound carries on without restarting. After a longer gap the note restarts but still glides from the old pitch.
- **Repeat** splits one step into 2, 3 or 4 hits. Only the first whoops. A repeating step ignores slide, and always fills one step whatever the note length.

### Kick duck

- Dips on every beat while the host is playing. The way down is a smooth 12 ms curve that finishes as the kick lands. No sidechain needed.

- **Duck Highs**, **Duck Corner** and **Duck Noise** need Timbre On. Then Duck Depth acts below the corner, Duck Highs above it, and Duck Noise on the noise alone. With the timbre section off, Duck Depth acts on the whole sine.

### Timbre

- **Timbre On** switches the whole section, including harmonics, FM, the filter, crush and noise. Off leaves the plain wave.
- **Drive Follow** makes the drive fall with the envelope, so tails clean up. **Clean Sine** mixes the undriven sine back in.
- The harmonics are exact multiples of the note, so they stay in tune. FM uses whole-number ratios for the same reason.
- **Noise Mode:** *Burst* plays with each note. *Bed* runs constantly while the host plays, for pumping with Duck Noise.
- These controls stay usable while dimmed, so a sound can be set up before switching it on.
- Drive, fold, FM and crush run at 4x the project's sample rate.

### Crush

- A bitcrushed layer on top of the bass. It skips Tone and the filter, so a low, filtered bass stays clean underneath.
- It crushes the wave and the harmonic mixer, before the drive.
- **Rate** is in steps per cycle of the note, not in Hz. That keeps the grit in key on every note.
- **Duck Highs** ducks it.

### Shape, Tone and Top end

- The **Wave** menu sets the starting wave: *Sine*, *Sharktooth* (between a triangle and a saw) or *Saw*. It works with Timbre on or off, and a change applies from the next note. The Harmonics bars and Clean Sine always use a sine.
- The display under it shows two cycles of the sound as a note strikes, drawn by the real sound engine. A faint line keeps the shape from before your last change. It leaves out whoop, LFOs, duck, punch and noise.
- **Drive** makes the wave square. **Asymmetry** makes it lopsided and slightly saw-like, mostly at moderate drive. The **Harmonics** bars get closest to a saw: try 83, 55, 42 and 33% with little drive.
- **Tone** has a slope switch: *24 dB* per octave (the default), or *12 dB*, which is softer and never overshoots.
- **Top end** is a clean high shelf over the bass and Crush, after the filter. **Shelf** is its gain and **From** its frequency. **Punch** raises the same shelf for a moment as each note starts, for **Length**.
- It only changes volume, so it adds no harmonics and can only lift what is already there. With little drive, or with Tone or the filter low, set From lower (500 to 1000 Hz) or open those up first. Shelf and Punch together stop at 18 dB.

### Filter

- Sits after the drive and needs Timbre On. **Filter Mode** is *Off* by default, which bypasses it completely.
- *Low* is 24 dB per octave. *Band* and *Notch* are 12. It shapes the bass, not the crush or noise.
- **Tone** still acts as a low-pass before it, so raise Tone to hear the filter open up.
- **Resonance** peaks at about 7 dB. Its maximum falls when the cutoff goes below 200 Hz, so low notes do not turn woofy, and *Low* gets quieter in the lows as resonance rises.
- **Key Track** sets the cutoff to **Track Harmonic** times the note's pitch, so the peak rings in key and follows slides and whoops.

### LFOs

- Each has one target: Tone, Cutoff, Resonance, Drive, Fold, Crush, Noise, Duck (depth) or Whoop (depth). All but the last two need Timbre On.
- The knob is the centre of the movement, and a teal arc shows its range. Negative depth flips it.
- At 100% depth, Tone and Cutoff move 3 octaves each way, Drive and Duck 18 dB, Whoop 12 semitones, and the rest their full range.
- Movement comes from the song position, so a given bar always sounds the same. *Random* repeats every 4 bars (every 16 at the 4-bar rate). While the host is stopped, the LFOs run on at its tempo.
- *Saw* falls from its peak. Use negative depth for a rise.
- Whoop depth is read when a note starts.

### Presets and window

- Click the preset name for the menu, or use the arrows. An asterisk means the sound has been changed since it was loaded.
- Presets hold everything except **Tune**, including the step lane. Turn on *Keep my steps* to change sounds without losing your steps.
- Your own presets are files in `~/Library/Audio/Presets/modularentity/Basslayer` on a Mac.
- In the step lane, click for the next value, drag to paint along a row, and right-click to clear a cell.
- Double-click a knob to reset it, or click its number to type a value. Drag the bottom right corner to resize.

## Next

The internal sequencer: A/B bars, swing and mutate.

## Build it yourself

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release
    ctest --test-dir build -C Release

Built with [JUCE](https://juce.com).
