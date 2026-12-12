#include "PluginEditor.h"
#include <cmath>

namespace
{
    const juce::Colour kBg      { 0xff14161a };
    const juce::Colour kWaveBg  { 0xff0f1115 };
    const juce::Colour kAccent  { 0xff4fd1c5 };
    const juce::Colour kMarker  { 0xffffb454 };
    const juce::Colour kDim     { 0xff8a919c };

    juce::String noteName (int n) { return juce::MidiMessage::getMidiNoteName (n, true, true, 3); }
}

//==============================================================================
// WaveformView
//==============================================================================
WaveformView::WaveformView (SliceSamplerProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true);
    startTimerHz (30);
}

void WaveformView::zoomFit()
{
    viewStart = 0.0;
    viewLen = (double) juce::jmax (1, proc.getSample().getNumSamples());
    repaint();
}

void WaveformView::rebuildPeaks()
{
    const auto& s = proc.getSample();
    const int n = s.getNumSamples();
    peaks.assign ((size_t) ((n + blockSize - 1) / blockSize), { 0.f, 0.f });

    for (int ch = 0; ch < juce::jmin (2, s.getNumChannels()); ++ch)
    {
        const float* d = s.getReadPointer (ch);
        for (size_t b = 0; b < peaks.size(); ++b)
        {
            float lo = ch == 0 ? 1.f : peaks[b].first;
            float hi = ch == 0 ? -1.f : peaks[b].second;
            const int a = (int) b * blockSize, e = juce::jmin (n, a + blockSize);
            for (int i = a; i < e; ++i) { lo = juce::jmin (lo, d[i]); hi = juce::jmax (hi, d[i]); }
            peaks[b] = { lo, hi };
        }
    }
}

void WaveformView::getRange (int a, int b, float& lo, float& hi) const
{
    const auto& s = proc.getSample();
    const int n = s.getNumSamples();
    lo = 1.f; hi = -1.f;
    if (n == 0) return;

    a = juce::jlimit (0, n - 1, a);
    b = juce::jlimit (a + 1, n, juce::jmax (b, a + 2));

    if (b - a >= 2 * blockSize && ! peaks.empty())
    {
        const size_t k0 = (size_t) (a / blockSize);
        const size_t k1 = juce::jmin (peaks.size() - 1, (size_t) ((b - 1) / blockSize));
        for (size_t k = k0; k <= k1; ++k)
        {
            lo = juce::jmin (lo, peaks[k].first);
            hi = juce::jmax (hi, peaks[k].second);
        }
    }
    else
    {
        for (int ch = 0; ch < juce::jmin (2, s.getNumChannels()); ++ch)
        {
            const float* d = s.getReadPointer (ch);
            for (int i = a; i < b; ++i) { lo = juce::jmin (lo, d[i]); hi = juce::jmax (hi, d[i]); }
        }
    }
}

void WaveformView::clampView()
{
    const double n = (double) juce::jmax (1, proc.getSample().getNumSamples());
    viewLen = juce::jlimit (juce::jmin (64.0, n), n, viewLen);
    viewStart = juce::jlimit (0.0, n - viewLen, viewStart);
}

float  WaveformView::sampleToX (double s) const { return (float) ((s - viewStart) / viewLen * getWidth()); }
double WaveformView::xToSample (double x) const { return viewStart + x / juce::jmax (1, getWidth()) * viewLen; }

// Stacks overlapping slices into separate strip rows so every region stays visible and clickable.
std::vector<int> WaveformView::computeLanes (const std::vector<Slice>& sl, int& laneCount)
{
    std::vector<int> lanes (sl.size(), 0);
    laneCount = 1;
    for (size_t i = 0; i < sl.size(); ++i)
    {
        int lane = 0;
        for (;;)
        {
            bool clash = false;
            for (size_t j = 0; j < i && ! clash; ++j)
                clash = lanes[j] == lane && sl[i].start < sl[j].end && sl[j].start < sl[i].end;
            if (! clash || lane >= 5) break;
            ++lane;
        }
        lanes[i] = lane;
        laneCount = juce::jmax (laneCount, lane + 1);
    }
    return lanes;
}

