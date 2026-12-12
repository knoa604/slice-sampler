#pragma once
#include "PluginProcessor.h"

//==============================================================================
// The arrangement grid: 4 lanes x up to 32 steps. LANE N IS SAMPLE N: a lane only ever holds (and plays)
// slices of its own sample - lane A = sample A, lane B = sample B, and so on.
//   click a lane label               -> make that sample the active one (also the lane the generator fills)
//   click an empty cell              -> place that sample's selected slice (and make the sample active)
//   click a filled cell              -> select it (the waveform jumps to its slice) + audition
//   Shift-click a filled cell        -> overwrite it with the sample's selected slice
//   drag a cell sideways             -> move it within its lane (Alt/Option-drag = copy)
//   right-click / Cmd-click          -> clear the cell        (Delete/Backspace clears the selected cell)
//   mouse wheel on a cell            -> step pitch +/- 1 semitone (Shift+wheel = velocity, Alt+wheel = retrigger)
//   Up / Down arrow                  -> step pitch of the selected cell
//   Left / Right arrow               -> retrigger count (repeats the slice 1..8 times inside the step)
//   R                                -> reverse / un-reverse the selected cell
class GridView : public juce::Component, private juce::Timer
{
public:
    explicit GridView (SliceSamplerProcessor&);

    int getSelectedLane() const;                      // = the active sample

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    static constexpr float labelW = 74.f, headerH = 16.f;

    void timerCallback() override;
    bool cellAt (int x, int y, int& lane, int& step) const;
    juce::Rectangle<float> cellRect (int lane, int step) const;
    void nudgeCell (int lane, int step, int semisDelta, float velDelta, int retrigDelta = 0, bool flipReverse = false);

    SliceSamplerProcessor& proc;
    int selLane = 0, selStep = -1;                    // the selected cell

    bool dragActive = false;
    int dragFromLane = -1, dragFromStep = -1, dragToStep = -1;
    int previewSlot = -1, previewSliceIdx = -1;
    float wheelAccum = 0.f;

    int seenGrid = -1, seenSlices = -1, seenPlay = -2, seenSlot = -1;
};
