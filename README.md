# SliceSampler (VST3 / Standalone / AU)

Load up to four samples, slice them, pitch them, and rearrange the slices from all of them in a
4-lane step grid - by hand or with rhythm algorithms.

## Build
CMake 3.22+ and a C++17 toolchain. JUCE 7.0.12 is downloaded automatically.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

No compiler? Upload this folder to a GitHub repo - .github/workflows/build.yml builds the
Windows + macOS VST3 for you (Actions tab -> download the artifact).

## Samples (A-D)
Click A / B / C / D to choose the active sample, then Load... (or drop a file on the waveform).
Everything above the grid (waveform, slicing tools, key map, keyboard) edits the active sample.
Each sample has its own colour; slices from every sample can be used in the grid.
Unload empties the active slot (and removes its cells from the grid).

## Slicing + editing (per sample)
- TRANSIENTS: Sensitivity (live re-detect while dragging) or Detect. BEAT GRID: BPM / Auto / division / Slice to grid.
- Re-slicing replaces that sample's slices and removes its cells from the grid.
- Click a slice: select + audition. Drag an edge of the selected slice: trim just that slice
  (Shift = move touching edges too). Drag any other edge: moves the shared boundary.
- Double-click inside a slice: split. Double-click in a gap: new slice.
- Right-click / Cmd-click on a boundary: merge; on a slice: delete (Delete/Backspace also deletes).
- Wheel = zoom, Shift+wheel = pan.
- Grid cells follow the slice, so trimming or re-pitching a slice updates every cell that uses it.

## Pitch
- SAMPLE PITCH knob: transposes the whole active sample (-24..+24 st, automatable per sample).
- SLICE PITCH knob: transposes only the selected slice. Double-click a knob to reset it.
- Grid cells also have their own +/- semitone offset (mouse wheel over a cell).
- All three add together. Pitch is resampling, so speed changes with pitch (no time-stretch).

## Playing from the keyboard (active sample)
Chop: each slice plays from its assigned key (Learn key, Unassign, Reset map, Map start - as before).
Pitched: the selected slice plays chromatically around the Root note; Loop sustains it while held.

## The grid
4 lanes x up to 32 steps. Each cell = a slice from any sample + step pitch + velocity.
- Click empty cell: place the slice currently selected in the waveform.
- Click filled cell: select it (the waveform jumps to that slice) + audition.
- Shift-click a filled cell: overwrite it with the selected slice.
- Drag a cell to another cell: move (Alt/Option-drag: copy).
- Right-click / Cmd-click: clear. Wheel over a cell: pitch +/-1 st (Shift+wheel: velocity). Up/Down arrows: pitch.
- Click a lane label to choose the lane the generator writes to.
- Transport: Play runs the grid on its own clock (Tempo). When your DAW is playing, the grid follows
  the DAW's tempo and position instead. Steps (1-32), Rate (1/4..1/32), Swing, Lane choke
  (a new hit cuts the previous one in that lane), Grid on/off.

## Generating patterns
Choose an algorithm, press Generate (Reroll = new random seed + generate).
- Euclidean (Bjorklund): spreads N hits as evenly as possible - E(3,8) = tresillo, E(5,8) = cinquillo...
- Pattern library: fixed timelines - four-on-the-floor, backbeat, offbeat 8ths, tresillo, cinquillo,
  son / rumba / bossa nova clave, shiko, gahu, soukous.
- Cellular automaton: Wolfram rules (30, 90, 110, 45, 150, 18) evolved for "Generations" steps.
  With All lanes, each lane is the next generation, so lanes are related but different.
- Probability (metric): picks N steps at random, favouring strong beats (or offbeats / flat).
- Number sequences: Thue-Morse, Fibonacci word, golden-ratio spacing.
Rotate shifts the pattern; Variation randomly flips a few steps afterwards.
Which slice goes in each hit is set by Pool (active sample / all samples / lane = sample) and Order
(in order, reverse, ping-pong, random, random walk, stutter, original position - keeps each slice near where
it sat in its source loop, taking turns between samples).
Target "All lanes": lane 1 gets the full pattern, later lanes get thinner, shifted versions.
Generate replaces the lane(s) it writes to; edit the result by hand afterwards.

## Export
Export slices... asks for a location, then creates a new folder there named "<sample>_slices" (never reusing an
existing one - repeats become "<sample>_slices (2)") and writes the active sample's slices into it as 24-bit WAVs (name_03_C1.wav).
Everything (samples, slices, keys, pitches, grid) is saved with your DAW project; samples are
stored as file paths, so keep the audio files where they are.