int WaveformView::sliceAtPoint (int x, int y, const std::vector<Slice>& sl) const
{
    const double pos = xToSample (x);
    int laneCount = 1;
    const auto lanes = computeLanes (sl, laneCount);
    const int top = laneCount * laneH + 3;
    const int sel = proc.getSelected();

    auto contains = [&] (int i) { return pos >= sl[(size_t) i].start && pos < sl[(size_t) i].end; };

    if (y < top)
    {
        const int lane = y / laneH;
        for (int i = (int) sl.size() - 1; i >= 0; --i)
            if (lanes[(size_t) i] == lane && contains (i)) return i;
        return -1;
    }

    if (sel >= 0 && sel < (int) sl.size() && contains (sel)) return sel;
    for (int i = (int) sl.size() - 1; i >= 0; --i)
        if (contains (i)) return i;
    return -1;
}

WaveformView::EdgeHit WaveformView::edgeAt (int x, const std::vector<Slice>& sl, int sel) const
{
    if (sel >= 0 && sel < (int) sl.size())
    {
        if (std::abs (sampleToX (sl[(size_t) sel].start) - (float) x) <= 6.f) return { sel, false };
        if (std::abs (sampleToX (sl[(size_t) sel].end)   - (float) x) <= 6.f) return { sel, true };
    }
    for (size_t i = 0; i < sl.size(); ++i)
    {
        if (std::abs (sampleToX (sl[i].start) - (float) x) <= 5.f) return { (int) i, false };
        if (std::abs (sampleToX (sl[i].end)   - (float) x) <= 5.f) return { (int) i, true };
    }
    return {};
}

void WaveformView::timerCallback()
{
    bool dirty = false;

    if (seenLoad != proc.loadCounter.load())
    {
        seenLoad = proc.loadCounter.load();
        rebuildPeaks();
        zoomFit();
        dirty = true;
    }
    if (seenSliceVersion != proc.sliceVersion.load()) { seenSliceVersion = proc.sliceVersion.load(); dirty = true; }
    if (seenSelected != proc.getSelected())           { seenSelected = proc.getSelected(); dirty = true; }

    const auto lo = proc.activeMaskLo.load(), hi = proc.activeMaskHi.load();
    if (lo != seenLo || hi != seenHi) { seenLo = lo; seenHi = hi; dirty = true; }

    if (dirty) repaint();
}

