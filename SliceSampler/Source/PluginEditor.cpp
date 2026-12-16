#include "PluginEditor.h"
#include "Look.h"
#include "RhythmGenerator.h"

using Slice = SliceSamplerProcessor::Slice;
using Cell  = SliceSamplerProcessor::Cell;

//==============================================================================
// MappedKeyboard
//==============================================================================
MappedKeyboard::Tint MappedKeyboard::tintFor (int note) const
{
    if (proc.getNumSlices() == 0) return Tint::none;

    if (proc.isPitchedMode())
        return note == proc.getRootNote() ? Tint::selected : Tint::range;

    const int idx = proc.sliceForNote (note);
    if (idx < 0) return Tint::none;
    return idx == proc.getSelected() ? Tint::selected : Tint::mapped;
}

void MappedKeyboard::drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> area,
                                    bool isDown, bool isOver, juce::Colour line, juce::Colour text)
{
    juce::MidiKeyboardComponent::drawWhiteNote (note, g, area, isDown, isOver, line, text);
    const auto c = look::slot (proc.getActiveSlot());
    switch (tintFor (note))
    {
        case Tint::range:    g.setColour (c.withAlpha (0.14f)); break;
        case Tint::mapped:   g.setColour (c.withAlpha (0.50f)); break;
        case Tint::selected: g.setColour (look::marker.withAlpha (0.80f)); break;
        default: return;
    }
    g.fillRect (area.reduced (1.f));
}

void MappedKeyboard::drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> area,
                                    bool isDown, bool isOver, juce::Colour fill)
{
    juce::MidiKeyboardComponent::drawBlackNote (note, g, area, isDown, isOver, fill);
    const auto c = look::slot (proc.getActiveSlot());
    switch (tintFor (note))
    {
        case Tint::range:    g.setColour (c.withAlpha (0.25f)); break;
        case Tint::mapped:   g.setColour (c.withAlpha (0.65f)); break;
        case Tint::selected: g.setColour (look::marker.withAlpha (0.90f)); break;
        default: return;
    }
    g.fillRect (area.reduced (1.f));
}

