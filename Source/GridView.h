#pragma once
#include "PluginProcessor.h"

//==============================================================================
// The arrangement grid: 4 lanes x up to 32 steps. Every cell holds a slice from any of the 4 samples.
//   click an empty cell              -> place the slice currently selected in the waveform
//   click a filled cell              -> select it (the waveform jumps to its slice) + audition
//   Shift-click a filled cell        -> overwrite it with the slice selected in the waveform
//   drag a cell onto another cell    -> move it (Alt/Option-drag = copy)
//   right-click / Cmd-click          -> clear the cell        (Delete/Backspace clears the selected cell)
//   mouse wheel on a cell            -> step pitch +/- 1 semitone (Shift+wheel = velocity, Alt+wheel = retrigger)
//   Up / Down arrow                  -> step pitch of the selected cell
//   Left / Right arrow               -> retrigger count (repeats the slice 1..8 times inside the step)
//   R                                -> reverse / un-reverse the selected cell
//   click a lane label               -> choose the lane the generator writes to
class GridView : public juce::Component, private juce::Timer
{
public:
    explicit GridView (SliceSamplerProcessor&);

    int getSelectedLane() const { return selLane; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    static constexpr float labelW = 64.f, headerH = 16.f;

    void timerCallback() override;
    bool cellAt (int x, int y, int& lane, int& step) const;
    juce::Rectangle<float> cellRect (int lane, int step) const;
    void nudgeCell (int lane, int step, int semisDelta, float velDelta, int retrigDelta = 0, bool flipReverse = false);

    SliceSamplerProcessor& proc;
    int selLane = 0, selStep = -1;

    bool dragActive = false;
    int dragFromLane = -1, dragFromStep = -1, dragToLane = -1, dragToStep = -1;
    int previewSlot = -1, previewSliceIdx = -1;
    float wheelAccum = 0.f;

    int seenGrid = -1, seenSlices = -1, seenPlay = -2, seenSlot = -1;
};