void WaveformView::paint (juce::Graphics& g)
{
    g.fillAll (kWaveBg);
    const int n = proc.getSample().getNumSamples();
    const int W = getWidth(), H = getHeight();

    if (n == 0)
    {
        g.setColour (kDim);
        g.setFont (16.f);
        g.drawText ("Drop an audio file here, or press Load...", getLocalBounds(), juce::Justification::centred);
        return;
    }

    const auto sl = proc.getSlices();
    const int sel = proc.getSelected();
    int laneCount = 1;
    const auto lanes = computeLanes (sl, laneCount);
    const int top = laneCount * laneH + 3;

    auto isActive = [&] (size_t i)
    {
        return i < 64 ? ((seenLo >> i) & 1) != 0 : ((seenHi >> (i - 64)) & 1) != 0;
    };

    // tints: playing slices + selected slice
    for (size_t i = 0; i < sl.size(); ++i)
    {
        const float x0 = sampleToX (sl[i].start), x1 = sampleToX (sl[i].end);
        if (x1 < 0 || x0 > W) continue;
        if (isActive (i))                 g.setColour (kAccent.withAlpha (0.22f));
        else if ((int) i == sel)          g.setColour (kMarker.withAlpha (0.08f));
        else                              continue;
        g.fillRect (juce::Rectangle<float> (x0, (float) top, x1 - x0, (float) (H - top)));
    }

    // waveform
    const float area = (float) (H - top);
    const float mid = top + area * 0.5f, half = area * 0.45f;
    g.setColour (kAccent.withAlpha (0.9f));
    for (int x = 0; x < W; ++x)
    {
        float lo, hi;
        getRange ((int) xToSample (x), (int) xToSample (x + 1), lo, hi);
        if (lo > hi) continue;
        const float y1 = mid - hi * half, y2 = mid - lo * half;
        g.fillRect ((float) x, y1, 1.0f, juce::jmax (1.0f, y2 - y1));
    }

    // edges (unselected first, then selected on top)
    auto hasStartAt = [&] (int pos, size_t except)
    {
        for (size_t j = 0; j < sl.size(); ++j) if (j != except && sl[j].start == pos) return true;
        return false;
    };

    for (size_t i = 0; i < sl.size(); ++i)
    {
        if ((int) i == sel) continue;
        const float x0 = sampleToX (sl[i].start), x1 = sampleToX (sl[i].end);
        g.setColour (kMarker.withAlpha (0.7f));
        g.drawVerticalLine ((int) x0, (float) top, (float) H);
        if (! hasStartAt (sl[i].end, i))
        {
            g.setColour (kMarker.withAlpha (0.35f));
            g.drawVerticalLine ((int) x1, (float) top, (float) H);
        }
    }

    // strips
    g.setFont (juce::Font (11.f));
    auto drawStrip = [&] (size_t i)
    {
        const float x0 = sampleToX (sl[i].start), x1 = sampleToX (sl[i].end);
        if (x1 < 0 || x0 > W) return;

        const bool selected = (int) i == sel;
        juce::Rectangle<float> strip (x0, (float) (lanes[i] * laneH + 1), juce::jmax (2.f, x1 - x0), (float) (laneH - 2));

        g.setColour (selected ? kMarker : kAccent.withAlpha (isActive (i) ? 0.75f : 0.38f));
        g.fillRect (strip);
        g.setColour (selected ? kMarker.brighter (0.4f) : kAccent.withAlpha (0.8f));
        g.drawRect (strip, 1.f);

        if (strip.getWidth() > 24.f)
        {
            juce::String label = juce::String ((int) i + 1);
            if (sl[i].key >= 0) label += "  " + noteName (sl[i].key);
            g.setColour (selected ? juce::Colours::black : juce::Colours::white.withAlpha (0.92f));
            g.drawText (label, strip.reduced (3.f, 0.f), juce::Justification::centredLeft, true);
        }
    };
    for (size_t i = 0; i < sl.size(); ++i) if ((int) i != sel) drawStrip (i);
    if (sel >= 0 && sel < (int) sl.size()) drawStrip ((size_t) sel);

    // selected slice: bright edges + grips
    if (sel >= 0 && sel < (int) sl.size())
    {
        const float x0 = sampleToX (sl[(size_t) sel].start), x1 = sampleToX (sl[(size_t) sel].end);
        g.setColour (kMarker);
        g.fillRect (x0 - 1.f, (float) top, 2.f, (float) (H - top));
        g.fillRect (x1 - 1.f, (float) top, 2.f, (float) (H - top));
        g.fillRoundedRectangle (x0 - 4.f, mid - 13.f, 8.f, 26.f, 2.f);
        g.fillRoundedRectangle (x1 - 4.f, mid - 13.f, 8.f, 26.f, 2.f);
    }
}

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    const auto sl = proc.getSlices();
    setMouseCursor (edgeAt (e.x, sl, proc.getSelected()).slice >= 0 ? juce::MouseCursor::LeftRightResizeCursor
                                                                    : juce::MouseCursor::NormalCursor);
}

void WaveformView::eraseAndCommit (std::vector<Slice> sl, int idx)
{
    int sel = proc.getSelected();
    sl.erase (sl.begin() + idx);
    if (sel == idx)     sel = juce::jmin (idx, (int) sl.size() - 1);
    else if (sel > idx) --sel;
    proc.commitSlices (sl);
    proc.setSelected (sel);
}

void WaveformView::deleteSelected()
{
    auto sl = proc.getSlices();
    const int sel = proc.getSelected();
    if (sel >= 0 && sel < (int) sl.size()) eraseAndCommit (sl, sel);
}