//==============================================================================
// Editor
//==============================================================================
SliceSamplerEditor::SliceSamplerEditor (SliceSamplerProcessor& p)
    : juce::AudioProcessorEditor (&p), proc (p), waveform (p), banksView (p, GridView::Mode::banks), loopView (p, GridView::Mode::loop),
      keyboard (p.keyboardState, p)
{
    addAndMakeVisible (waveform);
    addAndMakeVisible (banksView);
    addAndMakeVisible (loopView);
    addAndMakeVisible (keyboard);
    banksView.setPeer (&loopView);                    // bank cells can be dragged down onto the multi lane
    setWantsKeyboardFocus (true);
    keyboard.setAvailableRange (0, 127);
    keyboard.setLowestVisibleKey (0);
    keyboard.setScrollButtonsVisible (false);
    keyboard.setKeyPressBaseOctave (3);
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, look::marker.withAlpha (0.65f));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, juce::Colours::white.withAlpha (0.12f));

    for (auto* b : { &loadButton, &folderButton, &prevButton, &nextButton, &randomButton,
                     &fitButton, &exportButton, &unloadButton, &detectButton, &gridButton,
                     &autoBpmButton, &clearButton, &learnButton, &unassignButton, &resetMapButton,
                     &deleteButton, &playButton, &generateButton, &rerollButton, &clearLoopButton,
                     &clearBankButton, &bankAllButton, &flipButton, &panelButton, &zoomOutButton, &zoomInButton, &zoomSelButton, &rangeSliceButton,
                     &rangePlayButton, &rangeToSliceButton, &rangeToLoopButton, &cropButton, &cutButton,
                     &undoButton, &copyFxButton })
        addAndMakeVisible (b);

    for (auto* c : { &divBox, &playModeBox, &triggerBox, &monoPolyBox, &rateBox, &algoBox, &presetBox,
                     &orderBox, &fxScopeBox, &fTypeBox, &lfoDestBox, &lfoShapeBox, &lfoSyncBox,
                     &retrigBox })
        addAndMakeVisible (c);

    for (auto* t : { &loopButton, &gridOnButton, &revSampleButton, &revSliceButton, &loopSliceButton, &tapeButton })
        addAndMakeVisible (t);

    // ---- sample slots ----
    for (int i = 0; i < SliceSamplerProcessor::numSlots; ++i)
    {
        auto& b = slotButtons[i];
        addAndMakeVisible (b);
        b.setClickingTogglesState (true);
        b.setRadioGroupId (1001);
        b.setColour (juce::TextButton::buttonOnColourId, look::slot (i));
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        b.setColour (juce::TextButton::textColourOffId, look::slot (i).brighter (0.2f));
        b.onClick = [this, i] { if (slotButtons[i].getToggleState()) proc.setActiveSlot (i); };
    }
    slotButtons[0].setToggleState (true, juce::dontSendNotification);

    fileLabel.setColour (juce::Label::textColourId, look::dim);
    addAndMakeVisible (fileLabel);
    sliceInfo.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.85f));
    addAndMakeVisible (sliceInfo);

    setupTag (transTag, "TRANSIENTS");
    setupTag (gridTag, "BEAT GRID");
    setupTag (sliceTag, "SLICE");
    setupTag (playTag, "PLAY");
    setupTag (gridTransTag, "GRID");
    setupTag (genTag, "GENERATE");
    setupTag (rangeTag, "RANGE");
    setupTag (fxTag, "FX");
    setupTag (filterTag, "FILTER");
    setupTag (lfoTag, "LFO");

    learnButton.setClickingTogglesState (true);
    learnButton.setColour (juce::TextButton::buttonOnColourId, look::marker);
    learnButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    playButton.setClickingTogglesState (true);
    playButton.setColour (juce::TextButton::buttonOnColourId, look::accent);
    playButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    playButton.setToggleState (proc.internalRun.load(), juce::dontSendNotification);
    playButton.setButtonText (proc.internalRun.load() ? "Stop" : "Play");
    rangePlayButton.setClickingTogglesState (true);
    rangePlayButton.setColour (juce::TextButton::buttonOnColourId, look::accent);
    rangePlayButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);

    // ---- sliders ----
    setupSlider (sensSlider, sensLabel, "Sensitivity");
    setupSlider (bpmSlider, bpmLabel, "BPM");
    setupSlider (gainSlider, gainLabel, "Gain", " dB");
    setupSlider (attackSlider, attackLabel, "Attack", " ms");
    setupSlider (releaseSlider, releaseLabel, "Release", " ms");
    setupSlider (startSlider, startLabel, "Map start");
    setupSlider (rootSlider, rootLabel, "Root note");
    setupSlider (stepsSlider, stepsLabel, "Steps");
    setupSlider (swingSlider, swingLabel, "Swing");
    setupSlider (tempoSlider, tempoLabel, "Tempo", " bpm");
    setupSlider (hitsSlider, hitsLabel, "Hits");
    setupSlider (rotSlider, rotLabel, "Rotate");
    setupSlider (varSlider, varLabel, "Variation");
    setupSlider (seedSlider, seedLabel, "Seed");
    setupSlider (fCutoffSlider, fCutoffLabel, "Cutoff", " Hz");
    setupSlider (fResSlider, fResLabel, "Res");
    setupSlider (tapeTimeSlider, tapeTimeLabel, "Time", " ms");
    setupSlider (tapeStartSlider, tapeStartLabel, "Start");
    setupSlider (lfoRateSlider, lfoRateLabel, "Rate", " Hz");
    setupSlider (lfoDepthSlider, lfoDepthLabel, "Depth");
    setupKnob (samplePitchKnob, samplePitchLabel, "PITCH");
    setupKnob (slicePitchKnob, slicePitchLabel, "SLICE PITCH");
    setupFxKnob (combFreqKnob, combFreqLabel, "COMB FREQ");
    setupFxKnob (combFbKnob, combFbLabel, "COMB FB");
    setupFxKnob (combMixKnob, combMixLabel, "COMB MIX");
    setupFxKnob (crushBitsKnob, crushBitsLabel, "CRUSH BITS");
    setupFxKnob (crushRateKnob, crushRateLabel, "CRUSH RATE");
    setupFxKnob (crushMixKnob, crushMixLabel, "CRUSH MIX");

    auto percent = [] (double v) { return juce::String ((int) std::lround (v * 100.0)) + " %"; };
    combFreqKnob.setRange (40.0, 2000.0, 1.0);
    combFreqKnob.setSkewFactorFromMidPoint (300.0);
    combFreqKnob.setTextValueSuffix (" Hz");
    combFreqKnob.setDoubleClickReturnValue (true, 220.0);
    combFbKnob.setRange (0.0, 0.95, 0.01);
    combFbKnob.textFromValueFunction = percent;
    combFbKnob.setDoubleClickReturnValue (true, 0.6);
    combMixKnob.setRange (0.0, 1.0, 0.01);
    combMixKnob.textFromValueFunction = percent;
    combMixKnob.setDoubleClickReturnValue (true, 0.0);
    crushBitsKnob.setRange (2.0, 16.0, 0.1);
    crushBitsKnob.textFromValueFunction = [] (double v) { return v >= 15.95 ? juce::String ("off") : juce::String (v, 1) + " bit"; };
    crushBitsKnob.setDoubleClickReturnValue (true, 16.0);
    crushRateKnob.setRange (1.0, 40.0, 0.1);
    crushRateKnob.textFromValueFunction = [] (double v) { return v <= 1.05 ? juce::String ("off") : "/ " + juce::String (v, 1); };
    crushRateKnob.setDoubleClickReturnValue (true, 1.0);
    crushMixKnob.setRange (0.0, 1.0, 0.01);
    crushMixKnob.textFromValueFunction = percent;
    crushMixKnob.setDoubleClickReturnValue (true, 1.0);

    setupLabel (retrigLabel, "Retrig");
    retrigLabel.setJustificationType (juce::Justification::centredRight);
    setupLabel (orderLabel, "Order");

    for (auto* s : { &startSlider, &rootSlider })
    {
        s->setNumDecimalPlacesToDisplay (0);
        s->textFromValueFunction = [] (double v) { return look::noteName ((int) v); };
    }
    swingSlider.textFromValueFunction = [] (double v) { return juce::String ((int) std::lround (v * 100.0)) + " %"; };

    hitsSlider.setRange (1, 32, 1);      hitsSlider.setValue (5, juce::dontSendNotification);
    rotSlider.setRange (0, 31, 1);       rotSlider.setValue (0, juce::dontSendNotification);
    varSlider.setRange (0.0, 1.0, 0.01); varSlider.setValue (0.0, juce::dontSendNotification);
    seedSlider.setRange (0, 9999, 1);    seedSlider.setValue (1, juce::dontSendNotification);

    // effect controls (not host parameters: they edit the selected slice or the sample, see syncFxControls)
    fCutoffSlider.setRange (20.0, 20000.0, 1.0);
    fCutoffSlider.setSkewFactorFromMidPoint (1000.0);
    fResSlider.setRange (0.0, 1.0, 0.001);
    tapeTimeSlider.setRange (50.0, 4000.0, 1.0);
    tapeTimeSlider.setSkewFactorFromMidPoint (600.0);
    tapeStartSlider.setRange (0.0, 0.95, 0.01);
    tapeStartSlider.textFromValueFunction = [] (double v) { return juce::String ((int) std::lround (v * 100.0)) + " %"; };
    lfoRateSlider.setRange (0.05, 20.0, 0.01);
    lfoRateSlider.setSkewFactorFromMidPoint (2.0);
    lfoDepthSlider.setRange (0.0, 1.0, 0.001);

    // ---- combos ----
    setupLabel (orderLabel, "Order");
    divBox.addItemList ({ "1 bar", "1/2 note", "1/4 (beat)", "1/8", "1/16" }, 1);
    triggerBox.addItemList ({ "One-shot", "Gate" }, 1);
    playModeBox.addItemList ({ "Chop", "Pitched" }, 1);
    monoPolyBox.addItemList ({ "Mono", "Poly" }, 1);
    rateBox.addItemList ({ "1/4", "1/8", "1/16", "1/32" }, 1);
    fxScopeBox.addItemList ({ "Per slice", "Per sample" }, 1);
    fTypeBox.addItemList ({ "Off", "Low-pass", "High-pass", "Band-pass" }, 1);
    lfoDestBox.addItemList ({ "Off", "Filter", "Pitch", "Amp", "Pan" }, 1);
    lfoShapeBox.addItemList ({ "Sine", "Triangle", "Square", "Saw", "Random" }, 1);
    lfoSyncBox.addItemList ({ "Free", "1 bar", "1/2", "1/4", "1/8", "1/16" }, 1);
    retrigBox.addItemList ({ "Off", "1/4", "1/8", "1/16", "1/32" }, 1);
    algoBox.addItemList ({ "Euclidean", "Pattern library", "Cellular automaton",
                           "Probability (metric)", "Number sequences" }, 1);
    orderBox.addItemList ({ "In order", "Reverse", "Ping-pong", "Random", "Random walk",
                            "Stutter", "Original position" }, 1);
    algoBox.setSelectedItemIndex (0, juce::dontSendNotification);
    orderBox.setSelectedItemIndex (0, juce::dontSendNotification);
    refreshPresets();

    // ---- parameter attachments ----
    sensAtt     = std::make_unique<SliderAtt> (proc.apvts, "sensitivity", sensSlider);
    bpmAtt      = std::make_unique<SliderAtt> (proc.apvts, "bpm", bpmSlider);
    gainAtt     = std::make_unique<SliderAtt> (proc.apvts, "gain", gainSlider);
    attackAtt   = std::make_unique<SliderAtt> (proc.apvts, "attack", attackSlider);
    releaseAtt  = std::make_unique<SliderAtt> (proc.apvts, "release", releaseSlider);
    startAtt    = std::make_unique<SliderAtt> (proc.apvts, "startNote", startSlider);
    rootAtt     = std::make_unique<SliderAtt> (proc.apvts, "rootNote", rootSlider);
    stepsAtt    = std::make_unique<SliderAtt> (proc.apvts, "steps", stepsSlider);
    swingAtt    = std::make_unique<SliderAtt> (proc.apvts, "swing", swingSlider);
    tempoAtt    = std::make_unique<SliderAtt> (proc.apvts, "seqTempo", tempoSlider);
    divAtt      = std::make_unique<ComboAtt>  (proc.apvts, "division", divBox);
    triggerAtt  = std::make_unique<ComboAtt>  (proc.apvts, "mode", triggerBox);
    playModeAtt = std::make_unique<ComboAtt>  (proc.apvts, "playMode", playModeBox);
    rateAtt     = std::make_unique<ComboAtt>  (proc.apvts, "rate", rateBox);
    loopAtt     = std::make_unique<ButtonAtt> (proc.apvts, "loop", loopButton);
    gridOnAtt   = std::make_unique<ButtonAtt> (proc.apvts, "gridOn", gridOnButton);
    monoPolyAtt = std::make_unique<ComboAtt>  (proc.apvts, "poly", monoPolyBox);          // one switch: mono = one slice at a time
    bindSlotParams();                                  // pitch, reverse, mono/poly + FX scope follow the active sample

    lastStartVal = (int) startSlider.getValue();

    // ---- callbacks ----
    sensSlider.onValueChange = [this]
    {
        if (sensSlider.isMouseButtonDown() && proc.getSample().getNumSamples() > 0)
            proc.sliceByTransients();
    };
    startSlider.onDragStart = [this] { lastStartVal = (int) startSlider.getValue(); };
    startSlider.onValueChange = [this]
    {
        if (! startSlider.isMouseButtonDown()) return;
        const int v = (int) startSlider.getValue();
        proc.shiftKeys (v - lastStartVal);
        lastStartVal = v;
    };
    slicePitchKnob.onValueChange = [this]
    {
        proc.setSlicePitch (proc.getSelected(), (float) slicePitchKnob.getValue());
    };

    // effects: every control changes one field of the current target (selected slice or sample)
    fTypeBox.onChange      = [this] { const int v = fTypeBox.getSelectedItemIndex();    editFx ([v] (Fx& f) { f.filterType = v; }); };
    fCutoffSlider.onValueChange = [this] { const float v = (float) fCutoffSlider.getValue(); editFx ([v] (Fx& f) { f.cutoff = v; }); };
    fResSlider.onValueChange    = [this] { const float v = (float) fResSlider.getValue();    editFx ([v] (Fx& f) { f.res = v; }); };
    lfoDestBox.onChange    = [this] { const int v = lfoDestBox.getSelectedItemIndex();  editFx ([v] (Fx& f) { f.lfoDest = v; }); };
    lfoShapeBox.onChange   = [this] { const int v = lfoShapeBox.getSelectedItemIndex(); editFx ([v] (Fx& f) { f.lfoShape = v; }); };
    lfoSyncBox.onChange    = [this] { const int v = lfoSyncBox.getSelectedItemIndex();  editFx ([v] (Fx& f) { f.lfoSync = v; }); };
    lfoRateSlider.onValueChange  = [this] { const float v = (float) lfoRateSlider.getValue();  editFx ([v] (Fx& f) { f.lfoRate = v; }); };
    lfoDepthSlider.onValueChange = [this] { const float v = (float) lfoDepthSlider.getValue(); editFx ([v] (Fx& f) { f.lfoDepth = v; }); };
    retrigBox.onChange     = [this] { const int v = retrigBox.getSelectedItemIndex();   editFx ([v] (Fx& f) { f.retrig = v; }); };
    tapeButton.onClick     = [this] { const bool v = tapeButton.getToggleState();       editFx ([v] (Fx& f) { f.tapeStop = v; }); };
    tapeTimeSlider.onValueChange  = [this] { const float v = (float) tapeTimeSlider.getValue();  editFx ([v] (Fx& f) { f.tapeTime = v; }); };
    tapeStartSlider.onValueChange = [this] { const float v = (float) tapeStartSlider.getValue(); editFx ([v] (Fx& f) { f.tapeStart = v; }); };
    copyFxButton.onClick   = [this] { proc.copyFxToAllSlices(); };
    combFreqKnob.onValueChange  = [this] { const float v = (float) combFreqKnob.getValue();  editFx ([v] (Fx& f) { f.combFreq = v; }); };
    combFbKnob.onValueChange    = [this] { const float v = (float) combFbKnob.getValue();    editFx ([v] (Fx& f) { f.combFb = v; }); };
    combMixKnob.onValueChange   = [this] { const float v = (float) combMixKnob.getValue();   editFx ([v] (Fx& f) { f.combMix = v; }); };
    crushBitsKnob.onValueChange = [this] { const float v = (float) crushBitsKnob.getValue(); editFx ([v] (Fx& f) { f.crushBits = v; }); };
    crushRateKnob.onValueChange = [this] { const float v = (float) crushRateKnob.getValue(); editFx ([v] (Fx& f) { f.crushRate = v; }); };
    crushMixKnob.onValueChange  = [this] { const float v = (float) crushMixKnob.getValue();  editFx ([v] (Fx& f) { f.crushMix = v; }); };
    flipButton.onClick = [this] { showKeyboard (! keyboardShown); };
    panelButton.onClick = [this] { middleHidden = ! middleHidden; resized(); };

    zoomOutButton.onClick      = [this] { waveform.zoomBy (2.0); };
    zoomInButton.onClick       = [this] { waveform.zoomBy (0.5); };
    zoomSelButton.onClick      = [this] { waveform.zoomToSelection(); };
    rangeSliceButton.onClick   = [this] { waveform.rangeFromSelectedSlice(); };
    rangePlayButton.onClick    = [this] { setRangePlaying (rangePlayButton.getToggleState()); };
    rangeToSliceButton.onClick = [this] { rangeToNewSlice (false); };
    rangeToLoopButton.onClick  = [this] { rangeToNewSlice (true); };
    cropButton.onClick         = [this] { cropOrCut (true); };
    cutButton.onClick          = [this] { cropOrCut (false); };
    undoButton.onClick         = [this] { setRangePlaying (false); proc.undoEdit(); waveform.clearRange(); };
    revSliceButton.onClick     = [this] { proc.setSliceReverse (proc.getSelected(), revSliceButton.getToggleState()); };
    loopSliceButton.onClick    = [this] { proc.setSliceLoop (proc.getSelected(), loopSliceButton.getToggleState()); };

    waveform.onFileDropped = [this] (const juce::File& f) { loadFile (f); };
    loadButton.onClick     = [this] { chooseAndLoad(); };
    folderButton.onClick   = [this] { chooseSampleFolder(); };
    prevButton.onClick     = [this] { withSampleFolder ([this] { stepSample (-1); }); };
    nextButton.onClick     = [this] { withSampleFolder ([this] { stepSample (1); }); };
    randomButton.onClick   = [this] { withSampleFolder ([this] { randomSamples(); }); };
    exportButton.onClick   = [this] { chooseAndExport(); };
    unloadButton.onClick   = [this] { proc.unloadSlot (proc.getActiveSlot()); };
    fitButton.onClick      = [this] { waveform.zoomFit(); };
    detectButton.onClick   = [this] { proc.sliceByTransients(); };
    gridButton.onClick     = [this] { proc.sliceByGrid(); };
    clearButton.onClick    = [this] { proc.setSlicesFromPoints ({}); };
    autoBpmButton.onClick  = [this] { proc.guessBpmFromLength(); };
    deleteButton.onClick   = [this] { waveform.deleteSelected(); };
    resetMapButton.onClick = [this] { proc.resetKeys(); };
    unassignButton.onClick = [this] { proc.unassignKey (proc.getSelected()); };
    learnButton.onClick    = [this] { learnedNote = -1; learning = learnButton.getToggleState(); };

    playButton.onClick = [this]
    {
        proc.internalRun = playButton.getToggleState();
        playButton.setButtonText (playButton.getToggleState() ? "Stop" : "Play");
    };

    algoBox.onChange        = [this] { refreshPresets(); };
    generateButton.onClick  = [this] { generate(); };
    rerollButton.onClick    = [this]
    {
        seedSlider.setValue (juce::Random::getSystemRandom().nextInt (10000));
        generate();
    };
    clearLoopButton.onClick = [this] { clearLoop(); };
    clearBankButton.onClick = [this] { clearBank(); };
    bankAllButton.onClick   = [this] { bankAll(); };

    proc.keyboardState.addListener (this);

    // buttons never steal keyboard focus, so the arrow keys keep working after you click them
    for (auto* c : getChildren())
        if (auto* b = dynamic_cast<juce::Button*> (c))
            b->setMouseClickGrabsKeyboardFocus (false);

    middleParts = {
        &gainLabel, &gainSlider, &attackLabel, &attackSlider, &releaseLabel, &releaseSlider,
        &playTag, &playModeBox, &rootLabel, &rootSlider, &loopButton, &triggerBox, &monoPolyBox,
        &fxTag, &fxScopeBox, &copyFxButton, &revSampleButton, &revSliceButton, &loopSliceButton,
        &filterTag, &fTypeBox, &fCutoffLabel, &fCutoffSlider, &fResLabel, &fResSlider,
        &tapeButton, &tapeTimeLabel, &tapeTimeSlider, &tapeStartLabel, &tapeStartSlider,
        &lfoTag, &lfoDestBox, &lfoShapeBox, &lfoRateLabel, &lfoRateSlider, &lfoSyncBox,
        &lfoDepthLabel, &lfoDepthSlider, &retrigLabel, &retrigBox,
        &samplePitchLabel, &samplePitchKnob, &slicePitchLabel, &slicePitchKnob,
        &combFreqLabel, &combFreqKnob, &combFbLabel, &combFbKnob, &combMixLabel, &combMixKnob,
        &crushBitsLabel, &crushBitsKnob, &crushRateLabel, &crushRateKnob, &crushMixLabel, &crushMixKnob };

    showKeyboard (false);                              // the multi lane is shown by default

    setResizable (true, true);
    {
        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const auto area = display != nullptr ? display->userArea : juce::Rectangle<int> (0, 0, 1920, 1080);
        setResizeLimits (1260, 560, 1900, 1500);
        setSize (juce::jlimit (1260, 1500, area.getWidth() - 30),
                 juce::jlimit (560, 960, area.getHeight() - 90));    // always fits on the screen it opens on
    }
    startTimerHz (20);
}

