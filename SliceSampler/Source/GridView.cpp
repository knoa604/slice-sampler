#include "GridView.h"
#include "Look.h"
#include <cmath>

using Cell  = SliceSamplerProcessor::Cell;
using Slice = SliceSamplerProcessor::Slice;

namespace
{
    constexpr int kOut   = SliceSamplerProcessor::outLane;
    constexpr int kBanks = SliceSamplerProcessor::numSlots;
}

GridView::GridView (SliceSamplerProcessor& p, Mode m) : proc (p), mode (m)
{
    setWantsKeyboardFocus (true);
    startTimerHz (30);
}

void GridView::timerCallback()
{
    const int g = proc.gridVersion.load(), s = proc.sliceVersion.load();
    const int play = proc.playStep.load(), slot = proc.getActiveSlot();
    if (g != seenGrid || s != seenSlices || play != seenPlay || slot != seenSlot)
    {
        seenGrid = g; seenSlices = s; seenPlay = play; seenSlot = slot;
        repaint();
    }
}

void GridView::setDropStep (int step)
{
    if (step == dropStep) return;
    dropStep = step;
    repaint();
}

//==============================================================================
// Geometry: banks = three thin rows of 32 slots; loop = step numbers + one wide row with a column per step
//==============================================================================
float GridView::loopTop() const  { return stepHeaderH; }
float GridView::loopRowH() const { return juce::jmax (24.f, (float) getHeight() - stepHeaderH - 2.f); }

juce::Rectangle<float> GridView::cellRect (int lane, int step) const
{
    if (mode == Mode::loop)
    {
        const float cw = ((float) getWidth() - labelW) / (float) proc.getNumSteps();
        return { labelW + (float) step * cw + 1.f, loopTop() + 1.f, cw - 2.f, loopRowH() - 2.f };
    }
    const float cw = ((float) getWidth() - labelW) / (float) bankCols;
    return { labelW + (float) step * cw + 1.f, (float) lane * bankRowH + 1.f, cw - 2.f, bankRowH - 2.f };
}

bool GridView::cellAt (int x, int y, int& lane, int& step) const
{
    if ((float) x < labelW) return false;
    const float fx = (float) x - labelW, fy = (float) y;

    if (mode == Mode::loop)
    {
        if (fy < loopTop()) return false;
        lane = kOut;
        const int steps = proc.getNumSteps();
        step = (int) (fx / (((float) getWidth() - labelW) / (float) steps));
        return step >= 0 && step < steps;
    }

    lane = (int) (fy / bankRowH);
    step = (int) (fx / (((float) getWidth() - labelW) / (float) bankCols));
    return fy >= 0.f && lane >= 0 && lane < kBanks && step >= 0 && step < bankCols;
}

//==============================================================================
// Mini waveform cache
//==============================================================================
const GridView::Peaks& GridView::peaksFor (int slot, int sliceId, int start, int end, int buckets)
{
    const auto key = std::make_tuple (slot, sliceId, start, end, buckets, proc.loadCounter.load());
    const auto it = peakCache.find (key);
    if (it != peakCache.end()) return it->second;
    if (peakCache.size() > 600) peakCache.clear();

    Peaks p ((size_t) buckets, { 0.f, 0.f });
    const auto& buf = proc.getSample (slot);
    const int n = buf.getNumSamples();

    if (n > 0 && end > start && buf.getNumChannels() >= 2)
    {
        const float* L = buf.getReadPointer (0);
        const float* R = buf.getReadPointer (1);
        float peak = 0.f;

        for (int b = 0; b < buckets; ++b)
        {
            const int a = start + (int) ((double) (end - start) * b / buckets);
            const int e = juce::jmax (a + 1, start + (int) ((double) (end - start) * (b + 1) / buckets));
            const int stride = juce::jmax (1, (e - a) / 64);          // cap the work per bucket
            float lo = 0.f, hi = 0.f;
            for (int i = a; i < e && i < n; i += stride)
            {
                const float m = 0.5f * (L[i] + R[i]);
                lo = juce::jmin (lo, m);
                hi = juce::jmax (hi, m);
            }
            p[(size_t) b] = { lo, hi };
            peak = juce::jmax (peak, juce::jmax (-lo, hi));
        }
        if (peak > 1.0e-4f)
            for (auto& q : p) { q.first /= peak; q.second /= peak; }
    }
    return peakCache.emplace (key, std::move (p)).first->second;
}

