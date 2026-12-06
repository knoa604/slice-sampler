#pragma once
#include "PluginProcessor.h"

//==============================================================================
// Waveform with editable slice regions.
//   click a slice (or its strip)      -> select + audition it
//   drag an edge of the SELECTED slice -> trim just that slice (Shift = also move touching edges)
//   drag any other edge               -> moves every edge sitting on that boundary
//   double-click inside a slice       -> split it       |  double-click in a gap -> new slice
//   right-click / Cmd-click           -> on a shared boundary: merge | on a slice: delete
//   Delete / Backspace                -> delete selected slice
//   mouse wheel = zoom, Shift+wheel = pan, drop an audio file = load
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
    int previewIdx = -1;

    int seenLoad = -1, seenSliceVersion = -1, seenSelected = -2;
    juce::uint64 seenLo = 0, seenHi = 0;
};

//==============================================================================
// Keyboard that tints the keys that do something.
class MappedKeyboard : public juce::MidiKeyboardComponent
{
public:
    MappedKeyboard (juce::MidiKeyboardState& s, SliceSamplerProcessor& p)
        : juce::MidiKeyboardComponent (s, juce::MidiKeyboardComponent::horizontalKeyboard), proc (p) {}

    void drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> area,
                        bool isDown, bool isOver, juce::Colour line, juce::Colour text) override;
    void drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> area,
                        bool isDown, bool isOver, juce::Colour fill) override;
private:
    enum class Tint { none, range, mapped, selected };
    Tint tintFor (int note) const;
    SliceSamplerProcessor& proc;
};

//==============================================================================
class SliceSamplerEditor : public juce::AudioProcessorEditor,
                           private juce::Timer,
                           private juce::MidiKeyboardStateListener
{
public:
    explicit SliceSamplerEditor (SliceSamplerProcessor&);
    ~SliceSamplerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;
    void handleNoteOn (juce::MidiKeyboardState*, int, int note, float) override;
    void handleNoteOff (juce::MidiKeyboardState*, int, int, float) override {}

    void finishLearn (int note);
    void chooseAndLoad();
    void chooseAndExport();
    void loadFile (const juce::File&);
    void setupSlider (juce::Slider&, juce::Label&, const juce::String& text, const juce::String& suffix = {});
    void setupTag (juce::Label&, const juce::String& text);
    void updateInfoLabel();

    SliceSamplerProcessor& proc;
    WaveformView waveform;
    MappedKeyboard keyboard;

    juce::TextButton loadButton { "Load..." }, fitButton { "Fit" }, exportButton { "Export slices..." },
                     detectButton { "Detect" }, gridButton { "Slice to grid" },
                     autoBpmButton { "Auto" }, clearButton { "Clear" },
                     learnButton { "Learn key" }, unassignButton { "Unassign" },
                     resetMapButton { "Reset map" }, deleteButton { "Delete slice" };
    juce::Label fileLabel, transTag, gridTag, sliceTag, playTag, sliceInfo,
                sensLabel, bpmLabel, gainLabel, attackLabel, releaseLabel, startLabel, rootLabel;
    juce::Slider sensSlider, bpmSlider, gainSlider, attackSlider, releaseSlider, startSlider, rootSlider;
    juce::ComboBox divBox, triggerBox, playModeBox;
    juce::ToggleButton chokeButton { "Mono choke" }, loopButton { "Loop" };

    std::unique_ptr<SliderAtt> sensAtt, bpmAtt, gainAtt, attackAtt, releaseAtt, startAtt, rootAtt;
    std::unique_ptr<ComboAtt> divAtt, triggerAtt, playModeAtt;
    std::unique_ptr<ButtonAtt> chokeAtt, loopAtt;

    std::unique_ptr<juce::FileChooser> chooser;
    std::atomic<bool> learning { false };
    std::atomic<int> learnedNote { -1 };
    int lastStartVal = 36;
    juce::String lastFileLabel, lastInfo;
    int lastNum = -1, lastSel = -2, lastMode = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SliceSamplerEditor)
};
