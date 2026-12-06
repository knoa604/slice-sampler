#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
    constexpr float  kDivisionsPerBeat[] = { 0.25f, 0.5f, 1.f, 2.f, 4.f }; // bar, 1/2, 1/4, 1/8, 1/16
    constexpr double kStepsPerBeat[]     = { 1.0, 2.0, 4.0, 8.0 };         // grid rate: 1/4, 1/8, 1/16, 1/32
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout SliceSamplerProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;

    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gain", 1 }, "Gain",
           NormalisableRange<float> (-24.f, 12.f, 0.1f), 0.f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 }, "Attack",
           NormalisableRange<float> (0.5f, 500.f, 0.01f, 0.35f), 1.f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release",
           NormalisableRange<float> (1.f, 3000.f, 0.01f, 0.35f), 30.f));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Trigger",
           StringArray { "One-shot", "Gate" }, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "choke", 1 }, "Mono choke", false));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "startNote", 1 }, "Map start", 0, 96, 36));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "sensitivity", 1 }, "Sensitivity",
           NormalisableRange<float> (0.f, 1.f, 0.001f), 0.5f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "bpm", 1 }, "BPM",
           NormalisableRange<float> (40.f, 300.f, 0.01f), 120.f));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "division", 1 }, "Division",
           StringArray { "1 bar", "1/2 note", "1/4 (beat)", "1/8", "1/16" }, 2));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "playMode", 1 }, "Play mode",
           StringArray { "Chop", "Pitched" }, 0));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "rootNote", 1 }, "Root note", 0, 127, 60));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "loop", 1 }, "Loop (pitched)", false));

    for (int i = 0; i < numSlots; ++i)
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pitch" + String (i), 1 },
               "Sample pitch " + String::charToString ((juce_wchar) ('A' + i)),
               NormalisableRange<float> (-24.f, 24.f, 0.01f), 0.f));

    l.add (std::make_unique<AudioParameterBool> (ParameterID { "gridOn", 1 }, "Grid on", true));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "steps", 1 }, "Grid steps", 1, maxSteps, 16));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "rate", 1 }, "Grid rate",
           StringArray { "1/4", "1/8", "1/16", "1/32" }, 2));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "swing", 1 }, "Swing",
           NormalisableRange<float> (0.f, 1.f, 0.001f), 0.f));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "seqTempo", 1 }, "Internal tempo",
           NormalisableRange<float> (40.f, 300.f, 0.01f), 120.f));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "laneChoke", 1 }, "Lane choke", true));
    return l;
}

SliceSamplerProcessor::SliceSamplerProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    formatManager.registerBasicFormats();

    pGain      = apvts.getRawParameterValue ("gain");
    pAttack    = apvts.getRawParameterValue ("attack");
    pRelease   = apvts.getRawParameterValue ("release");
    pMode      = apvts.getRawParameterValue ("mode");
    pChoke     = apvts.getRawParameterValue ("choke");
    pStartNote = apvts.getRawParameterValue ("startNote");
    pSens      = apvts.getRawParameterValue ("sensitivity");
    pBpm       = apvts.getRawParameterValue ("bpm");
    pDivision  = apvts.getRawParameterValue ("division");
    pPlayMode  = apvts.getRawParameterValue ("playMode");
    pRoot      = apvts.getRawParameterValue ("rootNote");
    pLoop      = apvts.getRawParameterValue ("loop");
    pSwing     = apvts.getRawParameterValue ("swing");
    pSteps     = apvts.getRawParameterValue ("steps");
    pRate      = apvts.getRawParameterValue ("rate");
    pSeqTempo  = apvts.getRawParameterValue ("seqTempo");
    pGridOn    = apvts.getRawParameterValue ("gridOn");
    pLaneChoke = apvts.getRawParameterValue ("laneChoke");
    for (int i = 0; i < numSlots; ++i)
        pSamplePitch[i] = apvts.getRawParameterValue ("pitch" + juce::String (i));
}

void SliceSamplerProcessor::prepareToPlay (double sr, int)
{
    const juce::ScopedLock sl (dataLock);
    hostSampleRate = sr;
    for (auto& v : voices) v.active = false;
}

bool SliceSamplerProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

juce::AudioProcessorEditor* SliceSamplerProcessor::createEditor()
{
    return new SliceSamplerEditor (*this);
}

