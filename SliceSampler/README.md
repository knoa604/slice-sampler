# SliceSampler (VST3 / Standalone / AU)

Load up to three samples, slice them, pick the slices you want to keep in a bank per sample, and build a new loop
on the multi lane from those banks - by hand or with rhythm algorithms. Pitch and process each slice (or each
sample) on the way.

## Build
CMake 3.22+ and a C++17 toolchain. JUCE 7.0.12 is downloaded automatically.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

No compiler? Upload this folder to a GitHub repo - .github/workflows/build.yml builds the
Windows + macOS VST3 for you (Actions tab -> download the artifact).

## The layout, top to bottom
1. Sample folder buttons (Load, Folder, Prev, Next, Random), the three sample platters A / B / C, Unload, Export.
2. Slicing tools, then the selected-slice tools, then zoom + range (with the sample info and the **Hide FX** button).
3. **The waveform of the active sample.**
4. The controls + effects block: playback controls, FX scope / filter / tape stop / LFO on the left, and the
   **knobs on the right** (sample pitch, slice pitch, comb filter, bitcrusher).
5. **The three banks.**
6. Multi-lane transport + the generator.
7. **The multi lane** (flips to the keyboard).

**Everything is meant to fit on your screen at once.** The window opens at a size that fits the screen it is on, and
the waveform, the banks and the multi lane are always visible together. When the window is too short for the controls
+ effects block (the waveform would drop below 120 px) the block hides itself; the **Hide FX / Show FX** button hides
or shows it by hand. Hidden effects keep working - they are just out of sight.

## Samples (A, B, C), banks and the multi lane
Click A / B / C to choose the active sample, then Load... (or drop a file on the waveform). Everything above the banks
(waveform, slicing, key map, effects) edits the active sample.
- **Three bank rows, one per sample.** A bank is the set of slices of that sample that you want to keep. It only ever
  holds slices of its own sample, it is never played by the transport, and Generate never changes it. The banks are
  only there to choose slices.
- **The multi lane** is the bottom panel: the arrangement that actually plays, and the **only** lane where slices from
  several samples go together. All the algorithms and Generate work on the multi lane, using only the slices in your banks.
- **Show keyboard / Show multi lane** (button at the right of the transport row) flips the bottom panel between the multi
  lane and the on-screen keyboard. The multi lane is shown by default; the keyboard (and MIDI) still play whichever
  sample is active.

**Look:** every sample has its own colour family (A greens, B purples, C blues) and each slice is a shade of it. The
waveform is an ombre: each transient starts with a little glow in its slice's colour, holds it, then melts into the
colour of the next slice. The same colours are used on the slice strips and in the grid cells. Selection, handles and
pressed keys are bright pink; there is no yellow in the interface.

## Navigating with the keyboard
- **Left / Right**: previous / next slice of the active sample (in the order they sit in the waveform; it wraps around,
  scrolls the waveform if you are zoomed in, and plays the slice so you hear it).
- **Up / Down**: previous / next sample platter (empty ones are skipped).
- **Enter**: keep the selected slice - add it to its bank, or take it out again if it is already there.
  Banked slices show a pink dot on their strip in the waveform.
- While a multi-lane cell is selected the arrow keys edit that cell instead (see below); press **Esc** to deselect it and
  go back to navigating. Click the waveform or a bank cell to give the keys back to navigation too.
- Your DAW has to pass key presses to the plugin window for this to work (some hosts keep the arrow keys for themselves).

## Sample folder: Load, Folder, Prev, Next, Random
- **Load...** opens your sample folder (the last folder you loaded from, remembered between sessions and saved with the
  project). Pick a file and it replaces the active sample; that file's folder becomes the sample folder. Dropping a
  file on the waveform does the same.
- **Folder...** sets the sample folder directly, without picking a file.
- **Next** loads the next audio file in the folder onto the active sample, replacing what was there. **Prev** goes
  backwards. Files are in natural name order (kick2 before kick10) and it wraps around at the ends.
- **Random** puts a random file from the folder onto every platter - a different one on each whenever the folder has at
  least three. Press it again for a new set.
- If no folder is set yet, Next / Prev / Random use the folder of the loaded sample, or ask you to pick one.
Only audio files directly inside the folder are used (wav, aiff, flac, ogg, mp3).
Replacing a sample re-detects its slices, so that sample's bank and any multi-lane cells that used it are cleared.

## Slicing + editing (per sample)
- TRANSIENTS: Sensitivity (live re-detect while dragging) or Detect. BEAT GRID: BPM / Auto / division / Slice to grid.
- Re-slicing replaces that sample's slices and removes its cells from the banks and multi lane.
- Click a slice: select + audition. Drag an edge of the selected slice: trim just that slice
  (Shift = move touching edges too). Drag any other edge: moves the shared boundary.
- Double-click inside a slice: split (the new half inherits pitch, reverse, loop and effects). Double-click in a gap: new slice.
- Right-click / Cmd-click on a boundary: merge; on a slice: delete (Delete/Backspace also deletes).
- Multi-lane cells follow their slice, so trimming or re-pitching a slice updates every cell that uses it.

## Zoom
- Buttons above the waveform: - / + , Fit, and "Zoom sel" (zooms to the range, or to the selected slice).
- Mouse wheel zooms at the cursor, Shift+wheel (or a sideways scroll) pans, trackpad pinch zooms.
- The bar under the waveform scrolls the view; the strip along the top is a time ruler.

## Picking a section (range) and cutting
Drag along the ruler to pick a section. Drag its edges to adjust, click the ruler or press Esc to clear it.
"Use slice" sets the range to the selected slice.
- **Play range** loops the section while on. **To slice** / **To loop** turn it into a new slice (To loop also loops it).
- **Crop** keeps only the range. **Cut** removes it and closes the gap. **Undo edit** steps back through the last 4.
Edits change the audio inside the plugin only - your file is never touched - and are saved with the project.
Slices inside a cut disappear (with their grid cells); slices that straddle it shrink.

