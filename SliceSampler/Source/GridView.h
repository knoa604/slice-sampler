#pragma once
#include "PluginProcessor.h"
#include <map>
#include <tuple>

//==============================================================================
// One component, two roles (the editor creates one of each):
//
//   Mode::banks - three thin rows, one per sample (A, B, C). A BANK is the set of slices you picked from that sample.
//   It only holds slices of its own sample, is never played by the transport, and Generate never changes it.
//     click a row label          -> make that sample active
//     click an empty bank cell   -> add the slice currently selected in the waveform (no duplicates)
//     click a filled bank cell   -> select it (the waveform jumps to the slice) + audition
//     drag a bank cell           -> within its bank: move it.  Onto the multi lane: copy it there (the bank keeps it)
//     right-click / Cmd-click    -> remove it from the bank
//
//   Mode::loop - the MULTI LANE: the arrangement that plays, and the only lane that mixes slices from several samples.
//     click an empty cell        -> place the slice selected in the waveform (it is added to its bank if needed)
//     click a filled cell        -> select + audition.  Shift-click: overwrite with the selected slice
//     drag a cell sideways       -> move it (Alt/Option-drag = copy)
//     right-click / Cmd-click    -> clear it (Delete/Backspace clears the selected cell)
//     mouse wheel on a cell      -> pitch +/- 1 semitone (Shift+wheel = velocity, Alt+wheel = repeats)
//     with a cell selected:  Up / Down = pitch,  Left / Right = repeat count (1..8),  R = reverse,  Esc = deselect
//
// Filled cells show a mini waveform of their slice (mirrored if it plays backwards, repeated for retriggers).
class GridView : public juce::Component, private juce::Timer
{
public:
    enum class Mode { banks, loop };

    GridView (SliceSamplerProcessor&, Mode);

    void setPeer (GridView* other) { peer = other; }    // the banks view hands slices to the multi lane view

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    static constexpr int bankPanelHeight = 92;      // three bank rows
    static constexpr int loopPanelHeight = 86;      // step numbers + the multi lane

private:
    static constexpr float labelW = 90.f, bankRowH = 30.f, stepHeaderH = 14.f;
    static constexpr int bankCols = SliceSamplerProcessor::maxSteps;

    void timerCallback() override;
    float loopTop() const;
    float loopRowH() const;
    bool cellAt (int x, int y, int& lane, int& step) const;
    juce::Rectangle<float> cellRect (int lane, int step) const;
    void nudgeCell (int step, int semisDelta, float velDelta, int retrigDelta = 0, bool flipReverse = false);
    void setDropStep (int step);
    void audition (int slot, int sliceIdx, int semis);

    // Mini waveform of a slice (min/max per bucket, normalised to the slice's own peak), cached so painting stays cheap.
    using Peaks = std::vector<std::pair<float, float>>;
    const Peaks& peaksFor (int slot, int sliceId, int start, int end, int buckets);
    std::map<std::tuple<int, int, int, int, int, int>, Peaks> peakCache;

    SliceSamplerProcessor& proc;
    Mode mode;
    GridView* peer = nullptr;
    int selLane = 0, selStep = -1;                    // the selected cell
    int dropStep = -1;                                // drop highlight while a bank cell is dragged over this (multi lane) view

    bool dragActive = false;
    int dragFromLane = -1, dragFromStep = -1, dragToLane = -1, dragToStep = -1;
    int previewSlot = -1, previewSliceIdx = -1;
    float wheelAccum = 0.f;

    int seenGrid = -1, seenSlices = -1, seenPlay = -2, seenSlot = -1;
};