//==============================================================================
// Audio thread
//==============================================================================
void SliceSamplerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    keyboardState.processNextMidiBuffer (midi, 0, n, true);
    buffer.clear();

    const juce::ScopedTryLock lock (dataLock);
    if (! lock.isLocked())
    {
        activeMaskLo = 0; activeMaskHi = 0;
        return;
    }

    // Auditions coming from the UI
    while (previewFifo.getNumReady() > 0)
    {
        int s1, n1, s2, n2;
        previewFifo.prepareToRead (1, s1, n1, s2, n2);
        const PreviewEvent ev = n1 > 0 ? previewBuf[s1] : previewBuf[s2];
        previewFifo.finishedRead (n1 + n2);

        if (ev.slot < 0 || ev.slot >= numSlots) continue;
        auto& sd = slots[(size_t) ev.slot];
        if (ev.slice < 0 || ev.slice >= (int) sd.slices.size()) continue;

        const int note = 1000 + ev.slot * 128 + ev.slice;
        if (ev.on)
            startVoice (ev.slot, ev.slice, note, 0.8f,
                        sd.slices[(size_t) ev.slice].pitch + pSamplePitch[ev.slot]->load() + (float) ev.semis, -1);
        else
            releaseNote (note);
    }

    SeqEvent seqEvents[maxSeqEvents];
    int seqCount = 0;
    computeSequencerEvents (n, seqEvents, seqCount);

    int cursor = 0, seqIdx = 0;
    auto flushSeq = [&] (int upTo)
    {
        while (seqIdx < seqCount && seqEvents[seqIdx].offset <= upTo)
        {
            const auto ev = seqEvents[seqIdx++];
            const int off = juce::jmax (cursor, ev.offset);
            renderVoices (buffer, cursor, off - cursor);
            cursor = off;
            triggerCell (ev.lane, grid[(size_t) ev.lane][(size_t) ev.step]);
        }
    };

    for (const auto meta : midi)
    {
        const int pos = juce::jlimit (cursor, n, meta.samplePosition);
        flushSeq (pos);
        renderVoices (buffer, cursor, pos - cursor);
        cursor = pos;
        handleMidi (meta.getMessage());
    }
    flushSeq (n);
    renderVoices (buffer, cursor, n - cursor);

    // which slices of the visible sample are sounding (for the waveform highlight)
    juce::uint64 lo = 0, hi = 0;
    const int as = activeSlot.load();
    for (auto& v : voices)
    {
        if (! v.active || v.slice < 0 || v.slot != as) continue;
        if (v.slice < 64) lo |= (juce::uint64) 1 << v.slice;
        else              hi |= (juce::uint64) 1 << (v.slice - 64);
    }
    activeMaskLo = lo; activeMaskHi = hi;
}

void SliceSamplerProcessor::computeSequencerEvents (int n, SeqEvent* out, int& count)
{
    count = 0;
    bool running = false, followingHost = false;
    double ppq0 = 0.0, bpm = pSeqTempo->load();

    if (pGridOn->load() > 0.5f)
    {
        // The host wins whenever its transport is rolling...
        if (auto* ph = getPlayHead())
        {
            const auto pos = ph->getPosition();
            if (pos.hasValue() && pos->getIsPlaying())
            {
                const auto ppq = pos->getPpqPosition();
                if (ppq.hasValue())
                {
                    running = true; followingHost = true;
                    ppq0 = *ppq;
                    const auto b = pos->getBpm();
                    if (b.hasValue()) bpm = *b;
                }
            }
        }
        // ...otherwise the plugin's own Play button drives the grid.
        if (! running && internalRun.load())
        {
            if (! internalActive) { internalActive = true; internalPpq = 0.0; }
            running = true;
            ppq0 = internalPpq;
        }
    }

    if (! running || followingHost) internalActive = false;
    if (! running || bpm < 1.0)
    {
        playStep = -1;
        return;
    }

    const double ppqPerSample = bpm / 60.0 / hostSampleRate;
    const double ppq1 = ppq0 + n * ppqPerSample;
    const double spb = kStepsPerBeat[juce::jlimit (0, 3, (int) pRate->load())];
    const double swing = pSwing->load() * 0.5;      // odd steps are pushed late by up to half a step
    const int len = getNumSteps();

    const long long sFirst = (long long) std::floor (ppq0 * spb) - 1;
    const long long sLast  = (long long) std::floor (ppq1 * spb) + 1;

    for (long long s = sFirst; s <= sLast && count + numLanes <= maxSeqEvents; ++s)
    {
        const double t = ((double) s + ((s & 1) ? swing : 0.0)) / spb;
        if (t < ppq0 || t >= ppq1) continue;

        const int step = (int) (((s % len) + len) % len);
        const int offset = juce::jlimit (0, juce::jmax (0, n - 1), (int) ((t - ppq0) / ppqPerSample));

        for (int lane = 0; lane < numLanes; ++lane)
            if (grid[(size_t) lane][(size_t) step].filled())
                out[count++] = { offset, lane, step };
    }

    const long long sNow = (long long) std::floor (ppq0 * spb);
    playStep = (int) (((sNow % len) + len) % len);

    if (! followingHost) internalPpq += n * ppqPerSample;
}

void SliceSamplerProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
    {
        const int note = m.getNoteNumber();
        const int as = activeSlot.load();
        auto& sd = slots[(size_t) as];

        if (isPitchedMode())
        {
            // The selected slice of the active sample is played chromatically around the root note.
            int idx = sd.selected.load();
            if (idx < 0 || idx >= (int) sd.slices.size()) idx = sd.slices.empty() ? -1 : 0;
            if (idx >= 0)
                startVoice (as, idx, note, m.getFloatVelocity(),
                            sd.slices[(size_t) idx].pitch + pSamplePitch[as]->load() + (float) (note - getRootNote()), -1);
        }
        else
        {
            const int idx = sd.noteSlice[(size_t) note].load();
            if (idx >= 0 && idx < (int) sd.slices.size())
                startVoice (as, idx, note, m.getFloatVelocity(),
                            sd.slices[(size_t) idx].pitch + pSamplePitch[as]->load(), -1);
        }
    }
    else if (m.isNoteOff())
    {
        releaseNote (m.getNoteNumber());
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        for (auto& v : voices) v.active = false;
    }
}

void SliceSamplerProcessor::releaseNote (int note)
{
    const bool gate = pMode->load() > 0.5f;
    for (auto& v : voices)
        if (v.active && ! v.releasing && v.note == note && (gate || v.loop))
        {
            v.releasing = true;
            v.relStep = 1.0f / (float) juce::jmax (1.0, pRelease->load() * 0.001 * hostSampleRate);
        }
}

void SliceSamplerProcessor::startVoice (int slot, int sliceIdx, int note, float vel, float semis, int lane)
{
    auto& sd = slots[(size_t) slot];
    if (sd.buffer.getNumSamples() == 0 || sliceIdx < 0 || sliceIdx >= (int) sd.slices.size()) return;

    const auto& s = sd.slices[(size_t) sliceIdx];
    if (s.end - s.start < 2) return;

    const float fastRelease = 1.0f / (float) (0.004 * hostSampleRate);
    if (lane < 0 && pChoke->load() > 0.5f)
        for (auto& v : voices)
            if (v.active && ! v.releasing && v.lane < 0) { v.releasing = true; v.relStep = fastRelease; }
    if (lane >= 0 && pLaneChoke->load() > 0.5f)
        for (auto& v : voices)
            if (v.active && ! v.releasing && v.lane == lane) { v.releasing = true; v.relStep = fastRelease; }

    Voice* target = nullptr;
    for (auto& v : voices) if (! v.active) { target = &v; break; }
    if (target == nullptr) { target = &voices[stealIndex]; stealIndex = (stealIndex + 1) % maxVoices; }

    target->active = true;   target->releasing = false;
    target->note = note;     target->slot = slot;  target->slice = sliceIdx;  target->lane = lane;
    target->start = s.start; target->end = s.end;  target->pos = s.start;
    target->ratio = juce::jlimit (1.0 / 64.0, 64.0, std::pow (2.0, (double) semis / 12.0));
    target->loop = lane < 0 && isPitchedMode() && pLoop->load() > 0.5f;
    target->vel = vel;       target->env = 0.f;    target->relStep = 0.f;
}

void SliceSamplerProcessor::triggerCell (int lane, const Cell& c)
{
    if (! c.filled() || c.slot >= numSlots) return;
    const int idx = findSliceById (c.slot, c.sliceId);
    if (idx < 0) return;

    startVoice (c.slot, idx, -1, c.vel,
                slots[(size_t) c.slot].slices[(size_t) idx].pitch + pSamplePitch[c.slot]->load() + (float) c.semis,
                lane);
}