SliceSamplerEditor::~SliceSamplerEditor()
{
    setRangePlaying (false);
    proc.keyboardState.removeListener (this);
}

//==============================================================================
void SliceSamplerEditor::setupSlider (juce::Slider& s, juce::Label& l, const juce::String& text, const juce::String& suffix)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 54, 20);
    s.setTextValueSuffix (suffix);
    s.setColour (juce::Slider::trackColourId, look::accent);
    s.setColour (juce::Slider::thumbColourId, look::accent.brighter (0.3f));
    setupLabel (l, text);
    l.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (s);
}

void SliceSamplerEditor::setupKnob (juce::Slider& s, juce::Label& l, const juce::String& text)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    s.setRange (-24.0, 24.0, 0.01);
    s.setDoubleClickReturnValue (true, 0.0);
    s.setTextValueSuffix (" st");
    s.setColour (juce::Slider::rotarySliderFillColourId, look::marker);
    s.setColour (juce::Slider::thumbColourId, juce::Colours::white);
    setupLabel (l, text);
    l.setJustificationType (juce::Justification::centred);
    l.setFont (juce::Font (11.f, juce::Font::bold));
    addAndMakeVisible (s);
}

void SliceSamplerEditor::setupLabel (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, look::dim);
    addAndMakeVisible (l);
}

