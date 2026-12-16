#include "WaveformView.h"
#include "Look.h"
#include <cmath>

WaveformView::WaveformView (SliceSamplerProcessor& p) : proc (p)
{
    addAndMakeVisible (scrollbar);
    scrollbar.addListener (this);
    scrollbar.setAutoHide (false);
    setWantsKeyboardFocus (true);
    startTimerHz (30);
}

void WaveformView::resized()
{
    scrollbar.setBounds (0, getHeight() - scrollH, getWidth(), scrollH);
}

//==============================================================================
// View
//==============================================================================
void WaveformView::updateScrollBar()
{
    const double n = (double) juce::jmax (1, proc.getSample().getNumSamples());
    scrollbar.setRangeLimits (0.0, n, juce::dontSendNotification);
    scrollbar.setCurrentRange (viewStart, viewLen, juce::dontSendNotification);
}

void WaveformView::scrollBarMoved (juce::ScrollBar*, double newRangeStart)
{
    viewStart = newRangeStart;
    const double n = (double) juce::jmax (1, proc.getSample().getNumSamples());
    viewStart = juce::jlimit (0.0, juce::jmax (0.0, n - viewLen), viewStart);
    repaint();
}

void WaveformView::clampView()
{
    const double n = (double) juce::jmax (1, proc.getSample().getNumSamples());
    viewLen = juce::jlimit (juce::jmin (64.0, n), n, viewLen);
    viewStart = juce::jlimit (0.0, n - viewLen, viewStart);
    updateScrollBar();
}

void WaveformView::zoomFit()
{
    viewStart = 0.0;
    viewLen = (double) juce::jmax (1, proc.getSample().getNumSamples());
    updateScrollBar();
    repaint();
}

void WaveformView::zoomBy (double factor)
{
    const double n = (double) proc.getSample().getNumSamples();
    if (n <= 0.0) return;

    const double centre = viewStart + viewLen * 0.5;
    viewLen = juce::jlimit (juce::jmin (64.0, n), n, viewLen * factor);
    viewStart = centre - viewLen * 0.5;
    clampView();
    repaint();
}

void WaveformView::zoomToRange (int a, int b)
{
    if (b <= a) return;
    const double pad = (b - a) * 0.05;
    viewStart = a - pad;
    viewLen = (b - a) + 2.0 * pad;
    clampView();
    repaint();
}

void WaveformView::zoomToSelection()
{
    int a, b;
    if (getRange (a, b)) { zoomToRange (a, b); return; }

    const auto sl = proc.getSlices();
    const int sel = proc.getSelected();
    if (sel >= 0 && sel < (int) sl.size()) zoomToRange (sl[(size_t) sel].start, sl[(size_t) sel].end);
}

float  WaveformView::sampleToX (double s) const { return (float) ((s - viewStart) / viewLen * getWidth()); }
double WaveformView::xToSample (double x) const { return viewStart + x / juce::jmax (1, getWidth()) * viewLen; }

//==============================================================================
// Range
//==============================================================================
bool WaveformView::getRange (int& start, int& end) const
{
    if (rangeStart < 0 || rangeEnd - rangeStart < SliceSamplerProcessor::minSliceSamples) return false;
    start = rangeStart; end = rangeEnd;
    return true;
}

void WaveformView::setRange (int start, int end)
{
    const int n = proc.getSample().getNumSamples();
    start = juce::jlimit (0, n, start);
    end   = juce::jlimit (0, n, end);
    if (end < start) std::swap (start, end);
    if (end - start < SliceSamplerProcessor::minSliceSamples) { clearRange(); return; }
    rangeStart = start; rangeEnd = end;
    repaint();
}

void WaveformView::clearRange()
{
    rangeStart = rangeEnd = -1;
    rangeDragging = false;
    repaint();
}

void WaveformView::rangeFromSelectedSlice()
{
    const auto sl = proc.getSlices();
    const int sel = proc.getSelected();
    if (sel >= 0 && sel < (int) sl.size()) setRange (sl[(size_t) sel].start, sl[(size_t) sel].end);
}