void SliceSamplerProcessor::renderVoices (juce::AudioBuffer<float>& out, int start, int num)
{
    if (num <= 0) return;

    const float gain    = juce::Decibels::decibelsToGain (pGain->load());
    const float atkStep = 1.0f / (float) juce::jmax (1.0, pAttack->load() * 0.001 * hostSampleRate);

    float* oL = out.getWritePointer (0, start);
    float* oR = out.getNumChannels() > 1 ? out.getWritePointer (1, start) : nullptr;

    for (auto& v : voices)
    {
        if (! v.active) continue;

        auto& sd = slots[(size_t) v.slot];
        const int total = sd.buffer.getNumSamples();
        if (total == 0) { v.active = false; continue; }

        const float* sL = sd.buffer.getReadPointer (0);
        const float* sR = sd.buffer.getReadPointer (1);
        const double inc = (sd.sampleRate / hostSampleRate) * v.ratio;
        const float fadeLen = (float) (48.0 * inc);    // tiny fade at the slice end to avoid clicks

        for (int i = 0; i < num; ++i)
        {
            if (v.pos >= v.end)
            {
                if (v.loop)
                {
                    v.pos -= (v.end - v.start);
                    if (v.pos < v.start || v.pos >= v.end) v.pos = v.start;
                }
                else { v.active = false; break; }
            }

            if (v.releasing)
            {
                v.env -= v.relStep;
                if (v.env <= 0.f) { v.active = false; break; }
            }
            else if (v.env < 1.f)
                v.env = juce::jmin (1.f, v.env + atkStep);

            const int   i0 = juce::jmin ((int) v.pos, total - 1);
            const int   i1 = juce::jmin (i0 + 1, total - 1);
            const float f  = (float) (v.pos - i0);
            const float l  = sL[i0] + f * (sL[i1] - sL[i0]);
            const float r  = sR[i0] + f * (sR[i1] - sR[i0]);

            const float endFade = v.loop ? 1.f : juce::jmin (1.f, (float) (v.end - v.pos) / fadeLen);
            const float g = v.env * endFade * v.vel * gain;

            oL[i] += l * g;
            if (oR != nullptr) oR[i] += r * g;

            v.pos += inc;
        }
    }
}

//==============================================================================
// Sample slots
//==============================================================================
void SliceSamplerProcessor::setActiveSlot (int slot)
{
    activeSlot = juce::jlimit (0, numSlots - 1, slot);
    ++sliceVersion;
}

bool SliceSamplerProcessor::loadFileIntoSlot (int slot, const juce::File& file)
{
    if (slot < 0 || slot >= numSlots) return false;

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > 0x3fffffff)
        return false;

    const int len = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> tmp (2, len);
    tmp.clear();
    reader->read (&tmp, 0, len, 0, true, reader->numChannels > 1);
    if (reader->numChannels == 1)
        tmp.copyFrom (1, 0, tmp, 0, 0, len);

    {
        const juce::ScopedLock sl (dataLock);
        auto& sd = slots[(size_t) slot];
        sd.buffer = std::move (tmp);
        sd.sampleRate = reader->sampleRate;
        sd.file = file;
        sd.slices.clear();
        sd.selected = 0;
        for (auto& v : voices) v.active = false;
        commitLocked (slot);          // also removes this sample's old cells from the grid
    }

    ++loadCounter;
    sliceByTransientsFor (slot);
    return true;
}

void SliceSamplerProcessor::unloadSlot (int slot)
{
    if (slot < 0 || slot >= numSlots) return;
    {
        const juce::ScopedLock sl (dataLock);
        auto& sd = slots[(size_t) slot];
        for (auto& v : voices) v.active = false;
        sd.buffer.setSize (0, 0);
        sd.file = juce::File();
        sd.slices.clear();
        sd.selected = 0;
        commitLocked (slot);
    }
    ++loadCounter;
}

//==============================================================================
// Slices
//==============================================================================
int SliceSamplerProcessor::findSliceById (int slot, int id) const
{
    const auto& sl = slots[(size_t) slot].slices;
    for (size_t i = 0; i < sl.size(); ++i)
        if (sl[i].id == id) return (int) i;
    return -1;
}

void SliceSamplerProcessor::pruneGridLocked()
{
    bool changed = false;
    for (auto& lane : grid)
        for (auto& c : lane)
            if (c.filled() && (c.slot >= numSlots
                               || slots[(size_t) c.slot].buffer.getNumSamples() == 0
                               || findSliceById (c.slot, c.sliceId) < 0))
            {
                c = Cell();
                changed = true;
            }
    if (changed) ++gridVersion;
}