void SliceSamplerEditor::setupTag (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, look::marker);
    l.setFont (juce::Font (13.f, juce::Font::bold));
    addAndMakeVisible (l);
}

// Pitch, reverse, mono/poly and FX scope are stored per sample, so they re-attach whenever the active sample changes.
void SliceSamplerEditor::bindSlotParams()
{
    const int slot = proc.getActiveSlot();
    const auto id = juce::String (slot);

    samplePitchAtt.reset();
    samplePitchAtt = std::make_unique<SliderAtt> (proc.apvts, "pitch" + id, samplePitchKnob);
    revSampleAtt.reset();
    revSampleAtt = std::make_unique<ButtonAtt> (proc.apvts, "reverse" + id, revSampleButton);
    fxScopeAtt.reset();
    fxScopeAtt = std::make_unique<ComboAtt> (proc.apvts, "fxScope" + id, fxScopeBox);

    samplePitchLabel.setText ("PITCH (" + look::slotLetter (slot) + ")", juce::dontSendNotification);
    samplePitchKnob.setColour (juce::Slider::rotarySliderFillColourId, look::slot (slot));
    revSampleButton.setButtonText ("Reverse sample " + look::slotLetter (slot));
}

void SliceSamplerEditor::paint (juce::Graphics& g) { g.fillAll (look::bg); }

void SliceSamplerEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int w, int gap = 6)
    {
        c.setBounds (row.removeFromLeft (w));
        row.removeFromLeft (gap);
    };

    // ---- row 1: sample folder buttons | the three sample platters | unload + export
    auto top = r.removeFromTop (28);
    place (top, loadButton, 70, 4);
    place (top, folderButton, 84, 8);
    place (top, prevButton, 52, 2);
    place (top, nextButton, 52, 8);
    place (top, randomButton, 76, 16);
    exportButton.setBounds (top.removeFromRight (130));
    top.removeFromRight (8);
    unloadButton.setBounds (top.removeFromRight (80));
    top.removeFromRight (16);
    const int sw = (top.getWidth() - (SliceSamplerProcessor::numSlots - 1) * 6) / SliceSamplerProcessor::numSlots;
    for (int i = 0; i < SliceSamplerProcessor::numSlots; ++i)
        place (top, slotButtons[i], sw);
    r.removeFromTop (4);

    // ---- slicing tools
    auto row = r.removeFromTop (28);
    place (row, transTag, 92, 0);
    place (row, sensLabel, 70, 0);
    place (row, sensSlider, 140, 4);
    place (row, detectButton, 60, 16);
    place (row, gridTag, 72, 0);
    place (row, bpmLabel, 34, 0);
    place (row, bpmSlider, 140, 4);
    place (row, autoBpmButton, 44, 4);
    place (row, divBox, 96, 4);
    place (row, gridButton, 96, 10);
    place (row, clearButton, 56);
    r.removeFromTop (4);

    // ---- selected-slice tools
    row = r.removeFromTop (28);
    place (row, sliceTag, 52, 0);
    place (row, sliceInfo, 290, 8);
    place (row, learnButton, 84);
    place (row, unassignButton, 76);
    place (row, resetMapButton, 80);
    place (row, deleteButton, 90, 16);
    place (row, startLabel, 70, 0);
    place (row, startSlider, 150);
    r.removeFromTop (4);

    // ---- zoom + range, then the sample info and the FX show / hide button on the right
    row = r.removeFromTop (28);
    panelButton.setBounds (row.removeFromRight (110));
    row.removeFromRight (10);
    place (row, zoomOutButton, 30, 2);
    place (row, zoomInButton, 30, 2);
    place (row, fitButton, 44, 2);
    place (row, zoomSelButton, 76, 16);
    place (row, rangeTag, 56, 0);
    place (row, rangeSliceButton, 80);
    place (row, rangePlayButton, 90);
    place (row, rangeToSliceButton, 76);
    place (row, rangeToLoopButton, 76);
    place (row, cropButton, 54);
    place (row, cutButton, 54, 16);
    place (row, undoButton, 90, 16);
    fileLabel.setBounds (row);
    r.removeFromTop (4);

    // ---- bottom up ----
    // bottom panel: the multi lane - or, flipped, the keyboard (they share the same space)
    auto bottomPanel = r.removeFromBottom (GridView::loopPanelHeight);
    loopView.setBounds (bottomPanel);
    keyboard.setBounds (bottomPanel);
    keyboard.setKeyWidth ((float) keyboard.getWidth() / 75.f);
    r.removeFromBottom (6);

    auto gen2 = r.removeFromBottom (28);
    r.removeFromBottom (4);
    auto gen1 = r.removeFromBottom (28);
    r.removeFromBottom (4);
    auto transport = r.removeFromBottom (28);
    r.removeFromBottom (6);

    banksView.setBounds (r.removeFromBottom (GridView::bankPanelHeight));
    r.removeFromBottom (6);

    // The controls + effects block. It is hidden when you ask (the FX button) or when the window is too short to
    // keep the waveform at least 120px tall - so the waveform and the lanes are always on screen together.
    constexpr int middleH = 156;
    const bool showMiddle = ! middleHidden && (r.getHeight() - middleH - 8 >= 120);
    for (auto* c : middleParts) c->setVisible (showMiddle);
    panelButton.setButtonText (showMiddle ? "Hide FX" : "Show FX");

    // generator
    place (gen2, orderLabel, 40, 0);
    place (gen2, orderBox, 130, 10);
    place (gen2, seedLabel, 36, 0);
    place (gen2, seedSlider, 110, 4);
    place (gen2, rerollButton, 56, 10);
    place (gen2, generateButton, 80);
    place (gen2, clearLoopButton, 90);
    place (gen2, clearBankButton, 84, 16);
    place (gen2, bankAllButton, 80);

    place (gen1, genTag, 74, 0);
    place (gen1, algoBox, 140, 6);
    place (gen1, presetBox, 150, 10);
    place (gen1, hitsLabel, 74, 0);
    place (gen1, hitsSlider, 130, 6);
    place (gen1, rotLabel, 54, 0);
    place (gen1, rotSlider, 110, 6);
    place (gen1, varLabel, 66, 0);
    place (gen1, varSlider, 110);

    // multi lane transport + the flip button
    flipButton.setBounds (transport.removeFromRight (130));
    place (transport, gridTransTag, 44, 0);
    place (transport, playButton, 66, 10);
    place (transport, stepsLabel, 44, 0);
    place (transport, stepsSlider, 130, 10);
    place (transport, rateLabel, 40, 0);
    place (transport, rateBox, 70, 10);
    place (transport, swingLabel, 46, 0);
    place (transport, swingSlider, 110, 10);
    place (transport, tempoLabel, 50, 0);
    place (transport, tempoSlider, 130, 10);
    place (transport, gridOnButton, 90);

    if (showMiddle)
    {
        auto middle = r.removeFromBottom (middleH);
        r.removeFromBottom (8);

        // knobs on the right: pitch (column 1), comb filter (top) and bitcrusher (bottom)
        auto knobArea = middle.removeFromRight (340);
        middle.removeFromRight (16);
        const int kw = 85, kh = 78;
        auto knob = [&] (int col, int rowIdx, juce::Label& l, juce::Slider& s)
        {
            juce::Rectangle<int> c (knobArea.getX() + col * kw, knobArea.getY() + rowIdx * kh, kw, kh);
            l.setBounds (c.removeFromTop (14));
            s.setBounds (c);
        };
        knob (0, 0, samplePitchLabel, samplePitchKnob);
        knob (0, 1, slicePitchLabel,  slicePitchKnob);
        knob (1, 0, combFreqLabel,    combFreqKnob);
        knob (2, 0, combFbLabel,      combFbKnob);
        knob (3, 0, combMixLabel,     combMixKnob);
        knob (1, 1, crushBitsLabel,   crushBitsKnob);
        knob (2, 1, crushRateLabel,   crushRateKnob);
        knob (3, 1, crushMixLabel,    crushMixKnob);

        // left: playback, FX scope + toggles, filter + tape stop, LFO + retrigger
        auto ctl = middle.removeFromTop (28);       middle.removeFromTop (4);
        auto play = middle.removeFromTop (28);      middle.removeFromTop (4);
        auto fxRow = middle.removeFromTop (28);     middle.removeFromTop (4);
        auto filterRow = middle.removeFromTop (28); middle.removeFromTop (4);
        auto lfoRow = middle.removeFromTop (28);

        place (ctl, gainLabel, 36, 0);
        place (ctl, gainSlider, 130, 10);
        place (ctl, attackLabel, 46, 0);
        place (ctl, attackSlider, 130, 10);
        place (ctl, releaseLabel, 56, 0);
        place (ctl, releaseSlider, 130);

        place (play, playTag, 44, 0);
        place (play, playModeBox, 90, 14);
        place (play, rootLabel, 74, 0);
        place (play, rootSlider, 150, 14);
        place (play, loopButton, 70, 14);
        place (play, triggerBox, 90, 6);
        place (play, monoPolyBox, 80);

        place (fxRow, fxTag, 30, 0);
        place (fxRow, fxScopeBox, 100, 6);
        place (fxRow, copyFxButton, 130, 16);
        place (fxRow, revSampleButton, 130);
        place (fxRow, revSliceButton, 116);
        place (fxRow, loopSliceButton, 104);

        place (filterRow, filterTag, 52, 0);
        place (filterRow, fTypeBox, 100, 6);
        place (filterRow, fCutoffLabel, 46, 0);
        place (filterRow, fCutoffSlider, 120, 8);
        place (filterRow, fResLabel, 28, 0);
        place (filterRow, fResSlider, 90, 12);
        place (filterRow, tapeButton, 90, 6);
        place (filterRow, tapeTimeLabel, 34, 0);
        place (filterRow, tapeTimeSlider, 100, 4);
        place (filterRow, tapeStartLabel, 36, 0);
        place (filterRow, tapeStartSlider, 90);

        place (lfoRow, lfoTag, 40, 0);
        place (lfoRow, lfoDestBox, 90, 6);
        place (lfoRow, lfoShapeBox, 86, 6);
        place (lfoRow, lfoRateLabel, 36, 0);
        place (lfoRow, lfoRateSlider, 120, 6);
        place (lfoRow, lfoSyncBox, 80, 10);
        place (lfoRow, lfoDepthLabel, 46, 0);
        place (lfoRow, lfoDepthSlider, 110, 14);
        place (lfoRow, retrigLabel, 50, 0);
        place (lfoRow, retrigBox, 76);
    }

    waveform.setBounds (r);
}