bool WaveformView::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        deleteSelected();
        return true;
    }
    return false;
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    const int n = proc.getSample().getNumSamples();
    if (n == 0) return;
    grabKeyboardFocus();

    auto sl = proc.getSlices();
    const int sel = proc.getSelected();
    const auto hit = edgeAt (e.x, sl, sel);

    // right-click / Cmd-click: merge across a shared boundary, or delete the slice under the cursor
    if (e.mods.isPopupMenu() || e.mods.isCommandDown())
    {
        if (hit.slice >= 0)
        {
            const auto& h = sl[(size_t) hit.slice];
            const int pos = hit.isEnd ? h.end : h.start;
            int a = -1, b = -1;
            for (size_t i = 0; i < sl.size(); ++i) if (a < 0 && sl[i].end == pos)   a = (int) i;
            for (size_t i = 0; i < sl.size(); ++i) if (b < 0 && sl[i].start == pos && (int) i != a) b = (int) i;

            if (a >= 0 && b >= 0)
            {
                sl[(size_t) a].end = sl[(size_t) b].end;
                int newSel = sel;
                if (sel == b)     newSel = a;
                else if (sel > b) --newSel;
                sl.erase (sl.begin() + b);
                proc.commitSlices (sl);
                proc.setSelected (newSel);
                return;
            }
        }
        const int idx = sliceAtPoint (e.x, e.y, sl);
        if (idx >= 0) eraseAndCommit (sl, idx);
        return;
    }

    // start an edge drag
    if (hit.slice >= 0)
    {
        const int origPos = hit.isEnd ? sl[(size_t) hit.slice].end : sl[(size_t) hit.slice].start;
        snapshot = sl;
        dragEdges.clear();

        if (hit.slice == sel && ! e.mods.isShiftDown())
            dragEdges.push_back ({ hit.slice, hit.isEnd });                 // trim only this slice
        else
            for (size_t i = 0; i < sl.size(); ++i)                          // move the shared boundary
            {
                if (sl[i].start == origPos) dragEdges.push_back ({ (int) i, false });
                if (sl[i].end   == origPos) dragEdges.push_back ({ (int) i, true });
            }

        dragLo = 0; dragHi = n;
        for (auto& de : dragEdges)
        {
            const auto& s = snapshot[(size_t) de.first];
            if (! de.second) dragHi = juce::jmin (dragHi, s.end - SliceSamplerProcessor::minSliceSamples);
            else             dragLo = juce::jmax (dragLo, s.start + SliceSamplerProcessor::minSliceSamples);
        }
        dragging = dragLo <= dragHi;
        return;
    }

    // select + audition
    const int idx = sliceAtPoint (e.x, e.y, sl);
    if (idx >= 0)
    {
        proc.setSelected (idx);
        previewIdx = idx;
        proc.previewSlice (idx, true);
    }
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    const int p = juce::jlimit (dragLo, dragHi, (int) xToSample (e.x));

    auto sl = snapshot;
    for (auto& de : dragEdges)
    {
        if (! de.second) sl[(size_t) de.first].start = p;
        else             sl[(size_t) de.first].end = p;
    }
    proc.commitSlices (sl);
}

void WaveformView::mouseUp (const juce::MouseEvent&)
{
    if (previewIdx >= 0) { proc.previewSlice (previewIdx, false); previewIdx = -1; }
    dragging = false;
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int n = proc.getSample().getNumSamples();
    if (n == 0) return;

    auto sl = proc.getSlices();
    const int pos = (int) xToSample (e.x);
    const int idx = sliceAtPoint (e.x, e.y, sl);
    const int minLen = SliceSamplerProcessor::minSliceSamples;

    if (idx >= 0)
    {
        // split the slice under the cursor
        auto& s = sl[(size_t) idx];
        if (pos > s.start + minLen && pos < s.end - minLen)
        {
            Slice b { pos, s.end, proc.nextFreeKey() };
            s.end = pos;
            sl.insert (sl.begin() + idx + 1, b);
            proc.commitSlices (sl);
            proc.setSelected (idx + 1);
        }
    }
    else
    {
        // new slice in a gap: up to a quarter second, stopping at the next slice
        int end = juce::jmin (n, pos + (int) (proc.getFileSampleRate() * 0.25));
        for (auto& s : sl) if (s.start > pos) end = juce::jmin (end, s.start);
        if (end - pos >= minLen)
        {
            sl.push_back ({ pos, end, proc.nextFreeKey() });
            proc.commitSlices (sl);
            proc.setSelected ((int) sl.size() - 1);
        }
    }
}