//==============================================================================
// Painting
//==============================================================================
void GridView::paint (juce::Graphics& g)
{
    g.fillAll (look::waveBg);

    const int steps = proc.getNumSteps();
    const auto grid = proc.getGrid();
    std::vector<Slice> sl[kBanks];
    for (int s = 0; s < kBanks; ++s) sl[s] = proc.getSlices (s);
    const int activeSlot = proc.getActiveSlot();
    const int playStep = proc.playStep.load();

    // one filled cell: tinted in its slice's colour, with the slice's waveform and small readable tags
    auto drawCell = [&] (const juce::Rectangle<float>& r, const Cell& c, bool isLoop)
    {
        const auto& v = sl[juce::jlimit (0, kBanks - 1, c.slot)];
        int idx = -1;
        for (size_t k = 0; k < v.size(); ++k) if (v[k].id == c.sliceId) { idx = (int) k; break; }
        const Slice* sp = idx >= 0 ? &v[(size_t) idx] : nullptr;
        const auto col = idx >= 0 ? look::sliceColour (c.slot, idx) : look::slot (c.slot);

        g.setColour (col.withAlpha (isLoop ? 0.22f + 0.38f * c.vel : 0.30f));    // in the multi lane, velocity = tint strength
        g.fillRoundedRectangle (r, 3.f);

        if (sp != nullptr && sp->end > sp->start)
        {
            // sample, slice and cell reverse cancel in pairs, exactly as in playback
            const bool backwards = isLoop && (((proc.isSampleReversed (c.slot) ? 1 : 0) ^ (sp->reverse ? 1 : 0) ^ (c.rev ? 1 : 0)) != 0);
            const int reps = isLoop ? juce::jlimit (1, 8, c.retrig) : 1;          // a repeat count shows the slice repeated
            const float repW = r.getWidth() / (float) reps;
            const int buckets = juce::jmax (3, (int) repW);
            const auto& pk = peaksFor (c.slot, c.sliceId, sp->start, sp->end, buckets);

            const float midY = r.getCentreY();
            const float amp = (isLoop ? 0.4f + 0.6f * c.vel : 1.f) * (r.getHeight() * 0.5f - 2.f);
            const float colW = juce::jmax (1.f, repW / (float) buckets);

            for (int rep = 0; rep < reps; ++rep)
            {
                const float x0 = r.getX() + (float) rep * repW;
                g.setColour (col.brighter (0.7f).withAlpha (0.95f));
                for (int b = 0; b < buckets; ++b)
                {
                    const auto& q = pk[(size_t) (backwards ? buckets - 1 - b : b)];
                    const float x = x0 + repW * (float) b / (float) buckets;
                    const float y1 = midY - q.second * amp, y2 = midY - q.first * amp;
                    g.fillRect (x, y1, colW, juce::jmax (1.f, y2 - y1));
                }
                if (rep > 0)
                {
                    g.setColour (juce::Colours::white.withAlpha (0.35f));
                    g.drawVerticalLine ((int) x0, r.getY() + 2.f, r.getBottom() - 2.f);
                }
            }
        }

        auto tag = [&] (const juce::String& text, bool right, bool bottom)
        {
            if (text.isEmpty()) return;
            g.setFont (juce::Font (10.f, juce::Font::bold));
            const float w = juce::jmin (r.getWidth() - 4.f, g.getCurrentFont().getStringWidthFloat (text) + 6.f);
            if (w < 8.f) return;
            const float x = right ? r.getRight() - w - 2.f : r.getX() + 2.f;
            const float y = bottom ? r.getBottom() - 13.f : r.getY() + 1.f;
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRoundedRectangle (x, y, w, 12.f, 2.f);
            g.setColour (juce::Colours::white);
            g.drawText (text, juce::Rectangle<float> (x, y, w, 12.f), juce::Justification::centred, false);
        };

        tag (isLoop ? look::slotLetter (c.slot) + (idx >= 0 ? juce::String (idx + 1) : juce::String ("?"))
                    : (idx >= 0 ? juce::String (idx + 1) : juce::String ("?")), false, false);

        if (isLoop)
        {
            juce::String marks;
            if (c.rev) marks += "R";
            if (c.retrig > 1) marks += (marks.isEmpty() ? "" : " ") + juce::String ("x") + juce::String (c.retrig);
            tag (marks, true, false);
            if (c.semis != 0) tag ((c.semis > 0 ? "+" : "") + juce::String (c.semis), true, true);
        }
    };

    if (mode == Mode::banks)
    {
        // ---- the three banks ----
        for (int lane = 0; lane < kBanks; ++lane)
        {
            const auto laneCol = look::slot (lane);
            const bool loaded = proc.isSlotLoaded (lane);

            const juce::Rectangle<float> lr (2.f, (float) lane * bankRowH + 1.f, labelW - 6.f, bankRowH - 2.f);
            g.setColour (lane == activeSlot ? laneCol.withAlpha (0.30f) : juce::Colours::white.withAlpha (0.05f));
            g.fillRoundedRectangle (lr, 3.f);
            g.setColour (loaded ? laneCol : look::dim.withAlpha (0.6f));
            g.setFont (juce::Font (15.f, juce::Font::bold));
            g.drawText (look::slotLetter (lane), lr.withWidth (20.f).translated (3.f, 0.f), juce::Justification::centred, false);
            g.setFont (juce::Font (10.f));
            g.setColour (loaded ? juce::Colours::white.withAlpha (0.8f) : look::dim.withAlpha (0.6f));
            g.drawText (loaded ? proc.getSlotName (lane) : juce::String ("(empty)"),
                        lr.withTrimmedLeft (24.f).reduced (1.f, 0.f), juce::Justification::centredLeft, true);

            for (int step = 0; step < bankCols; ++step)
            {
                const auto r = cellRect (lane, step);
                const auto& c = grid[(size_t) lane][(size_t) step];

                g.setColour (juce::Colours::white.withAlpha (0.035f));
                g.fillRoundedRectangle (r, 3.f);
                if (c.filled()) drawCell (r, c, false);

                if (lane == selLane && step == selStep)
                {
                    g.setColour (juce::Colours::white);
                    g.drawRoundedRectangle (r, 3.f, 1.5f);
                }
            }
        }

        if (dragActive && dragToLane >= 0 && dragToLane < kBanks)
        {
            g.setColour (look::marker);
            g.drawRoundedRectangle (cellRect (dragToLane, dragToStep), 3.f, 2.f);
        }
        return;
    }

    // ---- the multi lane ----
    const float cw = ((float) getWidth() - labelW) / (float) steps;

    g.setFont (juce::Font (10.f));
    for (int i = 0; i < steps; ++i)
    {
        g.setColour (i % 4 == 0 ? juce::Colours::white.withAlpha (0.7f) : look::dim.withAlpha (0.6f));
        g.drawText (juce::String (i + 1), juce::Rectangle<float> (labelW + (float) i * cw, 0.f, cw, stepHeaderH),
                    juce::Justification::centred, false);
    }

    {
        const juce::Rectangle<float> lr (2.f, loopTop() + 1.f, labelW - 6.f, loopRowH() - 2.f);
        g.setColour (look::loopCol.withAlpha (0.14f));
        g.fillRoundedRectangle (lr, 3.f);
        g.setColour (look::loopCol);
        g.setFont (juce::Font (15.f, juce::Font::bold));
        g.drawText ("MULTI", lr.withHeight (lr.getHeight() * 0.6f), juce::Justification::centred, false);
        g.setFont (juce::Font (10.f));
        g.setColour (look::dim);
        g.drawText ("plays", lr.withTrimmedTop (lr.getHeight() * 0.55f), juce::Justification::centredTop, false);
    }

    for (int step = 0; step < steps; ++step)
    {
        const auto r = cellRect (kOut, step);
        const auto& c = grid[(size_t) kOut][(size_t) step];

        g.setColour (((step / 4) % 2 == 0) ? juce::Colour (0xff1c2026) : juce::Colour (0xff171a1f));
        g.fillRoundedRectangle (r, 3.f);
        if (c.filled()) drawCell (r, c, true);

        if (kOut == selLane && step == selStep)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (r, 3.f, 1.5f);
        }
    }

    if (playStep >= 0 && playStep < steps)
    {
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillRect (juce::Rectangle<float> (labelW + (float) playStep * cw, loopTop(), cw, loopRowH()));
    }

    // a bank cell is being dragged over this lane, or a cell is being moved inside it
    if (dropStep >= 0 && dropStep < steps)
    {
        g.setColour (look::marker);
        g.drawRoundedRectangle (cellRect (kOut, dropStep), 3.f, 2.f);
    }
    if (dragActive && dragToLane == kOut && dragToStep >= 0 && dragToStep < steps)
    {
        g.setColour (look::marker);
        g.drawRoundedRectangle (cellRect (kOut, dragToStep), 3.f, 2.f);
    }
}

