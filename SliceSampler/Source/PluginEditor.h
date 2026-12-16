#pragma once
#include "PluginProcessor.h"
#include "WaveformView.h"
#include "GridView.h"

//==============================================================================
// Keyboard that tints the keys that do something (for the active sample).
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

    // Left / Right = previous / next slice, Up / Down = previous / next sample platter, Enter = keep the slice
    // (add it to / remove it from its bank).
    bool keyPressed (const juce::KeyPress&) override;

private:
    using Fx        = SliceSamplerProcessor::Fx;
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
    void chooseSampleFolder();
    void withSampleFolder (std::function<void()> action);     // runs `action` once a sample folder is known
    void stepSample (int direction);
    void randomSamples();
    void bindSlotParams();
    void refreshPresets();
    void generate();
    void clearLoop();
    void clearBank();
    void bankAll();
    void updateInfoLabel();
    void setRangePlaying (bool on);
    void rangeToNewSlice (bool loop);
    void cropOrCut (bool crop);
    void syncFxControls();
    void stepSlice (int direction);
    void stepPlatter (int direction);
    void toggleBankSelected();
    void auditionSelected();
    void showKeyboard (bool show);                  // the bottom panel is either the multi lane or the keyboard
    void setupFxKnob (juce::Slider&, juce::Label&, const juce::String& text);
    void editFx (const std::function<void (Fx&)>&);

    void setupSlider (juce::Slider&, juce::Label&, const juce::String& text, const juce::String& suffix = {});
    void setupKnob (juce::Slider&, juce::Label&, const juce::String& text);
    void setupLabel (juce::Label&, const juce::String& text);
    void setupTag (juce::Label&, const juce::String& text);

    SliceSamplerProcessor& proc;
    WaveformView waveform;
    GridView banksView, loopView;                   // the three banks, and the multi lane (bottom panel)
    MappedKeyboard keyboard;                        // flips in over the multi lane

    // file / slots
    juce::TextButton loadButton { "Load..." }, fitButton { "Fit" }, exportButton { "Export slices..." },
                     unloadButton { "Unload" }, folderButton { "Folder..." }, prevButton { "Prev" },
                     nextButton { "Next" }, randomButton { "Random" };
    juce::TextButton slotButtons[SliceSamplerProcessor::numSlots];
    juce::Label fileLabel;

    // zoom + range toolbar
    juce::TextButton zoomOutButton { "-" }, zoomInButton { "+" }, zoomSelButton { "Zoom sel" },
                     rangeSliceButton { "Use slice" }, rangePlayButton { "Play range" },
                     rangeToSliceButton { "To slice" }, rangeToLoopButton { "To loop" },
                     cropButton { "Crop" }, cutButton { "Cut" }, undoButton { "Undo edit" };
    juce::Label rangeTag;

    // slicing tools
    juce::TextButton detectButton { "Detect" }, gridButton { "Slice to grid" },
                     autoBpmButton { "Auto" }, clearButton { "Clear" };
    juce::Label transTag, gridTag, sensLabel, bpmLabel;
    juce::Slider sensSlider, bpmSlider;
    juce::ComboBox divBox;

    // selected slice / key map
    juce::Label sliceTag, sliceInfo, startLabel;
    juce::TextButton learnButton { "Learn key" }, unassignButton { "Unassign" },
                     resetMapButton { "Reset map" }, deleteButton { "Delete slice" };
    juce::Slider startSlider;

    // playback + pitch
    juce::Label playTag, gainLabel, attackLabel, releaseLabel, rootLabel, samplePitchLabel, slicePitchLabel;
    juce::Slider gainSlider, attackSlider, releaseSlider, rootSlider, samplePitchKnob, slicePitchKnob;
    juce::ComboBox playModeBox, triggerBox, monoPolyBox;
    juce::TextButton flipButton { "Show keyboard" };
    juce::TextButton panelButton { "Hide FX" };        // hides / shows the controls + effects block to give the waveform room

    // comb filter + bitcrusher knobs (part of the per slice / per sample effects)
    juce::Label combFreqLabel, combFbLabel, combMixLabel, crushBitsLabel, crushRateLabel, crushMixLabel;
    juce::Slider combFreqKnob, combFbKnob, combMixKnob, crushBitsKnob, crushRateKnob, crushMixKnob;
    juce::ToggleButton loopButton { "Loop" };

    // effects (the controls edit the selected slice, or the whole sample, depending on the FX scope)
    juce::Label fxTag, filterTag, lfoTag, fCutoffLabel, fResLabel, tapeTimeLabel, tapeStartLabel,
                lfoRateLabel, lfoDepthLabel, retrigLabel;
    juce::Slider fCutoffSlider, fResSlider, tapeTimeSlider, tapeStartSlider, lfoRateSlider, lfoDepthSlider;
    juce::ComboBox fxScopeBox, fTypeBox, lfoDestBox, lfoShapeBox, lfoSyncBox, retrigBox;
    juce::TextButton copyFxButton { "Copy to all slices" };
    juce::ToggleButton revSampleButton { "Reverse sample" }, revSliceButton { "Reverse slice" },
                       loopSliceButton { "Loop slice" }, tapeButton { "Tape stop" };

    // grid transport
    juce::TextButton playButton { "Play" };
    juce::Label gridTransTag, stepsLabel, rateLabel, swingLabel, tempoLabel;
    juce::Slider stepsSlider, swingSlider, tempoSlider;
    juce::ComboBox rateBox;
    juce::ToggleButton gridOnButton { "Grid on" };

    // generator
    juce::Label genTag, hitsLabel, rotLabel, varLabel, orderLabel, seedLabel;
    juce::ComboBox algoBox, presetBox, orderBox;
    juce::Slider hitsSlider, rotSlider, varSlider, seedSlider;
    juce::TextButton generateButton { "Generate" }, rerollButton { "Reroll" },
                     clearLoopButton { "Clear multi" }, clearBankButton { "Clear bank" }, bankAllButton { "Bank all" };

    std::unique_ptr<SliderAtt> sensAtt, bpmAtt, gainAtt, attackAtt, releaseAtt, startAtt, rootAtt,
                               samplePitchAtt, stepsAtt, swingAtt, tempoAtt;
    std::unique_ptr<ComboAtt> divAtt, triggerAtt, playModeAtt, rateAtt, monoPolyAtt, fxScopeAtt;
    std::unique_ptr<ButtonAtt> loopAtt, gridOnAtt, revSampleAtt;

    std::unique_ptr<juce::FileChooser> chooser;
    std::atomic<bool> learning { false };
    std::atomic<int> learnedNote { -1 };
    int lastStartVal = 36, lastSlot = -1, rangeSlot = 0;
    bool rangePlaying = false, keyboardShown = false, focusGrabbed = false, middleHidden = false;
    std::vector<juce::Component*> middleParts;         // everything in the controls + effects block
    juce::String lastFileLabel, lastInfo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SliceSamplerEditor)
};
