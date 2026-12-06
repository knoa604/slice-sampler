# SliceSampler (VST3 / Standalone / AU)

Load a sample, see the waveform, slice it by transients or a beat grid, edit the
slices, play them from the keyboard (chopped or pitched), and export them as WAVs.

## Build
Requires CMake 3.22+ and a C++17 toolchain (Visual Studio 2022, Xcode, or gcc/clang
+ JUCE's Linux deps). JUCE 7.0.12 is downloaded automatically.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

The VST3 is copied to your system plugin folder after the build; a Standalone app
is also produced under build/SliceSampler_artefacts/ for quick testing.

## Slicing
- Load... or drag an audio file onto the waveform (wav / aiff / flac / ogg / mp3)
- TRANSIENTS: drag Sensitivity (live re-detect) or press Detect
- BEAT GRID: set BPM (Auto guesses it from loop length), pick a division, "Slice to grid"
- Re-slicing resets edits and key assignments. Clear = one slice for the whole file.

## Play modes
**Chop** - each slice plays from the key it is assigned to. Keys are tinted on the
on-screen keyboard (orange = selected slice's key).
**Pitched** - the selected slice is played chromatically across the whole keyboard.
The Root note plays it at original pitch; others are resampled up/down (pitch and
speed change together). Click another slice to switch which one is played.
Turn on Loop to sustain it while a key is held (Loop forces gate behaviour).

## Editing slices (waveform)
- Click a slice or its strip: select + audition it. Overlapping slices stack in rows.
- Drag an edge of the SELECTED slice: trim only that slice (slices may overlap or leave gaps).
  Hold Shift to also move any edges touching it.
- Drag an edge of an unselected slice: moves that whole shared boundary.
- Double-click inside a slice: split it. Double-click in a gap: new slice.
- Right-click / Cmd-click a shared boundary: merge. On a slice: delete it.
  (Delete/Backspace or the Delete slice button also delete the selected slice.)
- Wheel = zoom, Shift+wheel = pan.

## Assigning keys
- Select a slice, press Learn key, then press a key (on-screen or MIDI). If that key
  already had a slice, the two swap keys - that's the quick way to rearrange.
  In Pitched mode, Learn sets the Root note instead.
- Unassign removes the key; Reset map re-maps slices in order from Map start.
- Dragging Map start shifts the whole key map up/down, keeping your layout.

## Other
- Trigger: One-shot plays the whole slice; Gate stops on note-off (Release applies).
- Mono choke: a new note cuts the previous ones.
- Export slices...: 24-bit stereo WAVs using your edited lengths, named
  name_01_C1.wav (slice number + assigned key).
- Sample path, slice regions, key map and selection are saved with your DAW project.

## Building without installing a compiler (GitHub Actions)
1. Create a free GitHub repo and upload the contents of this folder (including the hidden .github folder).
2. Open the repo's Actions tab; the "Build plugin" workflow runs on every push (or press "Run workflow").
3. When it finishes, download the SliceSampler-windows-latest artifact and copy the
   SliceSampler.vst3 folder into C:\Program Files\Common Files\VST3.
(The macOS build is unsigned, so macOS may require you to approve it in Privacy & Security.)