## Playing from the keyboard (active sample)
Chop: each slice plays from its assigned key (Learn key, Unassign, Reset map, Map start).
Pitched: the selected slice plays chromatically around the Root note.
**Mono / Poly** (next to Trigger, default Mono): Mono plays one slice at a time - a new hit cuts the previous one
(a 4 ms fade). The multi lane is one voice and the keyboard / auditions another, so playing a key or auditioning a slice
doesn't cut the loop. Poly lets hits overlap (looping hits still replace the previous loop).
(To use "Learn key" with the on-screen keys, flip the bottom panel to the keyboard first; MIDI keys always work.)

## Pitch
- SAMPLE PITCH knob: transposes the whole active sample (-24..+24 st, automatable per sample).
- SLICE PITCH knob: transposes only the selected slice. Double-click any knob to reset it.
- Multi-lane cells have their own +/- semitone offset (mouse wheel over a cell). All three add together.
- Pitch is resampling, so speed changes with pitch (no time-stretch).

## Effects: per slice or per sample
The **FX** switch (per sample, default **Per slice**) decides where effect settings live:
- **Per slice**: each slice has its own settings. The controls show and edit the selected slice.
  "Copy to all slices" copies the current slice's settings to every slice of the sample.
- **Per sample**: one set of settings for the whole sample; every slice uses it.
Both sets are remembered, so you can flip the switch back and forth.
Effects run in this order: bitcrusher -> comb filter -> filter, then the LFO / amp.
Reverse sample (per sample) and Reverse slice are separate toggles that combine (both = forwards).
Effect settings are not host-automatable (they belong to slices); sample pitch, reverse, Mono/Poly, FX scope and the
playback / transport controls are.
- **Filter**: Off / Low-pass / High-pass / Band-pass, Cutoff, Res.
- **Comb filter** (knobs): **Freq** sets the pitch it rings at (40-2000 Hz), **Feedback** how long it rings, **Mix**
  how much you hear (0 = off). A short feedback delay: turns drums into pitched, metallic or "plucked" tones.
- **Bitcrusher** (knobs): **Bits** (16 = off, down to 2), **Rate** (sample-rate reduction: keeps every Nth sample,
  1 = off, up to /40) and **Mix**. Active when Bits < 16 or Rate > 1.
- **Tape stop**: the slice slows down to a halt like a stopping tape. **Start** = where in the slice the slowdown
  begins, **Time** = how long it takes. It never outlasts the slice: if Time is longer than what is left, it is
  shortened so the tape comes to rest as the slice ends. With a held key (Gate trigger, or a looping slice), lifting the
  key starts the tape stop instead of a plain fade-out. Each retrigger repeat gets its own tape stop.
- **LFO**: one LFO with a Target (Filter, Pitch, Amp, Pan), Shape, Rate in Hz or synced to tempo (1 bar..1/16) and
  Depth. Full depth = +/-3 octaves of cutoff, +/-12 semitones, full tremolo or full pan.
- **Retrig**: the slice restarts at 1/4, 1/8, 1/16 or 1/32 notes - while a key is held, and on the multi lane as many
  repeats as fit in the step. Cells can also set their own repeat count (below).

## Loops
"Loop slice" (or To loop): a looping slice repeats while its key is held; on the multi lane it repeats until the next
hit or until the transport stops.

## Banks and the multi lane
**Banks (rows A, B, C)** - 32 cells each:
- Click a row label to make that sample active.
- Select a slice in the waveform, then click an empty cell in that sample's bank row to add it (a bank never holds the
  same slice twice) - or select it and press Enter. "Bank all" puts every slice of the active sample in its bank
  (the first 32).
- Click a filled cell: select it (the waveform jumps to that slice) + audition.
- Drag a bank cell: within its bank it moves (reorders - the order is the order the generator's "In order" uses).
  Drag it down onto the multi lane to copy it there; the bank keeps it. Right-click / Cmd-click removes it from the bank.

**Multi lane** - the steps that play (Steps: 1-32). Each cell = a slice + pitch + velocity (+ reverse / repeats):
- Click an empty cell: place the slice selected in the waveform (it is added to its bank if it isn't there yet).
  Click a filled cell: select + audition. Shift-click: overwrite it with the selected slice.
- Drag a cell sideways to move it (Alt/Option-drag: copy). Right-click / Cmd-click or Delete clears it.
- Wheel over a cell: pitch +/-1 st (Shift+wheel: velocity, Alt+wheel: repeats).
  With a cell selected: Up/Down = pitch, Left/Right = repeat count (1-8, shown as "x3"), R = reverse (shown as "R").
- Filled cells show a mini waveform of their slice (scaled to the hit's velocity), mirrored when the hit plays
  backwards and repeated when it has a repeat count.
- Play runs the multi lane on its own clock (Tempo). When your DAW is playing, it follows the DAW's tempo and position.
  Steps (1-32), Rate (1/4..1/32), Swing, Grid on/off.

## Generating patterns
Generate builds the **multi lane** from the **banks**: it only uses the slices you picked, it only writes to the multi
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
Clear multi empties the multi lane. Clear bank empties the active sample's bank. Whatever Generate makes can be edited
by hand afterwards.

## Export
Export slices... asks for a location, then creates a new folder there named "<sample>_slices" (never reusing an
existing one - repeats become "<sample>_slices (2)") and writes the active sample's slices into it as 24-bit WAVs.
Everything (samples, edits, slices, keys, pitches, effects, banks, multi lane, sample folder) is saved with your DAW
project; samples are stored as file paths, so keep the audio files where they are.