void GridView::audition (int slot, int sliceIdx, int semis)
{
    previewSlot = slot;
    previewSliceIdx = sliceIdx;
    proc.previewSlice (slot, sliceIdx, semis, true);
}

//==============================================================================
// Mouse + keys
//==============================================================================
void GridView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();

    // row label: pick that sample
    if ((float) e.x < labelW)
    {
        if (mode == Mode::banks && e.y >= 0 && (float) e.y < (float) kBanks * bankRowH)
            proc.setActiveSlot (juce::jlimit (0, kBanks - 1, (int) ((float) e.y / bankRowH)));
        repaint();
        return;
    }

    int lane, step;
    if (! cellAt (e.x, e.y, lane, step)) return;
    selLane = lane; selStep = step;
    const bool isLoop = mode == Mode::loop;
    if (! isLoop) proc.setActiveSlot (lane);           // a bank row IS its sample

    const auto grid = proc.getGrid();
    const Cell c = grid[(size_t) lane][(size_t) step];

    // remove / clear
    if (e.mods.isPopupMenu() || e.mods.isCommandDown())
    {
        proc.setCell (lane, step, Cell());
        repaint();
        return;
    }

    // empty cell (or Shift-click): use the slice currently selected in the waveform
    if (! c.filled() || e.mods.isShiftDown())
    {
        const int slot = isLoop ? proc.getActiveSlot() : lane;
        const auto sl = proc.getSlices (slot);
        const int sel = proc.getSelected (slot);

        if (proc.isSlotLoaded (slot) && sel >= 0 && sel < (int) sl.size())
        {
            const int id = sl[(size_t) sel].id;

            if (! isLoop)
            {
                const int existing = proc.findInBank (slot, id);            // a bank never holds the same slice twice
                if (existing >= 0 && existing != step)
                    selStep = existing;
                else
                {
                    Cell n;
                    n.slot = slot;
                    n.sliceId = id;
                    proc.setCell (lane, step, n);
                }
                audition (slot, sel, 0);
            }
            else
            {
                proc.addToBank (slot, id);                                  // the bank = the slices in use
                Cell n = c.filled() ? c : Cell();                           // overwriting keeps pitch + velocity
                n.slot = slot;
                n.sliceId = id;
                proc.setCell (lane, step, n);
                audition (slot, sel, n.semis);
            }
        }
        repaint();
        return;
    }

    // filled cell: jump the waveform to its slice, audition it, and get ready to drag
    const auto slv = proc.getSlices (c.slot);
    int idx = -1;
    for (size_t i = 0; i < slv.size(); ++i) if (slv[i].id == c.sliceId) { idx = (int) i; break; }

    if (idx >= 0)
    {
        proc.setActiveSlot (c.slot);
        proc.setSelected (idx);
        audition (c.slot, idx, isLoop ? c.semis : 0);
    }

    dragActive = true;
    dragFromLane = lane;
    dragFromStep = dragToStep = step;
    dragToLane = -1;
    repaint();
}

