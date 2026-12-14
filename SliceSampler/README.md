# SliceSampler (VST3 / Standalone / AU)

Load up to three samples, slice them, pick the slices you want into a bank per sample, and build a new loop
from those banks - by hand or with rhythm algorithms. Pitch and process each slice (or each sample) on the way.

## Build
CMake 3.22+ and a C++17 toolchain. JUCE 7.0.12 is downloaded automatically.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

No compiler? Upload this folder to a GitHub repo - .github/workflows/build.yml builds the
Windows + macOS VST3 for you (Actions tab -> download the artifact).

## Samples (A, B, C), banks and the loop
Click A / B / C to choose the active sample, then Load... (or drop a file on the waveform). Everything above the grid
(waveform, slicing, key map, effects, keyboard) edits the active sample.

The grid has two parts:
- **Three bank rows, one per sample.** A bank is the set of slices of that sample that you want to use. It only ever
  holds slices of its own sample, it is never played by the transport, and Generate never changes it.
- **The LOOP lane** underneath: the new arrangement that actually plays. It can take slices from any bank.

**Look:** each sample has its own colour family (A greens, B purples, C blues) and every slice is a shade of it.
The waveform is an ombre: each transient starts with a little glow in its slice's colour, holds it, then melts into the
colour of the next slice. The same colours are used for slice strips and grid cells, so you can see where a hit
in the loop came from. (Selection and handles are coral pink; there is no yellow anywhere.)

## Sample folder: Load, Folder, Prev, Next, Random
Buttons at the top left:
- **Load...** opens your sample folder (the last folder you loaded from, remembered between sessions and saved with the
  project). Pick a file and it replaces the active sample; that file's folder becomes the sample folder. Dropping a
  file on the waveform does the same.
- **Folder...** sets the sample folder directly, without picking a file.
- **Next** loads the next audio file in the folder onto the active sample (A, B or C), replacing what was there.
  **Prev** goes backwards. Files are in natural name order (kick2 before kick10) and it wraps around at the ends.
  If the loaded file isn't in the folder, Next starts at the first file and Prev at the last.
- **Random** puts a random file from the folder onto every platter - a different file on each one whenever the folder
  has at least three. Press it again for a new set.
- If no folder is set yet, Next / Prev / Random use the folder of the loaded sample, or ask you to pick one.
Only audio files directly inside the folder are used (wav, aiff, flac, ogg, mp3), not sub-folders.
Replacing a sample re-detects its slices, so that sample's bank and any loop cells that used it are cleared (the other
samples and their banks are untouched). Pick your slices after you've settled on the sample.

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
**Mono / Poly** (next to Trigger, default Mono): Mono plays one slice at a time - a new hit cuts the previous one
(a 4 ms fade). The loop lane is one voice and the keyboard / auditions another, so playing a key or auditioning
a slice doesn't cut the loop. Poly lets hits overlap (looping hits still replace the previous loop).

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
**Banks (rows A, B, C)** - 32 cells each:
- Click a row label to make that sample active.
- Select a slice in the waveform, then click an empty cell in that sample's bank row to add it (a bank never holds the
  same slice twice). "Bank all" puts every slice of the active sample in its bank (the first 32).
- Click a filled cell: select it (the waveform jumps to that slice) + audition.
- Drag a bank cell: within its bank it moves (reorders - the order is the order the generator's "In order" uses).
  Drag it onto the loop lane to copy it there; the bank keeps it. Right-click / Cmd-click removes it from the bank.

**Loop lane** - the steps that play (Steps: 1-32). Each cell = a slice + pitch + velocity (+ reverse / repeats):
- Click an empty cell: place the slice selected in the waveform (it is added to its bank if it isn't there yet).
  Click a filled cell: select + audition. Shift-click: overwrite it with the selected slice.
- Drag a cell sideways to move it (Alt/Option-drag: copy). Right-click / Cmd-click or Delete clears it.
- Wheel over a cell: pitch +/-1 st (Shift+wheel: velocity, Alt+wheel: repeats).
  Select a cell, then Up/Down = pitch, Left/Right = repeat count (1-8, shown as "x3"), R = reverse (shown as "R").
- Filled cells show a mini waveform of their slice (scaled to the hit's velocity), mirrored when the hit plays
  backwards and repeated when it has a repeat count.
- Play runs the loop on its own clock (Tempo). When your DAW is playing, the loop follows its tempo and position.
  Steps (1-32), Rate (1/4..1/32), Swing, Grid on/off.

## Generating patterns
Generate builds the **loop lane** from the **banks**: it only uses the slices you picked, it only writes to the loop
lane, and your banks are never touched - so you can keep pressing Generate / Reroll until you like what you hear.
If the banks are empty it tells you to pick some first.
Choose an algorithm, press Generate (Reroll = new seed + generate):
- Euclidean (Bjorklund) - E(3,8) = tresillo, E(5,8) = cinquillo...
- Pattern library - four-on-the-floor, backbeat, offbeat 8ths, tresillo, cinquillo, son / rumba / bossa nova clave,
  shiko, gahu, soukous.
- Cellular automaton - Wolfram rules 30, 90, 110, 45, 150, 18.
- Probability (metric) - N random steps favouring strong beats (or offbeats / flat).
- Number sequences - Thue-Morse, Fibonacci word, golden-ratio spacing.
Rotate shifts the pattern; Variation randomly flips a few steps. **Order** decides which banked slice goes on each hit
(the pool is bank A left to right, then B, then C): in order, reverse, ping-pong, random, random walk, stutter, or
original position (each hit takes the banked slice that sat nearest the same point of its source loop, taking turns
between the samples).
Clear loop empties the loop lane. Clear bank empties the active sample's bank. Whatever Generate makes can be edited
by hand afterwards.

## Export
Export slices... asks for a location, then creates a new folder there named "<sample>_slices" (never reusing an
existing one - repeats become "<sample>_slices (2)") and writes the active sample's slices into it as 24-bit WAVs.
Everything (samples, edits, slices, keys, pitches, effects, banks, loop) is saved with your DAW project; samples are stored
as file paths, so keep the audio files where they are.