void WaveformView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int n = proc.getSample().getNumSamples();
    if (n == 0) return;

    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const float d = w.deltaX != 0.f ? w.deltaX : w.deltaY;
        viewStart -= d * viewLen * 0.5;
    }
    else
    {
        const double anchor = xToSample (e.x);
        const double newLen = juce::jlimit (64.0, (double) n, viewLen * std::exp (-w.deltaY * 0.8));
        viewStart = anchor - (double) e.x / juce::jmax (1, getWidth()) * newLen;
        viewLen = newLen;
    }
    clampView();
    repaint();
}

bool WaveformView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;m4a")) return true;
    return false;
}

void WaveformView::filesDropped (const juce::StringArray& files, int, int)
{
    if (files.size() > 0 && onFileDropped) onFileDropped (juce::File (files[0]));
}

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
    switch (tintFor (note))
    {
        case Tint::range:    g.setColour (kAccent.withAlpha (0.14f)); break;
        case Tint::mapped:   g.setColour (kAccent.withAlpha (0.50f)); break;
        case Tint::selected: g.setColour (kMarker.withAlpha (0.80f)); break;
        default: return;
    }
    g.fillRect (area.reduced (1.f));
}

void MappedKeyboard::drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> area,
                                    bool isDown, bool isOver, juce::Colour fill)
{
    juce::MidiKeyboardComponent::drawBlackNote (note, g, area, isDown, isOver, fill);
    switch (tintFor (note))
    {
        case Tint::range:    g.setColour (kAccent.withAlpha (0.25f)); break;
        case Tint::mapped:   g.setColour (kAccent.withAlpha (0.65f)); break;
        case Tint::selected: g.setColour (kMarker.withAlpha (0.90f)); break;
        default: return;
    }
    g.fillRect (area.reduced (1.f));
}