void GridView::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragActive) return;

    dragToLane = -1;
    if (peer != nullptr) peer->setDropStep (-1);

    int lane, step;
    if (cellAt (e.x, e.y, lane, step))
    {
        // a bank cell can move inside its own bank; a multi lane cell can move inside the multi lane
        if (mode == Mode::loop || lane == dragFromLane) { dragToLane = lane; dragToStep = step; }
    }
    else if (mode == Mode::banks && peer != nullptr)
    {
        // dragged out of the banks: is it over the multi lane?
        const auto pe = e.getEventRelativeTo (peer);
        int pl, ps;
        if (peer->cellAt (pe.x, pe.y, pl, ps))
        {
            dragToLane = kOut;
            dragToStep = ps;
            peer->setDropStep (ps);
        }
    }
    repaint();
}

void GridView::mouseUp (const juce::MouseEvent& e)
{
    if (previewSliceIdx >= 0)
    {
        proc.previewSlice (previewSlot, previewSliceIdx, 0, false);
        previewSliceIdx = -1;
    }
    if (peer != nullptr) peer->setDropStep (-1);

    if (dragActive && e.getDistanceFromDragStart() > 6 && dragToLane >= 0
        && (dragToLane != dragFromLane || dragToStep != dragFromStep))
    {
        auto grid = proc.getGrid();
        const Cell from = grid[(size_t) dragFromLane][(size_t) dragFromStep];

        if (mode == Mode::banks && dragToLane == kOut)
        {
            Cell n;                                        // bank -> multi lane: always a copy, the bank keeps its slice
            n.slot = from.slot;
            n.sliceId = from.sliceId;
            grid[(size_t) kOut][(size_t) dragToStep] = n;
        }
        else
        {
            grid[(size_t) dragToLane][(size_t) dragToStep] = from;
            const bool copy = e.mods.isAltDown() && mode == Mode::loop;     // banks never hold duplicates
            if (! copy) grid[(size_t) dragFromLane][(size_t) dragFromStep] = Cell();
        }
        proc.setGrid (grid);

        if (mode == Mode::loop) { selLane = dragToLane; selStep = dragToStep; }
        else if (dragToLane < kBanks) { selLane = dragToLane; selStep = dragToStep; }
    }

    dragActive = false;
    dragToLane = -1;
    repaint();
    if (peer != nullptr) peer->repaint();
}

