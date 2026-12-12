# SliceSampler (VST3 / Standalone / AU)

Load up to four samples, slice them, pitch and process them, and arrange the slices in a 4-lane step grid -
by hand or with rhythm algorithms.

## Build
CMake 3.22+ and a C++17 toolchain. JUCE 7.0.12 is downloaded automatically.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

No compiler? Upload this folder to a GitHub repo - .github/workflows/build.yml builds the
Windows + macOS VST3 for you (Actions tab -> download the artifact).

## Samples (A-D) and lanes
Click A / B / C / D to choose the active sample, then Load... (or drop a file on the waveform).
Everything above the grid (waveform, slicing, key map, effects, keyboard) edits the active sample.
**Lane A of the grid is sample A, lane B is sample B, and so on - a lane only ever holds and plays slices
of its own sample.**

## Slicing + editing (per sample)
- TRANSIENTS: Sensitivity (live re-detect while dragging) or Detect. BEAT GRID: BPM / Auto / division / Slice to grid.
- Re-slicing replaces that sample's slices and removes its cells from the grid.
- Click a slice: select + audition. Drag an edge of the selected slice: trim just that slice
  (Shift = move touching edges too). Drag any other edge: moves the shared boundary.
- Double-click inside a slice: split (the new half inherits pitch, reverse, loop and effects). Double-click in a gap: new slice.
- Right-click / Cmd-click on a boundary: merge; on a slice: delete (Delete/Backspace also deletes).
- Grid cells follow the slice, so trimming or re-pitching a slice updates every cell that uses it.

## Zoom
- Buttons above the waveform: - / + , Fit, and "Zoom sel" (zooms to the range, or to the selected slice).
- Mouse wheel zooms at the cursor, Shift+wheel (or a sideways scroll) pans, trackpad pinch zooms.
- The bar under the waveform scrolls the view; the strip along the top is a time ruler.

## Picking a section (range) and cutting
Drag along the ruler (the strip at the top of the waveform) to pick a section. Drag its edges to adjust,
click the ruler or press Esc to clear it. "Use slice" sets the range to the selected slice.
- **Play range** loops the section while on. **To slice** / **To loop** turn it into a new slice (To loop also loops it).
- **Crop** keeps only the range. **Cut** removes it and closes the gap. **Undo edit** steps back through the last 4.
Edits change the audio inside the plugin only - your file is never touched - and are saved with the project.
Slices inside a cut disappear (with their grid cells); slices that straddle it shrink.

## Playing from the keyboard (active sample)
Chop: each slice plays from its assigned key (Learn key, Unassign, Reset map, Map start).
Pitched: the selected slice plays chromatically around the Root note.
**Mono / Poly** (next to Trigger, set per sample, default Mono): Mono plays one slice at a time - a new hit
cuts whatever else that sample is playing (a 4 ms fade). Poly lets hits overlap. Other samples are unaffected,
so lanes still play together. In Poly, looping grid hits still replace the previous loop in their lane.

## Pitch
- SAMPLE PITCH knob: transposes the whole active sample (-24..+24 st, automatable per sample).
- SLICE PITCH knob: transposes only the selected slice. Double-click a knob to reset it.
- Grid cells have their own +/- semitone offset (mouse wheel over a cell). All three add together.
- Pitch is resampling, so speed changes with pitch (no time-stretch).

## Effects: per slice or per sample
The **FX** switch (per sample, default **Per slice**) decides where effect settings live:
- **Per slice**: each slice has its own filter / tape stop / LFO / retrigger. The controls show and edit the
  selected slice. "Copy to all slices" copies the current slice's settings to every slice of the sample.
- **Per sample**: one set of settings for the whole sample; every slice uses it.
Both sets are remembered, so you can flip the switch back and forth.
Reverse sample (per sample) and Reverse slice are separate toggles that combine (both = forwards).
Effect settings are not host-automatable parameters (they belong to slices); sample pitch, reverse, Mono/Poly,
FX scope and the playback/grid controls still are.
- **Filter**: Off / Low-pass / High-pass / Band-pass, Cutoff, Res.
- **Tape stop**: the slice slows down to a halt like a stopping tape. **Start** = where in the slice the slowdown
  begins, **Time** = how long it takes. The slowdown never outlasts the slice: if Time is longer than what is left,
  it is shortened so the tape comes to rest as the slice ends. When a key is held (Gate trigger, or a looping slice),
  lifting the key starts the tape stop instead of a plain fade-out. Each retrigger repeat gets its own tape stop.
- **LFO**: one LFO with a Target (Filter, Pitch, Amp, Pan), Shape (sine, triangle, square, saw, random), Rate in Hz
  or synced to tempo (1 bar..1/16) and Depth. Full depth = +/-3 octaves of cutoff, +/-12 semitones, full tremolo or
  full pan. Each voice starts its LFO from the beginning.
- **Retrig**: the slice restarts at 1/4, 1/8, 1/16 or 1/32 notes - while a key is held, and in the grid as many
  repeats as fit in the step. Grid cells can also set their own repeat count (below).

## Loops
"Loop slice" (or To loop): a looping slice repeats while its key is held; in the grid it repeats until the next hit
in that lane or until the transport stops.

## The grid
4 lanes x up to 32 steps. Each cell = a slice of that lane's sample + step pitch + velocity (+ reverse / repeats).
- Click a lane label to make that sample active. Click an empty cell: place that sample's selected slice.
- Click a filled cell: select it (the waveform jumps to that slice) + audition. Shift-click: overwrite it.
- Drag a cell sideways to move it within its lane (Alt/Option-drag: copy). It can't leave its lane.
- Right-click / Cmd-click: clear. Wheel over a cell: pitch +/-1 st (Shift+wheel: velocity, Alt+wheel: repeats).
  Select a cell, then Up/Down = pitch, Left/Right = repeat count (1-8, shown as "x3"), R = reverse (shown as "R").
- Play runs the grid on its own clock (Tempo). When your DAW is playing, the grid follows its tempo and position.
  Steps (1-32), Rate (1/4..1/32), Swing, Grid on/off.

## Generating patterns
Choose an algorithm, press Generate (Reroll = new seed + generate). Each lane is filled from its own sample's slices.
Target "Selected lane" = the active sample's lane; "All lanes" fills every lane that has a sample loaded
(lane 1 gets the full pattern, later lanes thinner, shifted versions).
- Euclidean (Bjorklund) - E(3,8) = tresillo, E(5,8) = cinquillo...
- Pattern library - four-on-the-floor, backbeat, offbeat 8ths, tresillo, cinquillo, son / rumba / bossa nova clave,
  shiko, gahu, soukous.
- Cellular automaton - Wolfram rules 30, 90, 110, 45, 150, 18 (each lane = the next generation).
- Probability (metric) - N random steps favouring strong beats (or offbeats / flat).
- Number sequences - Thue-Morse, Fibonacci word, golden-ratio spacing.
Rotate shifts the pattern; Variation randomly flips a few steps. Order picks which slice goes in each hit:
in order, reverse, ping-pong, random, random walk, stutter, original position (each slice stays near where it
sat in its source loop). Generate replaces the lane(s) it writes to.

## Export
Export slices... asks for a location, then creates a new folder there named "<sample>_slices" (never reusing an
existing one - repeats become "<sample>_slices (2)") and writes the active sample's slices into it as 24-bit WAVs.
Everything (samples, edits, slices, keys, pitches, effects, grid) is saved with your DAW project; samples are stored
as file paths, so keep the audio files where they are.
