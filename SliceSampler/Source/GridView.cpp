#include "GridView.h"
#include "Look.h"
#include <cmath>

using Cell = SliceSamplerProcessor::Cell;

GridView::GridView (SliceSamplerProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true);
    startTimerHz (30);
}

int GridView::getSelectedLane() const { return proc.getActiveSlot(); }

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

juce::Rectangle<float> GridView::cellRect (int lane, int step) const
{
    const int steps = proc.getNumSteps();
    const float cw = ((float) getWidth() - labelW) / (float) steps;
    const float lh = ((float) getHeight() - headerH) / (float) SliceSamplerProcessor::numLanes;
    return { labelW + step * cw + 1.f, headerH + lane * lh + 1.f, cw - 2.f, lh - 2.f };
}

bool GridView::cellAt (int x, int y, int& lane, int& step) const
{
    if ((float) x < labelW || (float) y < headerH) return false;
    const int steps = proc.getNumSteps();
    const float cw = ((float) getWidth() - labelW) / (float) steps;
    const float lh = ((float) getHeight() - headerH) / (float) SliceSamplerProcessor::numLanes;
    step = (int) (((float) x - labelW) / cw);
    lane = (int) (((float) y - headerH) / lh);
    return step >= 0 && step < steps && lane >= 0 && lane < SliceSamplerProcessor::numLanes;
}

void GridView::paint (juce::Graphics& g)
{
    g.fillAll (look::waveBg);

    const int steps = proc.getNumSteps();
    const auto grid = proc.getGrid();
    std::vector<SliceSamplerProcessor::Slice> sl[SliceSamplerProcessor::numSlots];
    for (int s = 0; s < SliceSamplerProcessor::numSlots; ++s) sl[s] = proc.getSlices (s);

    const float cw = ((float) getWidth() - labelW) / (float) steps;
    const float lh = ((float) getHeight() - headerH) / (float) SliceSamplerProcessor::numLanes;
    const int playStep = proc.playStep.load();
    const int activeLane = proc.getActiveSlot();

    // step numbers
    g.setFont (juce::Font (10.f));
    for (int i = 0; i < steps; ++i)
    {
        g.setColour (i % 4 == 0 ? juce::Colours::white.withAlpha (0.7f) : look::dim.withAlpha (0.6f));
        g.drawText (juce::String (i + 1), juce::Rectangle<float> (labelW + i * cw, 0.f, cw, headerH),
                    juce::Justification::centred, false);
    }

    for (int lane = 0; lane < SliceSamplerProcessor::numLanes; ++lane)
    {
        const auto laneCol = look::slot (lane);
        const bool loaded = proc.isSlotLoaded (lane);

        // lane label: the sample's letter + file name
        const juce::Rectangle<float> lr (2.f, headerH + lane * lh + 1.f, labelW - 6.f, lh - 2.f);
        g.setColour (lane == activeLane ? laneCol.withAlpha (0.30f) : juce::Colours::white.withAlpha (0.05f));
        g.fillRoundedRectangle (lr, 3.f);
        g.setColour (loaded ? laneCol : look::dim.withAlpha (0.6f));
        g.setFont (juce::Font (15.f, juce::Font::bold));
        g.drawText (look::slotLetter (lane), lr.withWidth (20.f).translated (3.f, 0.f), juce::Justification::centred, false);
        g.setFont (juce::Font (10.f));
        g.setColour (loaded ? juce::Colours::white.withAlpha (0.8f) : look::dim.withAlpha (0.6f));
        g.drawText (loaded ? proc.getSlotName (lane) : juce::String ("(empty)"),
                    lr.withTrimmedLeft (24.f).reduced (1.f, 0.f), juce::Justification::centredLeft, true);

        for (int step = 0; step < steps; ++step)
        {
            const auto r = cellRect (lane, step);
            const auto& c = grid[(size_t) lane][(size_t) step];

            g.setColour (((step / 4) % 2 == 0) ? juce::Colour (0xff1c2026) : juce::Colour (0xff171a1f));
            g.fillRoundedRectangle (r, 3.f);

            if (c.filled())
            {
                int idx = -1;
                const auto& v = sl[juce::jlimit (0, SliceSamplerProcessor::numSlots - 1, c.slot)];
                for (size_t i = 0; i < v.size(); ++i) if (v[i].id == c.sliceId) { idx = (int) i; break; }

                g.setColour (look::slot (c.slot).withAlpha (0.35f + 0.65f * c.vel));
                g.fillRoundedRectangle (r, 3.f);

                g.setColour (juce::Colours::black.withAlpha (0.85f));
                g.setFont (juce::Font (juce::jmin (13.f, r.getHeight() * 0.5f), juce::Font::bold));
                g.drawText (look::slotLetter (c.slot) + (idx >= 0 ? juce::String (idx + 1) : juce::String ("?")),
                            r, juce::Justification::centred, false);

                g.setFont (juce::Font (10.f));
                if (c.semis != 0)
                    g.drawText ((c.semis > 0 ? "+" : "") + juce::String (c.semis),
                                r.reduced (3.f, 1.f), juce::Justification::bottomRight, false);

                juce::String marks;
                if (c.rev) marks += "R";
                if (c.retrig > 1) marks += (marks.isEmpty() ? "" : " ") + juce::String ("x") + juce::String (c.retrig);
                if (marks.isNotEmpty())
                    g.drawText (marks, r.reduced (3.f, 1.f), juce::Justification::topLeft, false);
            }

            if (lane == selLane && step == selStep)
            {
                g.setColour (juce::Colours::white);
                g.drawRoundedRectangle (r, 3.f, 1.5f);
            }
        }
    }

    // playhead
    if (playStep >= 0 && playStep < steps)
    {
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillRect (juce::Rectangle<float> (labelW + playStep * cw, headerH, cw, (float) getHeight() - headerH));
    }

    // drag target (always inside the lane the cell came from)
    if (dragActive && dragToStep >= 0 && dragToStep < steps)
    {
        g.setColour (look::marker);
        g.drawRoundedRectangle (cellRect (dragFromLane, dragToStep), 3.f, 2.f);
    }
}