void SliceSamplerProcessor::commitLocked (int slot)
{
    auto& sd = slots[(size_t) slot];
    sd.numSlices = (int) sd.slices.size();
    sd.selected = juce::jlimit (-1, (int) sd.slices.size() - 1, sd.selected.load());

    for (auto& a : sd.noteSlice) a.store (-1);
    for (size_t i = 0; i < sd.slices.size(); ++i)
        if (sd.slices[i].key >= 0 && sd.slices[i].key <= 127)
            sd.noteSlice[(size_t) sd.slices[i].key].store ((int) i);

    pruneGridLocked();
    ++sliceVersion;
}

std::vector<SliceSamplerProcessor::Slice> SliceSamplerProcessor::getSlices (int slot) const
{
    const juce::ScopedLock sl (dataLock);
    return slots[(size_t) juce::jlimit (0, numSlots - 1, slot)].slices;
}

void SliceSamplerProcessor::commitSlices (std::vector<Slice> s)
{
    commitSlicesFor (activeSlot.load(), std::move (s));
}

void SliceSamplerProcessor::commitSlicesFor (int slot, std::vector<Slice> s)
{
    auto& sd = slots[(size_t) slot];
    const int n = sd.buffer.getNumSamples();
    if (n < minSliceSamples) return;

    const juce::ScopedLock lock (dataLock);

    std::vector<Slice> out;
    std::array<bool, 128> usedKey {};
    std::vector<int> usedId;
    for (auto sl : s)
    {
        if ((int) out.size() >= maxSlices) break;
        sl.start = juce::jlimit (0, n - minSliceSamples, sl.start);
        sl.end   = juce::jlimit (sl.start + minSliceSamples, n, sl.end);
        if (sl.end - sl.start < minSliceSamples) continue;

        if (sl.key < 0 || sl.key > 127 || usedKey[(size_t) sl.key]) sl.key = -1;
        else usedKey[(size_t) sl.key] = true;

        sl.pitch = juce::jlimit (-48.f, 48.f, sl.pitch);

        if (sl.id < 0 || std::find (usedId.begin(), usedId.end(), sl.id) != usedId.end())
            sl.id = sd.nextId++;
        else
            sd.nextId = juce::jmax (sd.nextId, sl.id + 1);
        usedId.push_back (sl.id);

        out.push_back (sl);
    }

    sd.slices = std::move (out);
    commitLocked (slot);
}

void SliceSamplerProcessor::setSlicesFromPoints (std::vector<int> pts)
{
    setSlicesFromPointsFor (activeSlot.load(), std::move (pts));
}

void SliceSamplerProcessor::setSlicesFromPointsFor (int slot, std::vector<int> pts)
{
    auto& sd = slots[(size_t) slot];
    const int n = sd.buffer.getNumSamples();
    if (n < minSliceSamples) return;

    pts.push_back (0);
    std::sort (pts.begin(), pts.end());

    std::vector<int> clean;
    for (int p : pts)
    {
        if (p < 0 || p >= n) continue;
        if (p > 0 && n - p < minSliceSamples) continue;
        if (! clean.empty() && p - clean.back() < minSliceSamples) continue;
        clean.push_back (p);
        if ((int) clean.size() >= maxSlices) break;
    }

    const int base = getStartNote();
    const juce::ScopedLock lock (dataLock);

    std::vector<Slice> out;
    for (size_t i = 0; i < clean.size(); ++i)
    {
        Slice s;
        s.start = clean[i];
        s.end   = (i + 1 < clean.size()) ? clean[i + 1] : n;
        const int k = base + (int) i;
        s.key = k <= 127 ? k : -1;
        s.id = sd.nextId++;
        out.push_back (s);
    }

    sd.slices = std::move (out);
    sd.selected = 0;
    commitLocked (slot);
}

void SliceSamplerProcessor::setSelected (int index)
{
    auto& sd = slots[(size_t) activeSlot.load()];
    sd.selected = juce::jlimit (-1, sd.numSlices.load() - 1, index);
}

void SliceSamplerProcessor::setSlicePitch (int index, float semitones)
{
    const juce::ScopedLock lock (dataLock);
    auto& sd = slots[(size_t) activeSlot.load()];
    if (index < 0 || index >= (int) sd.slices.size()) return;
    sd.slices[(size_t) index].pitch = juce::jlimit (-48.f, 48.f, semitones);
}