//==============================================================================
// Learn + generator
//==============================================================================
void SliceSamplerEditor::handleNoteOn (juce::MidiKeyboardState*, int, int note, float)
{
    // May run on the audio thread (hardware MIDI) or the message thread (on-screen keys).
    if (learning.load()) learnedNote = note;
}

void SliceSamplerEditor::finishLearn (int note)
{
    if (proc.isPitchedMode())
    {
        if (auto* p = proc.apvts.getParameter ("rootNote"))
            p->setValueNotifyingHost (p->convertTo0to1 ((float) note));
    }
    else
    {
        proc.assignKey (proc.getSelected(), note);
    }
    learning = false;
    learnButton.setToggleState (false, juce::dontSendNotification);
}

void SliceSamplerEditor::refreshPresets()
{
    const auto alg = (rhythm::Algorithm) juce::jmax (0, algoBox.getSelectedItemIndex());
    const auto names = rhythm::presetNames (alg);

    presetBox.clear (juce::dontSendNotification);
    if (names.empty())
    {
        presetBox.addItem ("-", 1);
        presetBox.setEnabled (false);
    }
    else
    {
        int id = 1;
        for (auto& n : names) presetBox.addItem (juce::String (n), id++);
        presetBox.setEnabled (true);
    }
    presetBox.setSelectedItemIndex (0, juce::dontSendNotification);

    hitsLabel.setText (alg == rhythm::Algorithm::Cellular ? "Generations"
                       : alg == rhythm::Algorithm::Library ? "(unused)" : "Hits", juce::dontSendNotification);
    hitsSlider.setEnabled (alg != rhythm::Algorithm::Library);
}

// The LOOP lane is filled from the BANKS - the slices you picked in rows A, B and C. The banks themselves are
// never touched, so your picks survive every Generate.
void SliceSamplerEditor::generate()
{
    using namespace rhythm;
    constexpr int numSlots = SliceSamplerProcessor::numSlots, loop = SliceSamplerProcessor::outLane;

    auto g = proc.getGrid();

    // the pool: every slice sitting in a bank - bank A first, then B, then C, each left to right
    std::vector<PoolItem> pool;
    std::vector<int> sliceIds;
    for (int slot = 0; slot < numSlots; ++slot)
    {
        if (! proc.isSlotLoaded (slot)) continue;
        const auto slices = proc.getSlices (slot);
        const double len = (double) juce::jmax (1, proc.getSample (slot).getNumSamples());

        for (int step = 0; step < SliceSamplerProcessor::maxSteps; ++step)
        {
            const auto& c = g[(size_t) slot][(size_t) step];
            if (! c.filled()) continue;
            for (size_t i = 0; i < slices.size(); ++i)
                if (slices[i].id == c.sliceId)
                {
                    pool.push_back ({ slot, (int) i, (double) slices[i].start / len });
                    sliceIds.push_back (c.sliceId);
                    break;
                }
        }
    }

    if (pool.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "The banks are empty",
            "Pick the slices you want to use first: select a slice in the waveform, then click a cell in that "
            "sample's bank row (A, B or C) - or press \"Bank all\" to put every slice of the active sample in its bank.");
        return;
    }

    const int steps = proc.getNumSteps();
    Params p;
    p.steps = steps;
    p.hits = (int) hitsSlider.getValue();
    p.rotation = (int) rotSlider.getValue();
    p.variation = (float) varSlider.getValue();
    p.seed = (unsigned) seedSlider.getValue();
    p.preset = juce::jmax (0, presetBox.getSelectedItemIndex());

    const auto alg = (Algorithm) juce::jmax (0, algoBox.getSelectedItemIndex());
    const auto ord = (Order) juce::jmax (0, orderBox.getSelectedItemIndex());

    const auto L = generateLane (alg, p, 0, false);
    std::vector<int> hitSteps;
    for (int s = 0; s < steps; ++s) if (L.hit[(size_t) s]) hitSteps.push_back (s);

    const auto picks = pickPool (ord, hitSteps, pool, steps, p.seed);

    for (auto& c : g[(size_t) loop]) c = Cell();
    for (size_t k = 0; k < hitSteps.size(); ++k)
    {
        if (picks[k] < 0) continue;
        Cell c;
        c.slot = pool[(size_t) picks[k]].slot;
        c.sliceId = sliceIds[(size_t) picks[k]];
        c.vel = L.vel[(size_t) hitSteps[k]];
        g[(size_t) loop][(size_t) hitSteps[k]] = c;
    }
    proc.setGrid (g);
}

void SliceSamplerEditor::clearLoop()
{
    auto g = proc.getGrid();
    for (auto& c : g[(size_t) SliceSamplerProcessor::outLane]) c = Cell();
    proc.setGrid (g);
}

void SliceSamplerEditor::clearBank()
{
    auto g = proc.getGrid();
    for (auto& c : g[(size_t) proc.getActiveSlot()]) c = Cell();
    proc.setGrid (g);
}

// Every slice of the active sample goes into its bank (the first 32; a bank has 32 cells).
void SliceSamplerEditor::bankAll()
{
    const int slot = proc.getActiveSlot();
    if (! proc.isSlotLoaded (slot)) return;

    const auto slices = proc.getSlices (slot);
    auto g = proc.getGrid();
    for (int step = 0; step < SliceSamplerProcessor::maxSteps; ++step)
    {
        Cell c;
        if (step < (int) slices.size()) { c.slot = slot; c.sliceId = slices[(size_t) step].id; }
        g[(size_t) slot][(size_t) step] = c;
    }
    proc.setGrid (g);
}

//==============================================================================
// Effects: the controls always show / edit the current target
//==============================================================================
void SliceSamplerEditor::editFx (const std::function<void (Fx&)>& change)
{
    auto fx = proc.getFx();
    change (fx);
    proc.setFx (fx);
}

