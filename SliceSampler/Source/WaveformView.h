#pragma once
#include "PluginProcessor.h"

//==============================================================================
// Waveform of the active sample with editable slice regions.
//
//   RULER (strip along the top)
//     drag                    -> pick a section (range); drag its edges to adjust, click to clear it
//   SLICES
//     click a slice / strip   -> select + audition it
//     drag an edge of the SELECTED slice -> trim just that slice (Shift = also move touching edges)
//     drag any other edge     -> moves every edge sitting on that boundary
//     double-click in a slice -> split it  |  double-click in a gap -> new slice
//     right-click / Cmd-click -> on a shared boundary: merge  |  on a slice: delete
//   VIEW
//     mouse wheel = zoom at the cursor, Shift+wheel = pan, pinch = zoom, scrollbar = pan,
//     drop an audio file = load into the active sample
class WaveformView : public juce::Component,
                     public juce::FileDragAndDropTarget,
                     private juce::ScrollBar::Listener,
                     private juce::Timer
{
public:
    explicit WaveformView (SliceSamplerProcessor&);

    std::function<void (const juce::File&)> onFileDropped;

    // view
    void zoomFit();
    void zoomBy (double factor);              // < 1 zooms in, > 1 zooms out (around the middle of the view)
    void zoomToSelection();                   // the range if there is one, otherwise the selected slice

    // range (the section picked on the ruler)
    bool getRange (int& start, int& end) const;
    void setRange (int start, int end);
    void clearRange();
    void rangeFromSelectedSlice();

    void deleteSelected();
    void scrollToSelected();                  // bring the selected slice into view (used by the arrow-key navigation)

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    using Slice = SliceSamplerProcessor::Slice;
    struct EdgeHit { int slice = -1; bool isEnd = false; };

    static constexpr int blockSize = 64;
    static constexpr int laneH = 15;
    static constexpr int rulerH = 16;
    static constexpr int scrollH = 12;

    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    void updateScrollBar();
    void zoomToRange (int a, int b);
    void updateRangeDrag (int x);

    void rebuildPeaks();
    void getPeak (int a, int b, float& lo, float& hi) const;
    void clampView();
    int  waveHeight() const { return getHeight() - scrollH; }
    float  sampleToX (double s) const;
    double xToSample (double x) const;

    static std::vector<int> computeLanes (const std::vector<Slice>&, int& laneCount);
    int sliceAtPoint (int x, int y, const std::vector<Slice>&) const;
    EdgeHit edgeAt (int x, const std::vector<Slice>&, int selected) const;
    void eraseAndCommit (std::vector<Slice>, int index);

    SliceSamplerProcessor& proc;
    juce::ScrollBar scrollbar { false };
    std::vector<std::pair<float, float>> peaks;
    double viewStart = 0.0, viewLen = 1.0;

    int rangeStart = -1, rangeEnd = -1;            // -1 = no range
    int rangeAnchor = 0;
    bool rangeDragging = false;

    std::vector<Slice> snapshot;                   // slices at the start of an edge drag
    std::vector<std::pair<int, bool>> dragEdges;   // (slice, isEnd) being dragged
    int dragLo = 0, dragHi = 0;
    bool dragging = false;
    int previewIdx = -1, previewSlot = 0;

    int seenLoad = -1, seenSliceVersion = -1, seenSelected = -2, seenSlot = -1;
    juce::uint64 seenLo = 0, seenHi = 0;
};