//==============================================================================
// Key assignment (active slot)
//==============================================================================
int SliceSamplerProcessor::nextFreeKey() const
{
    const juce::ScopedLock lock (dataLock);
    std::array<bool, 128> used {};
    for (auto& s : slots[(size_t) activeSlot.load()].slices)
        if (s.key >= 0) used[(size_t) s.key] = true;

    const int base = juce::jlimit (0, 127, getStartNote());
    for (int k = base; k < 128; ++k) if (! used[(size_t) k]) return k;
    for (int k = 0; k < base; ++k)   if (! used[(size_t) k]) return k;
    return -1;
}

void SliceSamplerProcessor::assignKey (int idx, int note)
{
    if (note < 0 || note > 127) return;
    const juce::ScopedLock lock (dataLock);
    const int as = activeSlot.load();
    auto& sl = slots[(size_t) as].slices;
    if (idx < 0 || idx >= (int) sl.size()) return;

    const int oldKey = sl[(size_t) idx].key;
    for (size_t i = 0; i < sl.size(); ++i)
        if ((int) i != idx && sl[i].key == note)
            sl[i].key = oldKey;                  // swap: the other slice takes our previous key

    sl[(size_t) idx].key = note;
    commitLocked (as);
}

void SliceSamplerProcessor::unassignKey (int idx)
{
    const juce::ScopedLock lock (dataLock);
    const int as = activeSlot.load();
    auto& sl = slots[(size_t) as].slices;
    if (idx < 0 || idx >= (int) sl.size()) return;
    sl[(size_t) idx].key = -1;
    commitLocked (as);
}

void SliceSamplerProcessor::resetKeys()
{
    const int base = getStartNote();
    const juce::ScopedLock lock (dataLock);
    const int as = activeSlot.load();
    auto& sl = slots[(size_t) as].slices;
    for (size_t i = 0; i < sl.size(); ++i)
    {
        const int k = base + (int) i;
        sl[i].key = k <= 127 ? k : -1;
    }
    commitLocked (as);
}

void SliceSamplerProcessor::shiftKeys (int delta)
{
    const juce::ScopedLock lock (dataLock);
    const int as = activeSlot.load();
    auto& sl = slots[(size_t) as].slices;

    int mn = 128, mx = -1;
    for (auto& s : sl) if (s.key >= 0) { mn = juce::jmin (mn, s.key); mx = juce::jmax (mx, s.key); }
    if (mx < 0) return;

    delta = juce::jlimit (-mn, 127 - mx, delta);
    if (delta == 0) return;
    for (auto& s : sl) if (s.key >= 0) s.key += delta;
    commitLocked (as);
}

void SliceSamplerProcessor::previewSlice (int slot, int slice, int extraSemis, bool on)
{
    int s1, n1, s2, n2;
    previewFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 > 0)      previewBuf[s1] = { slot, slice, extraSemis, on };
    else if (n2 > 0) previewBuf[s2] = { slot, slice, extraSemis, on };
    previewFifo.finishedWrite (n1 + n2);
}

//==============================================================================
// Slicing tools (active slot)
//==============================================================================
void SliceSamplerProcessor::sliceByGrid()
{
    const int as = activeSlot.load();
    auto& sd = slots[(size_t) as];
    const int n = sd.buffer.getNumSamples();
    if (n == 0) return;

    const double bpm = pBpm->load();
    const int divIdx = juce::jlimit (0, 4, (int) pDivision->load());
    const double step = sd.sampleRate * 60.0 / bpm / (double) kDivisionsPerBeat[divIdx];
    if (step < minSliceSamples) return;

    std::vector<int> pts;
    for (double p = 0.0; p < n && (int) pts.size() < maxSlices; p += step)
        pts.push_back ((int) (p + 0.5));
    setSlicesFromPointsFor (as, std::move (pts));
}

double SliceSamplerProcessor::guessBpmFromLength()
{
    auto& sd = slots[(size_t) activeSlot.load()];
    const int n = sd.buffer.getNumSamples();
    if (n == 0) return pBpm->load();

    const double seconds = n / sd.sampleRate;
    double best = 120.0, bestScore = 1e9;
    for (double bars : { 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 })
    {
        const double bpm = bars * 4.0 * 60.0 / seconds;
        const double score = std::abs (std::log (bpm / 120.0));
        if (bpm >= 40.0 && bpm <= 300.0 && score < bestScore) { bestScore = score; best = bpm; }
    }

    if (auto* p = apvts.getParameter ("bpm"))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) best));
    return best;
}

