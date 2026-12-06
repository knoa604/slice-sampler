#pragma once
#include "PluginProcessor.h"

//==============================================================================
// Waveform of the active sample with editable slice regions.
//   click a slice (or its strip)       -> select + audition it
//   drag an edge of the SELECTED slice -> trim just that slice (Shift = also move touching edges)
//   drag any other edge                -> moves every edge sitting on that boundary
//   double-click inside a slice        -> split it  |  double-click in a gap -> new slice
//   right-click / Cmd-click            -> on a shared boundary: merge  |  on a slice: delete
//   Delete / Backspace                 -> delete the selected slice
//   mouse wheel = zoom, Shift+wheel = pan, drop an audio file = load into the active slot
class WaveformView : public juce::Component,
                     public juce::FileDragAndDropTarget,
                     private juce::Timer
{
public:
    explicit WaveformView (SliceSamplerProcessor&);

    std::function<void (const juce::File&)> onFileDropped;

    void zoomFit();
    void deleteSelected();

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    using Slice = SliceSamplerProcessor::Slice;
    struct EdgeHit { int slice = -1; bool isEnd = false; };

    static constexpr int blockSize = 64;
    static constexpr int laneH = 15;

    void timerCallback() override;
    void rebuildPeaks();
    void getRange (int a, int b, float& lo, float& hi) const;
    void clampView();
    float  sampleToX (double s) const;
    double xToSample (double x) const;

    static std::vector<int> computeLanes (const std::vector<Slice>&, int& laneCount);
    int sliceAtPoint (int x, int y, const std::vector<Slice>&) const;
    EdgeHit edgeAt (int x, const std::vector<Slice>&, int selected) const;
    void eraseAndCommit (std::vector<Slice>, int index);

    SliceSamplerProcessor& proc;
    std::vector<std::pair<float, float>> peaks;
    double viewStart = 0.0, viewLen = 1.0;

    std::vector<Slice> snapshot;                       // slices at the start of an edge drag
    std::vector<std::pair<int, bool>> dragEdges;       // (slice, isEnd) being dragged
    int dragLo = 0, dragHi = 0;
    bool dragging = false;
    int previewIdx = -1, previewSlot = 0;

    int seenLoad = -1, seenSliceVersion = -1, seenSelected = -2, seenSlot = -1;
    juce::uint64 seenLo = 0, seenHi = 0;
};