void GridView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();

    // lane label: pick that sample
    if ((float) e.x < labelW)
    {
        const float lh = ((float) getHeight() - headerH) / (float) SliceSamplerProcessor::numLanes;
        if ((float) e.y >= headerH)
            proc.setActiveSlot (juce::jlimit (0, SliceSamplerProcessor::numLanes - 1, (int) (((float) e.y - headerH) / lh)));
        repaint();
        return;
    }

    int lane, step;
    if (! cellAt (e.x, e.y, lane, step)) return;
    selLane = lane; selStep = step;
    proc.setActiveSlot (lane);                         // a lane IS its sample, so the sample becomes the active one

    const auto grid = proc.getGrid();
    const Cell c = grid[(size_t) lane][(size_t) step];

    // clear
    if (e.mods.isPopupMenu() || e.mods.isCommandDown())
    {
        proc.setCell (lane, step, Cell());
        repaint();
        return;
    }

    // place this sample's selected slice
    if (! c.filled() || e.mods.isShiftDown())
    {
        const auto sl = proc.getSlices (lane);
        const int sel = proc.getSelected (lane);
        if (proc.isSlotLoaded (lane) && sel >= 0 && sel < (int) sl.size())
        {
            Cell n = c.filled() ? c : Cell();      // overwriting keeps the cell's pitch + velocity
            n.slot = lane;
            n.sliceId = sl[(size_t) sel].id;
            proc.setCell (lane, step, n);

            previewSlot = lane; previewSliceIdx = sel;
            proc.previewSlice (previewSlot, previewSliceIdx, n.semis, true);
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
        proc.setSelected (idx);
        previewSlot = c.slot; previewSliceIdx = idx;
        proc.previewSlice (previewSlot, previewSliceIdx, c.semis, true);
    }

    dragActive = true;
    dragFromLane = lane;
    dragFromStep = dragToStep = step;
    repaint();
}

void GridView::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragActive) return;

    // only the step matters: a cell can't leave its lane
    const int steps = proc.getNumSteps();
    const float cw = ((float) getWidth() - labelW) / (float) steps;
    dragToStep = juce::jlimit (0, steps - 1, (int) (((float) e.x - labelW) / cw));
    repaint();
}

void GridView::mouseUp (const juce::MouseEvent& e)
{
    if (previewSliceIdx >= 0)
    {
        proc.previewSlice (previewSlot, previewSliceIdx, 0, false);
        previewSliceIdx = -1;
    }

    if (dragActive && e.getDistanceFromDragStart() > 6 && dragToStep >= 0 && dragToStep != dragFromStep)
    {
        auto grid = proc.getGrid();
        auto& from = grid[(size_t) dragFromLane][(size_t) dragFromStep];
        grid[(size_t) dragFromLane][(size_t) dragToStep] = from;
        if (! e.mods.isAltDown()) from = Cell();            // Alt/Option = copy instead of move
        proc.setGrid (grid);
        selLane = dragFromLane; selStep = dragToStep;
    }

    dragActive = false;
    repaint();
}

void GridView::nudgeCell (int lane, int step, int semisDelta, float velDelta, int retrigDelta, bool flipReverse)
{
    auto grid = proc.getGrid();
    Cell c = grid[(size_t) lane][(size_t) step];
    if (! c.filled()) return;

    c.semis  = juce::jlimit (-24, 24, c.semis + semisDelta);
    c.vel    = juce::jlimit (0.05f, 1.0f, c.vel + velDelta);
    c.retrig = juce::jlimit (1, 8, c.retrig + retrigDelta);
    if (flipReverse) c.rev = ! c.rev;
    proc.setCell (lane, step, c);
}

void GridView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    int lane, step;
    if (! cellAt (e.x, e.y, lane, step)) return;

    wheelAccum += (w.deltaY != 0.f ? w.deltaY : w.deltaX);
    if (std::abs (wheelAccum) < 0.1f) return;
    const int dir = wheelAccum > 0 ? 1 : -1;
    wheelAccum = 0.f;

    if (e.mods.isShiftDown())    nudgeCell (lane, step, 0, 0.05f * (float) dir);
    else if (e.mods.isAltDown()) nudgeCell (lane, step, 0, 0.f, dir);
    else                         nudgeCell (lane, step, dir, 0.f);
    repaint();
}

bool GridView::keyPressed (const juce::KeyPress& k)
{
    if (selStep < 0) return false;

    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        proc.setCell (selLane, selStep, Cell());
        repaint();
        return true;
    }
    if (k == juce::KeyPress::upKey)    { nudgeCell (selLane, selStep, 1, 0.f);       repaint(); return true; }
    if (k == juce::KeyPress::downKey)  { nudgeCell (selLane, selStep, -1, 0.f);      repaint(); return true; }
    if (k == juce::KeyPress::rightKey) { nudgeCell (selLane, selStep, 0, 0.f, 1);    repaint(); return true; }
    if (k == juce::KeyPress::leftKey)  { nudgeCell (selLane, selStep, 0, 0.f, -1);   repaint(); return true; }
    if (k.getTextCharacter() == 'r' || k.getTextCharacter() == 'R')
    {
        nudgeCell (selLane, selStep, 0, 0.f, 0, true);
        repaint();
        return true;
    }
    return false;
}