// Short-window log-energy onset detector, then snaps to the quietest sample just before the hit.
void SliceSamplerProcessor::sliceByTransientsFor (int slot)
{
    auto& sd = slots[(size_t) slot];
    const int n = sd.buffer.getNumSamples();
    if (n < 4096) return;

    constexpr int hop = 256, win = 512;
    const float* L = sd.buffer.getReadPointer (0);
    const float* R = sd.buffer.getReadPointer (1);
    const int frames = (n - win) / hop;

    std::vector<float> e ((size_t) frames), d ((size_t) frames, 0.f);
    for (int f = 0; f < frames; ++f)
    {
        double sum = 0.0;
        const int s0 = f * hop;
        for (int i = 0; i < win; ++i)
        {
            const float m = 0.5f * (L[s0 + i] + R[s0 + i]);
            sum += (double) m * m;
        }
        e[(size_t) f] = std::log10 (1.0e-6f + (float) std::sqrt (sum / win));
    }
    for (int f = 4; f < frames; ++f)
        d[(size_t) f] = e[(size_t) f] - 0.25f * (e[(size_t) f - 1] + e[(size_t) f - 2]
                                                + e[(size_t) f - 3] + e[(size_t) f - 4]);

    const float sens   = pSens->load();
    const float thresh = juce::jmap (sens, 0.f, 1.f, 0.6f, 0.08f);   // log10 units
    const float floorL = std::log10 (0.002f);
    const int minGap   = juce::jmax (1, (int) (0.06 * sd.sampleRate / hop));

    std::vector<int> pts;
    int lastF = -minGap;
    for (int f = 4; f < frames - 1; ++f)
    {
        const auto F = (size_t) f;
        if (d[F] > thresh && d[F] >= d[F - 1] && d[F] > d[F + 1] && e[F] > floorL && f - lastF >= minGap)
        {
            int g = f;
            while (g > 1 && f - g < 4 && e[(size_t) g] - e[(size_t) g - 1] > 0.03f) --g;

            const int pos = g * hop;
            int best = pos;
            float bestV = 1.0e9f;
            for (int i = juce::jmax (0, pos - 128); i < juce::jmin (n, pos + 128); ++i)
            {
                const float v = std::abs (L[i] + R[i]);
                if (v < bestV) { bestV = v; best = i; }
            }
            pts.push_back (best);
            lastF = f;
        }
    }
    setSlicesFromPointsFor (slot, std::move (pts));
}

//==============================================================================
// Export (active slot)
//==============================================================================
int SliceSamplerProcessor::exportSlices (const juce::File& parentFolder, juce::File& createdFolder)
{
    const int as = activeSlot.load();
    auto& sd = slots[(size_t) as];
    if (sd.buffer.getNumSamples() == 0 || ! parentFolder.isDirectory()) return 0;

    const auto sl = getSlices (as);
    const auto base = sd.file.getFileNameWithoutExtension();

    // Every export gets its own folder ("<sample>_slices"); an existing one is never reused or overwritten.
    const auto folder = parentFolder.getNonexistentChildFile (base + "_slices", {}, true);
    if (! folder.createDirectory().wasOk()) return 0;
    createdFolder = folder;

    juce::WavAudioFormat wav;
    int written = 0;

    for (size_t i = 0; i < sl.size(); ++i)
    {
        const auto& s = sl[i];
        if (s.end - s.start <= 0) continue;

        juce::String name = base + "_" + juce::String ((int) i + 1).paddedLeft ('0', 2);
        if (s.key >= 0)
            name += "_" + juce::MidiMessage::getMidiNoteName (s.key, true, true, 3).replace ("#", "s");

        const auto out = folder.getChildFile (name + ".wav");
        out.deleteFile();

        std::unique_ptr<juce::FileOutputStream> stream (out.createOutputStream());
        if (stream == nullptr) continue;

        std::unique_ptr<juce::AudioFormatWriter> writer (
            wav.createWriterFor (stream.get(), sd.sampleRate, 2, 24, {}, 0));
        if (writer == nullptr) continue;

        stream.release();   // writer owns it now
        writer->writeFromAudioSampleBuffer (sd.buffer, s.start, s.end - s.start);
        ++written;
    }
    return written;
}

//==============================================================================
// Grid
//==============================================================================
SliceSamplerProcessor::Grid SliceSamplerProcessor::getGrid() const
{
    const juce::ScopedLock lock (dataLock);
    return grid;
}

void SliceSamplerProcessor::setGrid (const Grid& g)
{
    const juce::ScopedLock lock (dataLock);
    grid = g;
    pruneGridLocked();
    ++gridVersion;
}