void GridView::nudgeCell (int step, int semisDelta, float velDelta, int retrigDelta, bool flipReverse)
{
    auto grid = proc.getGrid();
    Cell c = grid[(size_t) kOut][(size_t) step];
    if (! c.filled()) return;

    c.semis  = juce::jlimit (-24, 24, c.semis + semisDelta);
    c.vel    = juce::jlimit (0.05f, 1.0f, c.vel + velDelta);
    c.retrig = juce::jlimit (1, 8, c.retrig + retrigDelta);
    if (flipReverse) c.rev = ! c.rev;
    proc.setCell (kOut, step, c);
}

void GridView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    int lane, step;
    if (mode != Mode::loop || ! cellAt (e.x, e.y, lane, step)) return;        // pitch / velocity / repeats live on the multi lane

    wheelAccum += (w.deltaY != 0.f ? w.deltaY : w.deltaX);
    if (std::abs (wheelAccum) < 0.1f) return;
    const int dir = wheelAccum > 0 ? 1 : -1;
    wheelAccum = 0.f;

    if (e.mods.isShiftDown())    nudgeCell (step, 0, 0.05f * (float) dir);
    else if (e.mods.isAltDown()) nudgeCell (step, 0, 0.f, dir);
    else                         nudgeCell (step, dir, 0.f);
    repaint();
}

// Arrow keys only edit a cell while a multi-lane cell is selected; otherwise they fall through to the editor,
// where Left/Right step through the slices and Up/Down through the sample platters.
bool GridView::keyPressed (const juce::KeyPress& k)
{
    if (selStep < 0) return false;

    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        proc.setCell (selLane, selStep, Cell());
        repaint();
        return true;
    }

    if (mode != Mode::loop) return false;

    if (k == juce::KeyPress::escapeKey) { selStep = -1; repaint(); return true; }   // back to arrow-key navigation

    if (k == juce::KeyPress::upKey)    { nudgeCell (selStep, 1, 0.f);       repaint(); return true; }
    if (k == juce::KeyPress::downKey)  { nudgeCell (selStep, -1, 0.f);      repaint(); return true; }
    if (k == juce::KeyPress::rightKey) { nudgeCell (selStep, 0, 0.f, 1);    repaint(); return true; }
    if (k == juce::KeyPress::leftKey)  { nudgeCell (selStep, 0, 0.f, -1);   repaint(); return true; }
    if (k.getTextCharacter() == 'r' || k.getTextCharacter() == 'R')
    {
        nudgeCell (selStep, 0, 0.f, 0, true);
        repaint();
        return true;
    }
    return false;
}