//==============================================================================
// Editor
//==============================================================================
SliceSamplerEditor::SliceSamplerEditor (SliceSamplerProcessor& p)
    : juce::AudioProcessorEditor (&p), proc (p), waveform (p), keyboard (p.keyboardState, p)
{
    addAndMakeVisible (waveform);
    addAndMakeVisible (keyboard);
    keyboard.setAvailableRange (0, 127);
    keyboard.setLowestVisibleKey (0);
    keyboard.setScrollButtonsVisible (false);
    keyboard.setKeyPressBaseOctave (3);

    for (auto* b : { &loadButton, &fitButton, &exportButton, &detectButton, &gridButton, &autoBpmButton,
                     &clearButton, &learnButton, &unassignButton, &resetMapButton, &deleteButton })
        addAndMakeVisible (b);
    learnButton.setClickingTogglesState (true);
    learnButton.setColour (juce::TextButton::buttonOnColourId, kMarker);
    learnButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);

    addAndMakeVisible (chokeButton);
    addAndMakeVisible (loopButton);
    addAndMakeVisible (divBox);
    addAndMakeVisible (triggerBox);
    addAndMakeVisible (playModeBox);

    fileLabel.setColour (juce::Label::textColourId, kDim);
    fileLabel.setText ("No file loaded", juce::dontSendNotification);
    addAndMakeVisible (fileLabel);

    sliceInfo.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.85f));
    addAndMakeVisible (sliceInfo);

    setupTag (transTag, "TRANSIENTS");
    setupTag (gridTag,  "BEAT GRID");
    setupTag (sliceTag, "SLICE");
    setupTag (playTag,  "PLAY");

    setupSlider (sensSlider, sensLabel, "Sensitivity");
    setupSlider (bpmSlider, bpmLabel, "BPM");
    setupSlider (gainSlider, gainLabel, "Gain", " dB");
    setupSlider (attackSlider, attackLabel, "Attack", " ms");
    setupSlider (releaseSlider, releaseLabel, "Release", " ms");
    setupSlider (startSlider, startLabel, "Map start");
    setupSlider (rootSlider, rootLabel, "Root note");
    for (auto* s : { &startSlider, &rootSlider })
    {
        s->setNumDecimalPlacesToDisplay (0);
        s->textFromValueFunction = [] (double v) { return noteName ((int) v); };
    }

    divBox.addItemList ({ "1 bar", "1/2 note", "1/4 (beat)", "1/8", "1/16" }, 1);
    triggerBox.addItemList ({ "One-shot", "Gate" }, 1);
    playModeBox.addItemList ({ "Chop", "Pitched" }, 1);

    sensAtt     = std::make_unique<SliderAtt> (proc.apvts, "sensitivity", sensSlider);
    bpmAtt      = std::make_unique<SliderAtt> (proc.apvts, "bpm", bpmSlider);
    gainAtt     = std::make_unique<SliderAtt> (proc.apvts, "gain", gainSlider);
    attackAtt   = std::make_unique<SliderAtt> (proc.apvts, "attack", attackSlider);
    releaseAtt  = std::make_unique<SliderAtt> (proc.apvts, "release", releaseSlider);
    startAtt    = std::make_unique<SliderAtt> (proc.apvts, "startNote", startSlider);
    rootAtt     = std::make_unique<SliderAtt> (proc.apvts, "rootNote", rootSlider);
    divAtt      = std::make_unique<ComboAtt>  (proc.apvts, "division", divBox);
    triggerAtt  = std::make_unique<ComboAtt>  (proc.apvts, "mode", triggerBox);
    playModeAtt = std::make_unique<ComboAtt>  (proc.apvts, "playMode", playModeBox);
    chokeAtt    = std::make_unique<ButtonAtt> (proc.apvts, "choke", chokeButton);
    loopAtt     = std::make_unique<ButtonAtt> (proc.apvts, "loop", loopButton);

    lastStartVal = (int) startSlider.getValue();

    // Dragging sensitivity re-detects live (not when the host automates it).
    sensSlider.onValueChange = [this]
    {
        if (sensSlider.isMouseButtonDown() && proc.getSample().getNumSamples() > 0)
            proc.sliceByTransients();
    };

    // Dragging "Map start" transposes the whole key map, keeping your custom layout.
    startSlider.onDragStart = [this] { lastStartVal = (int) startSlider.getValue(); };
    startSlider.onValueChange = [this]
    {
        if (! startSlider.isMouseButtonDown()) return;
        const int v = (int) startSlider.getValue();
        proc.shiftKeys (v - lastStartVal);
        lastStartVal = v;
    };

    waveform.onFileDropped = [this] (const juce::File& f) { loadFile (f); };
    loadButton.onClick    = [this] { chooseAndLoad(); };
    exportButton.onClick  = [this] { chooseAndExport(); };
    fitButton.onClick     = [this] { waveform.zoomFit(); };
    detectButton.onClick  = [this] { proc.sliceByTransients(); };
    gridButton.onClick    = [this] { proc.sliceByGrid(); };
    clearButton.onClick   = [this] { proc.setSlicesFromPoints ({}); };
    autoBpmButton.onClick = [this] { proc.guessBpmFromLength(); };
    deleteButton.onClick  = [this] { waveform.deleteSelected(); };
    resetMapButton.onClick = [this] { proc.resetKeys(); };
    unassignButton.onClick = [this] { proc.unassignKey (proc.getSelected()); };
    learnButton.onClick   = [this] { learnedNote = -1; learning = learnButton.getToggleState(); };

    proc.keyboardState.addListener (this);

    setResizable (true, true);
    setResizeLimits (980, 560, 1800, 1000);
    setSize (1100, 680);
    startTimerHz (20);
}

SliceSamplerEditor::~SliceSamplerEditor()
{
    proc.keyboardState.removeListener (this);
}

void SliceSamplerEditor::setupSlider (juce::Slider& s, juce::Label& l, const juce::String& text, const juce::String& suffix)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 20);
    s.setTextValueSuffix (suffix);
    s.setColour (juce::Slider::trackColourId, kAccent);
    s.setColour (juce::Slider::thumbColourId, kAccent.brighter (0.3f));
    l.setText (text, juce::dontSendNotification);
    l.setJustificationType (juce::Justification::centredRight);
    l.setColour (juce::Label::textColourId, kDim);
    addAndMakeVisible (s);
    addAndMakeVisible (l);
}

void SliceSamplerEditor::setupTag (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, kMarker);
    l.setFont (juce::Font (13.f, juce::Font::bold));
    addAndMakeVisible (l);
}

void SliceSamplerEditor::paint (juce::Graphics& g) { g.fillAll (kBg); }

void SliceSamplerEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int w, int gap = 6)
    {
        c.setBounds (row.removeFromLeft (w));
        row.removeFromLeft (gap);
    };

    // top bar
    auto top = r.removeFromTop (28);
    loadButton.setBounds (top.removeFromLeft (80));
    top.removeFromLeft (8);
    exportButton.setBounds (top.removeFromRight (130));
    top.removeFromRight (6);
    fitButton.setBounds (top.removeFromRight (50));
    fileLabel.setBounds (top);
    r.removeFromTop (6);

    // slicing tools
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
    r.removeFromTop (6);

    // selected-slice tools
    row = r.removeFromTop (28);
    place (row, sliceTag, 52, 0);
    place (row, sliceInfo, 290, 8);
    place (row, learnButton, 84);
    place (row, unassignButton, 76);
    place (row, resetMapButton, 80);
    place (row, deleteButton, 90, 16);
    place (row, startLabel, 70, 0);
    place (row, startSlider, 150);
    r.removeFromTop (6);

    // bottom: keyboard, play-mode row, playback row
    keyboard.setBounds (r.removeFromBottom (72));
    keyboard.setKeyWidth ((float) keyboard.getWidth() / 75.f);
    r.removeFromBottom (8);

    auto playRow = r.removeFromBottom (28);
    place (playRow, playTag, 44, 0);
    place (playRow, playModeBox, 90, 14);
    place (playRow, rootLabel, 74, 0);
    place (playRow, rootSlider, 150, 14);
    place (playRow, loopButton, 70, 14);
    place (playRow, triggerBox, 90, 6);
    place (playRow, chokeButton, 100);
    r.removeFromBottom (6);

    auto ctlRow = r.removeFromBottom (28);
    place (ctlRow, gainLabel, 36, 0);
    place (ctlRow, gainSlider, 140, 12);
    place (ctlRow, attackLabel, 46, 0);
    place (ctlRow, attackSlider, 140, 12);
    place (ctlRow, releaseLabel, 56, 0);
    place (ctlRow, releaseSlider, 140);
    r.removeFromBottom (8);

    waveform.setBounds (r);
}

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
        if (proc.isPitchedMode()) text += "pitched from " + noteName (proc.getRootNote());
        else                      text += s.key >= 0 ? "key " + noteName (s.key) : juce::String ("no key");
        text += "   " + juce::String (secs, 3) + " s";
    }
    if (text != lastInfo) { lastInfo = text; sliceInfo.setText (text, juce::dontSendNotification); }
}

void SliceSamplerEditor::timerCallback()
{
    const int learned = learnedNote.exchange (-1);
    if (learned >= 0 && learning.load()) finishLearn (learned);

    const auto f = proc.getLoadedFile();
    const int n = proc.getNumSlices();
    const juce::String label = f.existsAsFile()
        ? f.getFileName() + "   -   " + juce::String (n) + (n == 1 ? " slice" : " slices")
        : "No file loaded";
    if (label != lastFileLabel) { lastFileLabel = label; fileLabel.setText (label, juce::dontSendNotification); }

    updateInfoLabel();

    const int sel = proc.getSelected();
    const int mode = proc.isPitchedMode() ? 1 : 0;
    if (n != lastNum || sel != lastSel || mode != lastMode)
    {
        lastNum = n; lastSel = sel; lastMode = mode;
        keyboard.repaint();
    }
    keyboard.repaint();   // key map can change without n/sel changing (assign, shift, root)
}

void SliceSamplerEditor::loadFile (const juce::File& f)
{
    if (! proc.loadFile (f))
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't load file",
                                                "Unsupported or unreadable file:\n" + f.getFullPathName());
}

void SliceSamplerEditor::chooseAndLoad()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose an audio file",
        juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");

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

    chooser = std::make_unique<juce::FileChooser> ("Choose a folder for the slices",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [this] (const juce::FileChooser& fc)
        {
            const auto dir = fc.getResult();
            if (! dir.isDirectory()) return;
            const int count = proc.exportSlices (dir);
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Export",
                "Wrote " + juce::String (count) + " slice(s) to:\n" + dir.getFullPathName());
        });
}