void SliceSamplerProcessor::setCell (int lane, int step, const Cell& c)
{
    if (lane < 0 || lane >= numLanes || step < 0 || step >= maxSteps) return;
    const juce::ScopedLock lock (dataLock);
    grid[(size_t) lane][(size_t) step] = c;
    ++gridVersion;
}

//==============================================================================
// State
//==============================================================================
void SliceSamplerProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    xml->setAttribute ("activeSlot", activeSlot.load());

    for (int i = 0; i < numSlots; ++i)
    {
        if (! isSlotLoaded (i)) continue;

        auto* e = xml->createNewChildElement ("SLOT");
        e->setAttribute ("index", i);
        e->setAttribute ("path", slots[(size_t) i].file.getFullPathName());
        e->setAttribute ("selected", slots[(size_t) i].selected.load());

        juce::StringArray parts;
        for (auto& s : getSlices (i))
            parts.add (juce::String (s.start) + ":" + juce::String (s.end) + ":" + juce::String (s.key)
                       + ":" + juce::String (s.pitch, 3) + ":" + juce::String (s.id));
        e->setAttribute ("slices", parts.joinIntoString (","));
    }

    juce::StringArray cells;
    const auto g = getGrid();
    for (int lane = 0; lane < numLanes; ++lane)
        for (int step = 0; step < maxSteps; ++step)
        {
            const auto& c = g[(size_t) lane][(size_t) step];
            if (c.filled())
                cells.add (juce::String (lane) + ":" + juce::String (step) + ":" + juce::String (c.slot) + ":"
                           + juce::String (c.sliceId) + ":" + juce::String (c.semis) + ":" + juce::String (c.vel, 3));
        }
    xml->createNewChildElement ("GRID")->setAttribute ("cells", cells.joinIntoString (","));

    copyXmlToBinary (*xml, dest);
}

void SliceSamplerProcessor::setStateInformation (const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, size));
    if (xml == nullptr) return;

    struct SlotState { int index, selected; juce::File file; juce::String slices; };
    std::vector<SlotState> slotStates;
    for (auto* e : xml->getChildWithTagNameIterator ("SLOT"))
        slotStates.push_back ({ e->getIntAttribute ("index", -1), e->getIntAttribute ("selected", 0),
                                juce::File (e->getStringAttribute ("path")), e->getStringAttribute ("slices") });

    juce::String cellStr;
    if (auto* g = xml->getChildByName ("GRID")) cellStr = g->getStringAttribute ("cells");
    const int active = xml->getIntAttribute ("activeSlot", 0);

    xml->deleteAllChildElementsWithTagName ("SLOT");
    xml->deleteAllChildElementsWithTagName ("GRID");
    if (xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));

    for (auto& st : slotStates)
    {
        if (st.index < 0 || st.index >= numSlots || ! st.file.existsAsFile()) continue;
        if (! loadFileIntoSlot (st.index, st.file) || st.slices.isEmpty()) continue;

        std::vector<Slice> v;
        for (auto& tok : juce::StringArray::fromTokens (st.slices, ",", ""))
        {
            auto p = juce::StringArray::fromTokens (tok, ":", "");
            if (p.size() == 5)
            {
                Slice s;
                s.start = p[0].getIntValue(); s.end = p[1].getIntValue(); s.key = p[2].getIntValue();
                s.pitch = p[3].getFloatValue(); s.id = p[4].getIntValue();
                v.push_back (s);
            }
        }
        if (! v.empty())
        {
            commitSlicesFor (st.index, std::move (v));
            slots[(size_t) st.index].selected = juce::jlimit (-1, slots[(size_t) st.index].numSlices.load() - 1, st.selected);
        }
    }
    setActiveSlot (active);

    Grid g {};
    for (auto& tok : juce::StringArray::fromTokens (cellStr, ",", ""))
    {
        auto p = juce::StringArray::fromTokens (tok, ":", "");
        if (p.size() != 6) continue;
        const int lane = p[0].getIntValue(), step = p[1].getIntValue();
        if (lane < 0 || lane >= numLanes || step < 0 || step >= maxSteps) continue;
        Cell c;
        c.slot = p[2].getIntValue(); c.sliceId = p[3].getIntValue();
        c.semis = p[4].getIntValue(); c.vel = p[5].getFloatValue();
        g[(size_t) lane][(size_t) step] = c;
    }
    setGrid (g);
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SliceSamplerProcessor();
}