void SliceSamplerEditor::syncFxControls()
{
    const int active = proc.getActiveSlot();
    const bool perSlice = proc.isFxPerSlice();
    const int sel = proc.getSelected();
    const bool haveTarget = proc.isSlotLoaded (active) && (! perSlice || (sel >= 0 && sel < proc.getNumSlices()));
    const Fx fx = proc.getFx();

    for (auto* c : { &fTypeBox, &lfoDestBox, &lfoShapeBox, &lfoSyncBox, &retrigBox })
        c->setEnabled (haveTarget);
    for (auto* s : { &fCutoffSlider, &fResSlider, &tapeTimeSlider, &tapeStartSlider, &lfoRateSlider, &lfoDepthSlider })
        s->setEnabled (haveTarget);
    tapeButton.setEnabled (haveTarget);
    for (auto* k : { &combFreqKnob, &combFbKnob, &combMixKnob, &crushBitsKnob, &crushRateKnob, &crushMixKnob })
        k->setEnabled (haveTarget);
    copyFxButton.setEnabled (haveTarget && perSlice);

    auto setCombo = [] (juce::ComboBox& c, int index)
    {
        if (c.getSelectedItemIndex() != index) c.setSelectedItemIndex (index, juce::dontSendNotification);
    };
    auto setSlider = [] (juce::Slider& s, double value)
    {
        if (! s.isMouseButtonDown() && ! s.hasKeyboardFocus (true) && std::abs (s.getValue() - value) > 1.0e-6)
            s.setValue (value, juce::dontSendNotification);
    };

    setCombo (fTypeBox, fx.filterType);
    setCombo (lfoDestBox, fx.lfoDest);
    setCombo (lfoShapeBox, fx.lfoShape);
    setCombo (lfoSyncBox, fx.lfoSync);
    setCombo (retrigBox, fx.retrig);
    setSlider (fCutoffSlider, fx.cutoff);
    setSlider (fResSlider, fx.res);
    setSlider (tapeTimeSlider, fx.tapeTime);
    setSlider (tapeStartSlider, fx.tapeStart);
    setSlider (lfoRateSlider, fx.lfoRate);
    setSlider (lfoDepthSlider, fx.lfoDepth);
    setSlider (combFreqKnob, fx.combFreq);
    setSlider (combFbKnob, fx.combFb);
    setSlider (combMixKnob, fx.combMix);
    setSlider (crushBitsKnob, fx.crushBits);
    setSlider (crushRateKnob, fx.crushRate);
    setSlider (crushMixKnob, fx.crushMix);
    tapeButton.setToggleState (fx.tapeStop, juce::dontSendNotification);
}

//==============================================================================
// Timer / info
//==============================================================================
void SliceSamplerEditor::updateInfoLabel()
{
    juce::String text = "No slice selected";
    const auto sl = proc.getSlices();
    const int sel = proc.getSelected();

    if (sel >= 0 && sel < (int) sl.size())
    {
        const auto& s = sl[(size_t) sel];
        const double secs = (s.end - s.start) / juce::jmax (1.0, proc.getFileSampleRate());
        text = "#" + juce::String (sel + 1) + " of " + juce::String ((int) sl.size()) + "   ";
        if (proc.isPitchedMode()) text += "pitched from " + look::noteName (proc.getRootNote());
        else                      text += s.key >= 0 ? "key " + look::noteName (s.key) : juce::String ("no key");
        text += "   " + juce::String (secs, 3) + " s";
    }
    if (text != lastInfo) { lastInfo = text; sliceInfo.setText (text, juce::dontSendNotification); }
}

void SliceSamplerEditor::timerCallback()
{
    if (! focusGrabbed && isShowing()) { grabKeyboardFocus(); focusGrabbed = true; }

    const int learned = learnedNote.exchange (-1);
    if (learned >= 0 && learning.load()) finishLearn (learned);

    const int active = proc.getActiveSlot();
    if (active != lastSlot)
    {
        lastSlot = active;
        bindSlotParams();
    }

    for (int i = 0; i < SliceSamplerProcessor::numSlots; ++i)
    {
        const auto text = look::slotLetter (i) + "   " + (proc.isSlotLoaded (i) ? proc.getSlotName (i) : juce::String ("(empty)"));
        if (slotButtons[i].getButtonText() != text) slotButtons[i].setButtonText (text);
        if (slotButtons[i].getToggleState() != (i == active))
            slotButtons[i].setToggleState (i == active, juce::dontSendNotification);
    }

    const int n = proc.getNumSlices();
    const juce::String label = proc.isSlotLoaded (active)
        ? look::slotLetter (active) + ":  " + proc.getLoadedFile().getFileName() + "   -   "
              + juce::String (n) + (n == 1 ? " slice" : " slices")
        : "Sample " + look::slotLetter (active) + " is empty";
    const auto folder = proc.getSampleFolder();
    const juce::String fullLabel = folder.isDirectory() ? label + "      |  folder: " + folder.getFileName() : label;
    if (fullLabel != lastFileLabel) { lastFileLabel = fullLabel; fileLabel.setText (fullLabel, juce::dontSendNotification); }

    updateInfoLabel();

    // keep the slice-pitch knob in step with the selected slice
    const auto sl = proc.getSlices();
    const int sel = proc.getSelected();
    const bool valid = sel >= 0 && sel < (int) sl.size();
    slicePitchKnob.setEnabled (valid);
    if (! slicePitchKnob.isMouseButtonDown() && ! slicePitchKnob.hasKeyboardFocus (true))
        slicePitchKnob.setValue (valid ? (double) sl[(size_t) sel].pitch : 0.0, juce::dontSendNotification);

    // range / edit buttons
    int ra, rb;
    const bool hasRange = waveform.getRange (ra, rb) && proc.isSlotLoaded (active);
    for (auto* b : { &rangePlayButton, &rangeToSliceButton, &rangeToLoopButton, &cropButton, &cutButton })
        b->setEnabled (hasRange);
    rangeSliceButton.setEnabled (valid);
    undoButton.setEnabled (proc.canUndo());
    if (rangePlaying && (! hasRange || rangeSlot != active)) setRangePlaying (false);

    // slice toggles follow the selected slice
    revSliceButton.setEnabled (valid);
    loopSliceButton.setEnabled (valid);
    revSliceButton.setToggleState (valid && sl[(size_t) sel].reverse, juce::dontSendNotification);
    loopSliceButton.setToggleState (valid && sl[(size_t) sel].loop, juce::dontSendNotification);

    syncFxControls();

    keyboard.repaint();   // the key map can change without anything else changing
}

//==============================================================================
// Files
//==============================================================================
void SliceSamplerEditor::loadFile (const juce::File& f)
{
    if (proc.loadFile (f))
        proc.setSampleFolder (f.getParentDirectory());           // Next / Prev / Random work from here
    else
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Couldn't load file",
                                                "Unsupported or unreadable file:\n" + f.getFullPathName());
}

//==============================================================================
// Sample folder
//==============================================================================
void SliceSamplerEditor::chooseSampleFolder()
{
    const auto start = proc.getSampleFolder().isDirectory() ? proc.getSampleFolder()
                                                            : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Choose your sample folder", start, "*");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [this] (const juce::FileChooser& fc)
        {
            const auto dir = fc.getResult();
            if (! dir.isDirectory()) return;
            proc.setSampleFolder (dir);
            if (proc.listSampleFiles().isEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "No audio files",
                    "There are no audio files (wav, aiff, flac, ogg, mp3) directly inside:\n" + dir.getFullPathName());
        });
}

