# Basslayer

A mono bass synth plugin (VST3) for techno, built around a per-note pitch "whoop".

**Status: early development, stage 1.** One sine, the whoop, an envelope and an output level.
Parameters may still change, so bounce to audio anything you want to keep.

## Install on a Mac (Apple Silicon, macOS 13 or later)

1. Open the **Actions** tab and click the newest run. Under Artifacts, download `Basslayer-macOS-AppleSilicon.zip`. You must be signed in to GitHub.
   If it is missing, GitHub had no Apple Silicon machine free. Use `Basslayer-macOS-AppleSilicon-untested.zip`: the same code, cross-compiled on an Intel Mac, so the automatic checks could not run on it.
2. Unzip it and move `Basslayer.vst3` to `~/Library/Audio/Plug-Ins/VST3`.
3. The plugin is not notarised by Apple, so clear the download flag once per version, in Terminal:

       xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Basslayer.vst3

4. In Live, open **Settings > Plug-Ins**, turn on the VST3 system folders and rescan.

## Notes

- Mono, last note wins. Notes restart the sine at phase 0.
- MIDI note 33 is 55 Hz, which Live shows as **A0**.
- Sound settings are read when a note starts. Output level changes at once.
- Whoop On: *Every note*, or *Velocity*, which starts at the Whoop Velocity setting and reaches full depth at 127.

## Next

Slide, step lane, ratchets and beat-synced ducking, then the timbre section, filter and LFOs.

## Build it yourself

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release
    ctest --test-dir build -C Release

Built with [JUCE](https://juce.com).