void WaveformView::updateRangeDrag (int x)
{
    const int n = proc.getSample().getNumSamples();
    const int p = juce::jlimit (0, n, (int) xToSample (x));
    rangeStart = juce::jmin (rangeAnchor, p);
    rangeEnd   = juce::jmax (rangeAnchor, p);
    repaint();
}

//==============================================================================
// Peaks
//==============================================================================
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

void WaveformView::getPeak (int a, int b, float& lo, float& hi) const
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

//==============================================================================
// Slice geometry
//==============================================================================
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
    if (y < rulerH) return -1;

    const double pos = xToSample (x);
    int laneCount = 1;
    const auto lanes = computeLanes (sl, laneCount);
    const int top = rulerH + laneCount * laneH + 3;
    const int sel = proc.getSelected();

    auto contains = [&] (int i) { return pos >= sl[(size_t) i].start && pos < sl[(size_t) i].end; };

    if (y < top)
    {
        const int lane = (y - rulerH) / laneH;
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

//==============================================================================
void WaveformView::timerCallback()
{
    bool dirty = false;

    if (seenLoad != proc.loadCounter.load() || seenSlot != proc.getActiveSlot())
    {
        seenLoad = proc.loadCounter.load();
        seenSlot = proc.getActiveSlot();
        rebuildPeaks();
        clearRange();
        zoomFit();
        dirty = true;
    }
    if (seenSliceVersion != proc.sliceVersion.load()) { seenSliceVersion = proc.sliceVersion.load(); dirty = true; }
    if (seenSelected != proc.getSelected())           { seenSelected = proc.getSelected(); dirty = true; }

    const auto lo = proc.activeMaskLo.load(), hi = proc.activeMaskHi.load();
    if (lo != seenLo || hi != seenHi) { seenLo = lo; seenHi = hi; dirty = true; }

    if (dirty) repaint();
}

//==============================================================================
// Painting
//==============================================================================
void WaveformView::paint (juce::Graphics& g)
{
    g.fillAll (look::waveBg);
    const int n = proc.getSample().getNumSamples();
    const int W = getWidth(), H = waveHeight();
    const int slot = proc.getActiveSlot();
    const auto col = look::slot (slot);                     // the sample's own colour (used when it has no slices)

    if (n == 0)
    {
        g.setColour (look::dim);
        g.setFont (16.f);
        g.drawText ("Sample " + look::slotLetter (proc.getActiveSlot())
                        + " is empty - drop an audio file here, or press Load...",
                    getLocalBounds().withTrimmedBottom (scrollH), juce::Justification::centred);
        return;
    }

    // ---- ruler ----
    g.setColour (juce::Colour (0xff171a1f));
    g.fillRect (0, 0, W, rulerH);
    {
        const double sr = proc.getFileSampleRate();
        const double secPerPx = viewLen / sr / (double) juce::jmax (1, W);
        static const double kSteps[] = { 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5,
                                         1.0, 2.0, 5.0, 10.0, 30.0, 60.0 };
        double tick = kSteps[14];
        for (double st : kSteps) if (st / secPerPx >= 70.0) { tick = st; break; }

        const double tEnd = (viewStart + viewLen) / sr;
        g.setFont (juce::Font (10.f));
        for (double t = std::floor ((viewStart / sr) / tick) * tick; t <= tEnd; t += tick)
        {
            const float x = sampleToX (t * sr);
            g.setColour (look::dim.withAlpha (0.7f));
            g.drawVerticalLine ((int) x, (float) rulerH * 0.55f, (float) rulerH);
            const juce::String label = tick < 1.0 ? juce::String (t * 1000.0, 0) + " ms"
                                                   : juce::String (t, tick < 2.0 ? 1 : 0) + " s";
            g.drawText (label, juce::Rectangle<float> (x + 3.f, 0.f, 70.f, (float) rulerH),
                        juce::Justification::centredLeft, false);
        }
    }

    const auto sl = proc.getSlices();
    const int sel = proc.getSelected();
    int laneCount = 1;
    const auto lanes = computeLanes (sl, laneCount);
    const int top = rulerH + laneCount * laneH + 3;

    // slices that are in this sample's bank (picked for the multi lane) get a pink dot
    std::vector<int> banked;
    {
        const auto gridNow = proc.getGrid();
        for (const auto& c : gridNow[(size_t) slot]) if (c.filled()) banked.push_back (c.sliceId);
    }

    auto isActive = [&] (size_t i)
    {
        return i < 64 ? ((seenLo >> i) & 1) != 0 : ((seenHi >> (i - 64)) & 1) != 0;
    };

    // ---- tints: playing slices + selected slice ----
    for (size_t i = 0; i < sl.size(); ++i)
    {
        const float x0 = sampleToX (sl[i].start), x1 = sampleToX (sl[i].end);
        if (x1 < 0 || x0 > W) continue;
        if (isActive (i))                 g.setColour (look::sliceColour (slot, (int) i).withAlpha (0.22f));
        else if ((int) i == sel)          g.setColour (look::marker.withAlpha (0.08f));
        else                              continue;
        g.fillRect (juce::Rectangle<float> (x0, (float) top, x1 - x0, (float) (H - top)));
    }

    // ---- waveform: an ombre that fades from each slice's colour into the next one ----
    // Every slice starts at a transient and has a colour of its own (shades of the sample's colour family); the
    // colour holds for the first part of the slice, then melts into the next slice's colour. The hit itself glows.
    std::vector<int> order (sl.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = (int) i;
    std::sort (order.begin(), order.end(), [&] (int a, int b) { return sl[(size_t) a].start < sl[(size_t) b].start; });
    std::vector<double> starts;
    for (int o : order) starts.push_back ((double) sl[(size_t) o].start);

    auto ombre = [&] (double pos) -> juce::Colour
    {
        if (order.empty()) return col;
        const int k = (int) (std::upper_bound (starts.begin(), starts.end(), pos) - starts.begin()) - 1;
        if (k < 0) return look::sliceColour (slot, order[0]).withMultipliedBrightness (0.55f);

        const int si = order[(size_t) k];
        const auto& sc = sl[(size_t) si];
        const juce::Colour c0 = look::sliceColour (slot, si);
        if (pos >= sc.end) return c0.withMultipliedBrightness (0.55f);                  // a gap between slices

        const double frac = (pos - sc.start) / (double) juce::jmax (1, sc.end - sc.start);
        const juce::Colour c1 = (k + 1 < (int) order.size()) ? look::sliceColour (slot, order[(size_t) k + 1]) : c0;
        float t = juce::jlimit (0.f, 1.f, (float) ((frac - 0.35) / 0.65));
        t = t * t * (3.f - 2.f * t);                                                     // smooth fade
        const float glow = juce::jmax (0.f, 1.f - (float) frac * 10.f);                  // the transient itself is brighter
        return c0.interpolatedWith (c1, t).brighter (0.45f * glow);
    };

    const float area = (float) (H - top);
    const float mid = top + area * 0.5f, half = area * 0.45f;
    for (int x = 0; x < W; ++x)
    {
        float lo, hi;
        getPeak ((int) xToSample (x), (int) xToSample (x + 1), lo, hi);
        if (lo > hi) continue;
        const float y1 = mid - hi * half, y2 = mid - lo * half;
        g.setColour (ombre (xToSample ((double) x + 0.5)).withAlpha (0.95f));
        g.fillRect ((float) x, y1, 1.0f, juce::jmax (1.0f, y2 - y1));
    }

    // ---- slice edges (unselected first) ----
    auto hasStartAt = [&] (int pos, size_t except)
    {
        for (size_t j = 0; j < sl.size(); ++j) if (j != except && sl[j].start == pos) return true;
        return false;
    };

    for (size_t i = 0; i < sl.size(); ++i)
    {
        if ((int) i == sel) continue;
        const float x0 = sampleToX (sl[i].start), x1 = sampleToX (sl[i].end);
        g.setColour (look::marker.withAlpha (0.7f));
        g.drawVerticalLine ((int) x0, (float) top, (float) H);
        if (! hasStartAt (sl[i].end, i))
        {
            g.setColour (look::marker.withAlpha (0.35f));
            g.drawVerticalLine ((int) x1, (float) top, (float) H);
        }
    }

    // ---- slice strips ----
    g.setFont (juce::Font (11.f));
    auto drawStrip = [&] (size_t i)
    {
        const float x0 = sampleToX (sl[i].start), x1 = sampleToX (sl[i].end);
        if (x1 < 0 || x0 > W) return;

        const bool selected = (int) i == sel;
        const auto sc = look::sliceColour (slot, (int) i);
        juce::Rectangle<float> strip (x0, (float) (rulerH + lanes[i] * laneH + 1), juce::jmax (2.f, x1 - x0), (float) (laneH - 2));

        g.setColour (selected ? look::marker : sc.withAlpha (isActive (i) ? 0.85f : 0.45f));
        g.fillRect (strip);
        g.setColour (selected ? look::marker.brighter (0.4f) : sc.withAlpha (0.85f));
        g.drawRect (strip, 1.f);

        const bool isBanked = std::find (banked.begin(), banked.end(), sl[i].id) != banked.end();
        if (isBanked && strip.getWidth() > 12.f)
        {
            g.setColour (selected ? juce::Colours::black : look::marker);
            g.fillEllipse (strip.getX() + 3.f, strip.getCentreY() - 3.f, 6.f, 6.f);
        }

        if (strip.getWidth() > 24.f)
        {
            juce::String label = juce::String ((int) i + 1);
            if (sl[i].key >= 0) label += "  " + look::noteName (sl[i].key);
            if (std::abs (sl[i].pitch) > 0.004f)
                label += "  " + juce::String (sl[i].pitch > 0 ? "+" : "") + juce::String (sl[i].pitch, 1) + "st";
            if (sl[i].reverse) label += "  REV";
            if (sl[i].loop)    label += "  LOOP";
            g.setColour (selected ? juce::Colours::black : juce::Colours::white.withAlpha (0.92f));
            g.drawText (label, strip.reduced (3.f, 0.f).withTrimmedLeft (isBanked ? 9.f : 0.f),
                        juce::Justification::centredLeft, true);
        }
    };
    for (size_t i = 0; i < sl.size(); ++i) if ((int) i != sel) drawStrip (i);
    if (sel >= 0 && sel < (int) sl.size()) drawStrip ((size_t) sel);

    // ---- selected slice: bright edges + grips ----
    if (sel >= 0 && sel < (int) sl.size())
    {
        const float x0 = sampleToX (sl[(size_t) sel].start), x1 = sampleToX (sl[(size_t) sel].end);
        g.setColour (look::marker);
        g.fillRect (x0 - 1.f, (float) top, 2.f, (float) (H - top));
        g.fillRect (x1 - 1.f, (float) top, 2.f, (float) (H - top));
        g.fillRoundedRectangle (x0 - 4.f, mid - 13.f, 8.f, 26.f, 2.f);
        g.fillRoundedRectangle (x1 - 4.f, mid - 13.f, 8.f, 26.f, 2.f);
    }

    // ---- range (section picked on the ruler) ----
    if (rangeStart >= 0 && rangeEnd > rangeStart)
    {
        const float x0 = sampleToX (rangeStart), x1 = sampleToX (rangeEnd);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillRect (juce::Rectangle<float> (x0, (float) rulerH, x1 - x0, (float) (H - rulerH)));
        g.setColour (look::accent.withAlpha (0.55f));
        g.fillRect (juce::Rectangle<float> (x0, 0.f, x1 - x0, (float) rulerH));
        g.setColour (juce::Colours::white);
        g.fillRect (x0 - 1.f, 0.f, 2.f, (float) H);
        g.fillRect (x1 - 1.f, 0.f, 2.f, (float) H);

        const double secs = (rangeEnd - rangeStart) / proc.getFileSampleRate();
        g.setFont (juce::Font (10.f, juce::Font::bold));
        g.setColour (juce::Colours::black);
        g.drawText (juce::String (secs, 3) + " s", juce::Rectangle<float> (x0 + 4.f, 0.f, juce::jmax (0.f, x1 - x0 - 6.f), (float) rulerH),
                    juce::Justification::centredLeft, true);
    }
}

//==============================================================================
// Mouse
//==============================================================================
void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    int a, b;
    if (e.y < rulerH)
    {
        const bool onEdge = getRange (a, b) && (std::abs (sampleToX (a) - (float) e.x) <= 6.f
                                                || std::abs (sampleToX (b) - (float) e.x) <= 6.f);
        setMouseCursor (onEdge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::CrosshairCursor);
        return;
    }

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

void WaveformView::scrollToSelected()
{
    const auto sl = proc.getSlices();
    const int sel = proc.getSelected();
    if (sel < 0 || sel >= (int) sl.size()) return;

    const double s = sl[(size_t) sel].start, e = sl[(size_t) sel].end;
    if (s >= viewStart && e <= viewStart + viewLen) return;               // already fully visible

    const double len = e - s;
    viewStart = len < viewLen ? s - (viewLen - len) * 0.5 : s - viewLen * 0.1;
    clampView();
    repaint();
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
    if (k == juce::KeyPress::escapeKey) { clearRange(); return true; }
    return false;
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    const int n = proc.getSample().getNumSamples();
    if (n == 0) return;
    grabKeyboardFocus();

    // ---- ruler: pick / adjust the range ----
    if (e.y < rulerH)
    {
        int a, b;
        rangeDragging = true;
        if (getRange (a, b) && std::abs (sampleToX (a) - (float) e.x) <= 6.f)       rangeAnchor = b;   // drag the left edge
        else if (getRange (a, b) && std::abs (sampleToX (b) - (float) e.x) <= 6.f)  rangeAnchor = a;   // drag the right edge
        else
        {
            rangeAnchor = juce::jlimit (0, n, (int) xToSample (e.x));
            rangeStart = rangeEnd = -1;
        }
        return;
    }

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
        previewSlot = proc.getActiveSlot();
        proc.previewSlice (previewSlot, idx, 0, true);
    }
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (rangeDragging) { updateRangeDrag (e.x); return; }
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
    if (rangeDragging)
    {
        rangeDragging = false;
        if (rangeEnd - rangeStart < SliceSamplerProcessor::minSliceSamples) clearRange();   // a plain click clears it
        repaint();
        return;
    }

    if (previewIdx >= 0) { proc.previewSlice (previewSlot, previewIdx, 0, false); previewIdx = -1; }
    dragging = false;
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int n = proc.getSample().getNumSamples();
    if (n == 0 || e.y < rulerH) return;

    auto sl = proc.getSlices();
    const int pos = (int) xToSample (e.x);
    const int idx = sliceAtPoint (e.x, e.y, sl);
    const int minLen = SliceSamplerProcessor::minSliceSamples;

    if (idx >= 0)
    {
        // split the slice under the cursor (the new right half gets its own id and key)
        auto& s = sl[(size_t) idx];
        if (pos > s.start + minLen && pos < s.end - minLen)
        {
            Slice b;
            b.start = pos; b.end = s.end; b.key = proc.nextFreeKey(); b.pitch = s.pitch;
            b.reverse = s.reverse; b.loop = s.loop; b.fx = s.fx; b.id = -1;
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
            Slice b;
            b.start = pos; b.end = end; b.key = proc.nextFreeKey(); b.id = -1;
            sl.push_back (b);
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
        const double newLen = juce::jlimit (juce::jmin (64.0, (double) n), (double) n, viewLen * std::exp (-w.deltaY * 0.8));
        viewStart = anchor - (double) e.x / juce::jmax (1, getWidth()) * newLen;
        viewLen = newLen;
    }
    clampView();
    repaint();
}

void WaveformView::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    const int n = proc.getSample().getNumSamples();
    if (n == 0 || scaleFactor <= 0.f) return;

    const double anchor = xToSample (e.x);
    const double newLen = juce::jlimit (juce::jmin (64.0, (double) n), (double) n, viewLen / (double) scaleFactor);
    viewStart = anchor - (double) e.x / juce::jmax (1, getWidth()) * newLen;
    viewLen = newLen;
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