// Prev / Next / Random need a folder. Use the remembered one, else the folder of the sample that is loaded,
// else ask for one.
void SliceSamplerEditor::withSampleFolder (std::function<void()> action)
{
    if (! proc.getSampleFolder().isDirectory())
    {
        const auto current = proc.getLoadedFile();
        if (current.existsAsFile()) proc.setSampleFolder (current.getParentDirectory());
    }

    if (proc.getSampleFolder().isDirectory())
    {
        action();
        return;
    }

    chooser = std::make_unique<juce::FileChooser> ("Choose your sample folder",
        juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [this, action] (const juce::FileChooser& fc)
        {
            const auto dir = fc.getResult();
            if (! dir.isDirectory()) return;
            proc.setSampleFolder (dir);
            action();
        });
}

void SliceSamplerEditor::stepSample (int direction)
{
    if (proc.listSampleFiles().isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "No audio files",
            "The sample folder has no audio files in it:\n" + proc.getSampleFolder().getFullPathName());
        return;
    }
    proc.loadNeighbourFile (proc.getActiveSlot(), direction);   // replaces the active platter's sample
}

void SliceSamplerEditor::randomSamples()
{
    if (proc.listSampleFiles().isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "No audio files",
            "The sample folder has no audio files in it:\n" + proc.getSampleFolder().getFullPathName());
        return;
    }
    proc.loadRandomSamples();                                   // a random file onto every platter
}

void SliceSamplerEditor::chooseAndLoad()
{
    const auto folder = proc.getSampleFolder();
    chooser = std::make_unique<juce::FileChooser> ("Choose an audio file for sample " + look::slotLetter (proc.getActiveSlot()),
        folder.isDirectory() ? folder : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
        "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f.existsAsFile()) loadFile (f);
        });
}

void SliceSamplerEditor::chooseAndExport()
{
    if (proc.getSample().getNumSamples() == 0) return;

    chooser = std::make_unique<juce::FileChooser> ("Choose where to create the slices folder",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [this] (const juce::FileChooser& fc)
        {
            const auto dir = fc.getResult();
            if (! dir.isDirectory()) return;
            juce::File created;
            const int count = proc.exportSlices (dir, created);
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Export",
                count > 0 ? "Wrote " + juce::String (count) + " slice(s) into the new folder:\n" + created.getFullPathName()
                          : juce::String ("Nothing was exported - check that the folder is writable."));
        });
}

//==============================================================================
// Range actions
//==============================================================================
void SliceSamplerEditor::setRangePlaying (bool on)
{
    if (rangePlaying)
    {
        proc.previewRange (rangeSlot, 0, 0, false);
        rangePlaying = false;
    }

    if (on)
    {
        int a, b;
        if (waveform.getRange (a, b))
        {
            rangeSlot = proc.getActiveSlot();
            proc.previewRange (rangeSlot, a, b, true);
            rangePlaying = true;
        }
    }
    rangePlayButton.setToggleState (rangePlaying, juce::dontSendNotification);
}

void SliceSamplerEditor::rangeToNewSlice (bool loop)
{
    int a, b;
    if (! waveform.getRange (a, b)) return;

    auto sl = proc.getSlices();
    Slice s;
    s.start = a; s.end = b; s.key = proc.nextFreeKey(); s.loop = loop; s.id = -1;
    sl.push_back (s);
    proc.commitSlices (sl);
    proc.setSelected ((int) sl.size() - 1);
}

void SliceSamplerEditor::cropOrCut (bool crop)
{
    int a, b;
    if (! waveform.getRange (a, b)) return;

    setRangePlaying (false);
    const bool ok = crop ? proc.cropToRange (a, b) : proc.cutRange (a, b);
    if (! ok)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Can't edit",
                                                "That would leave the sample too short.");
        return;
    }
    waveform.clearRange();
}

//==============================================================================
// Bottom panel flip, and keyboard navigation
//==============================================================================
void SliceSamplerEditor::showKeyboard (bool show)
{
    keyboardShown = show;
    keyboard.setVisible (show);
    loopView.setVisible (! show);
    flipButton.setButtonText (show ? "Show multi lane" : "Show keyboard");
}

void SliceSamplerEditor::setupFxKnob (juce::Slider& s, juce::Label& l, const juce::String& text)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    s.setColour (juce::Slider::rotarySliderFillColourId, look::marker);
    s.setColour (juce::Slider::thumbColourId, juce::Colours::white);
    setupLabel (l, text);
    l.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (s);
}

bool SliceSamplerEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::leftKey)   { stepSlice (-1);   return true; }
    if (k == juce::KeyPress::rightKey)  { stepSlice (1);    return true; }
    if (k == juce::KeyPress::upKey)     { stepPlatter (-1); return true; }
    if (k == juce::KeyPress::downKey)   { stepPlatter (1);  return true; }
    if (k == juce::KeyPress::returnKey) { toggleBankSelected(); return true; }
    return false;
}

// Plays the selected slice for a moment so you can hear it as you step through (the slice itself decides how long).
void SliceSamplerEditor::auditionSelected()
{
    const int slot = proc.getActiveSlot(), idx = proc.getSelected();
    if (! proc.isSlotLoaded (slot) || idx < 0 || idx >= proc.getNumSlices()) return;

    proc.previewSlice (slot, idx, 0, true);
    juce::Component::SafePointer<SliceSamplerEditor> safe (this);
    juce::Timer::callAfterDelay (500, [safe, slot, idx]
    {
        if (safe != nullptr) safe->proc.previewSlice (slot, idx, 0, false);      // releases gated / looping slices
    });
}

// Left / Right: previous / next slice of the active sample, in the order they sit in the waveform.
void SliceSamplerEditor::stepSlice (int direction)
{
    const auto sl = proc.getSlices();
    if (sl.empty()) return;

    std::vector<int> order (sl.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = (int) i;
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return sl[(size_t) a].start < sl[(size_t) b].start; });

    const int n = (int) order.size(), sel = proc.getSelected();
    int pos = -1;
    for (int i = 0; i < n; ++i) if (order[(size_t) i] == sel) pos = i;
    pos = pos < 0 ? (direction > 0 ? 0 : n - 1) : (pos + (direction > 0 ? 1 : -1) + n) % n;

    proc.setSelected (order[(size_t) pos]);
    waveform.scrollToSelected();
    auditionSelected();
}

// Up / Down: previous / next sample platter (empty ones are skipped).
void SliceSamplerEditor::stepPlatter (int direction)
{
    const int n = SliceSamplerProcessor::numSlots;
    int slot = proc.getActiveSlot();
    for (int i = 0; i < n; ++i)
    {
        slot = (slot + (direction > 0 ? 1 : -1) + n) % n;
        if (proc.isSlotLoaded (slot))
        {
            proc.setActiveSlot (slot);
            waveform.scrollToSelected();
            auditionSelected();
            return;
        }
    }
}

// Enter: keep the selected slice (add it to its bank), or drop it again if it is already there.
void SliceSamplerEditor::toggleBankSelected()
{
    const int slot = proc.getActiveSlot();
    const auto sl = proc.getSlices();
    const int sel = proc.getSelected();
    if (! proc.isSlotLoaded (slot) || sel < 0 || sel >= (int) sl.size()) return;

    const int id = sl[(size_t) sel].id;
    if (proc.findInBank (slot, id) >= 0) proc.removeFromBank (slot, id);
    else                                 proc.addToBank (slot, id);
}
