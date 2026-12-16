#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
    constexpr float  kDivisionsPerBeat[] = { 0.25f, 0.5f, 1.f, 2.f, 4.f }; // bar, 1/2, 1/4, 1/8, 1/16
    constexpr double kStepsPerBeat[]     = { 1.0, 2.0, 4.0, 8.0 };         // grid rate: 1/4, 1/8, 1/16, 1/32
    constexpr double kRetrigBeats[]      = { 1.0, 0.5, 0.25, 0.125 };      // keyboard retrigger: 1/4 .. 1/32
    constexpr double kLfoBeats[]         = { 4.0, 2.0, 1.0, 0.5, 0.25 };   // LFO sync: 1 bar .. 1/16

    constexpr int   kCtl    = 16;      // filter + LFO are updated every 16 samples
    constexpr float kXfade  = 64.f;    // retrigger crossfade length in samples

    juce::PropertiesFile::Options settingsOptions()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "SliceSampler";
        o.filenameSuffix = ".settings";
        o.folderName = "SliceSampler";
        o.osxLibrarySubFolder = "Application Support";
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        return o;
    }

    struct NaturalNameOrder
    {
        static int compareElements (const juce::File& a, const juce::File& b)
        {
            return a.getFileName().compareNatural (b.getFileName());      // kick2 before kick10
        }
    };

    float lfoValue (int shape, double p, float hold)
    {
        switch (shape)
        {
            case 0:  return (float) std::sin (2.0 * juce::MathConstants<double>::pi * p);
            case 1:  { const float t = (float) p; return t < 0.25f ? 4.f * t : (t < 0.75f ? 2.f - 4.f * t : 4.f * t - 4.f); }
            case 2:  return p < 0.5 ? 1.f : -1.f;
            case 3:  return (float) (2.0 * p - 1.0);
            default: return hold;                     // random (sample & hold)
        }
    }

    juce::String fxToString (const SliceSamplerProcessor::Fx& f)
    {
        return juce::String (f.filterType) + "|" + juce::String (f.cutoff, 2) + "|" + juce::String (f.res, 3) + "|"
             + juce::String (f.lfoDest) + "|" + juce::String (f.lfoShape) + "|" + juce::String (f.lfoRate, 3) + "|"
             + juce::String (f.lfoSync) + "|" + juce::String (f.lfoDepth, 3) + "|" + juce::String (f.retrig) + "|"
             + juce::String (f.tapeStop ? 1 : 0) + "|" + juce::String (f.tapeTime, 1) + "|" + juce::String (f.tapeStart, 3) + "|"
             + juce::String (f.combFreq, 1) + "|" + juce::String (f.combFb, 3) + "|" + juce::String (f.combMix, 3) + "|"
             + juce::String (f.crushBits, 2) + "|" + juce::String (f.crushRate, 2) + "|" + juce::String (f.crushMix, 3);
    }

    SliceSamplerProcessor::Fx fxFromString (const juce::String& str)
    {
        SliceSamplerProcessor::Fx f;
        const auto p = juce::StringArray::fromTokens (str, "|", "");
        if (p.size() >= 12)
        {
            f.filterType = juce::jlimit (0, 3, p[0].getIntValue());
            f.cutoff     = juce::jlimit (20.f, 20000.f, p[1].getFloatValue());
            f.res        = juce::jlimit (0.f, 1.f, p[2].getFloatValue());
            f.lfoDest    = juce::jlimit (0, 4, p[3].getIntValue());
            f.lfoShape   = juce::jlimit (0, 4, p[4].getIntValue());
            f.lfoRate    = juce::jlimit (0.05f, 20.f, p[5].getFloatValue());
            f.lfoSync    = juce::jlimit (0, 5, p[6].getIntValue());
            f.lfoDepth   = juce::jlimit (0.f, 1.f, p[7].getFloatValue());
            f.retrig     = juce::jlimit (0, 4, p[8].getIntValue());
            f.tapeStop   = p[9].getIntValue() != 0;
            f.tapeTime   = juce::jlimit (50.f, 4000.f, p[10].getFloatValue());
            f.tapeStart  = juce::jlimit (0.f, 0.95f, p[11].getFloatValue());
        }
        if (p.size() >= 18)
        {
            f.combFreq  = juce::jlimit (40.f, 2000.f, p[12].getFloatValue());
            f.combFb    = juce::jlimit (0.f, 0.95f, p[13].getFloatValue());
            f.combMix   = juce::jlimit (0.f, 1.f, p[14].getFloatValue());
            f.crushBits = juce::jlimit (2.f, 16.f, p[15].getFloatValue());
            f.crushRate = juce::jlimit (1.f, 40.f, p[16].getFloatValue());
            f.crushMix  = juce::jlimit (0.f, 1.f, p[17].getFloatValue());
        }
        return f;
    }

    // Per-sample speed decrement for a tape stop. The slowdown never outlasts the slice: if `remaining`
    // (source samples left to play, 0 = unlimited, e.g. a loop) is too short for the requested time, the
    // stop is shortened so the tape comes to rest exactly as the slice ends.
    float tapeStepFor (const SliceSamplerProcessor::Fx& fx, double sampleRate, double remaining, double inc)
    {
        double n = (double) fx.tapeTime * 0.001 * sampleRate;                // output samples
        if (remaining > 0.0 && inc > 0.0) n = juce::jmin (n, 2.0 * remaining / inc);   // linear slowdown covers inc*n/2
        return 1.0f / (float) juce::jmax (64.0, n);
    }

    // Returns the edited audio ('c' = keep a..b, 'x' = remove a..b) and remaps the slices to match.
    juce::AudioBuffer<float> editBuffer (const juce::AudioBuffer<float>& src, char type, int a, int b,
                                         std::vector<SliceSamplerProcessor::Slice>& slices)
    {
        const int n = src.getNumSamples();
        const int len = b - a;
        const bool crop = type == 'c';
        const int newN = crop ? len : n - len;

        juce::AudioBuffer<float> out (2, newN);
        for (int ch = 0; ch < 2; ++ch)
        {
            if (crop) out.copyFrom (ch, 0, src, ch, a, len);
            else { out.copyFrom (ch, 0, src, ch, 0, a); out.copyFrom (ch, a, src, ch, b, n - b); }
        }

        auto map = [=] (int p) { return crop ? juce::jlimit (0, len, p - a) : (p <= a ? p : (p >= b ? p - len : a)); };
        std::vector<SliceSamplerProcessor::Slice> kept;
        for (auto sl : slices)
        {
            sl.start = map (sl.start);
            sl.end = map (sl.end);
            if (sl.end - sl.start >= SliceSamplerProcessor::minSliceSamples) kept.push_back (sl);
        }
        slices = std::move (kept);
        return out;
    }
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

    for (int i = 0; i < numSlots; ++i)
        l.add (std::make_unique<AudioParameterBool> (ParameterID { "reverse" + String (i), 1 },
               "Reverse sample " + String::charToString ((juce_wchar) ('A' + i)), false));

    for (int i = 0; i < numSlots; ++i)
    {
        const String letter = String::charToString ((juce_wchar) ('A' + i));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "fxScope" + String (i), 1 }, "FX scope " + letter,
               StringArray { "Per slice", "Per sample" }, 0));
    }
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "poly", 1 }, "Voices",
           StringArray { "Mono", "Poly" }, 0));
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
    {
        juce::PropertiesFile props (settingsOptions());
        const juce::File saved (props.getValue ("sampleFolder"));
        if (saved.isDirectory()) sampleFolder = saved;
    }

    for (int i = 0; i < numSlots; ++i)
    {
        pReverse[i] = apvts.getRawParameterValue ("reverse" + juce::String (i));
        pFxScope[i] = apvts.getRawParameterValue ("fxScope" + juce::String (i));
    }
    pPoly = apvts.getRawParameterValue ("poly");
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

        if (ev.start >= 0)                       // a section of the waveform, looped while held
        {
            const int note = 5000 + ev.slot;
            const int total = sd.buffer.getNumSamples();
            if (ev.on && total > 0)
                startRegion (ev.slot, -1, juce::jlimit (0, total, ev.start), juce::jlimit (0, total, ev.end), true,
                             pReverse[ev.slot]->load() > 0.5f, note, 0.8f, pSamplePitch[ev.slot]->load(), -1, 1,
                             pFxScope[ev.slot]->load() < 0.5f ? Fx() : sd.fx);
            else
                releaseNote (note);
            continue;
        }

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
    double ppq0 = 0.0, hostBpm = 0.0, bpm = pSeqTempo->load();
    const bool gridOn = pGridOn->load() > 0.5f;

    if (auto* ph = getPlayHead())
    {
        const auto pos = ph->getPosition();
        if (pos.hasValue())
        {
            const auto b = pos->getBpm();
            if (b.hasValue() && *b > 1.0) hostBpm = *b;

            // The host wins whenever its transport is rolling...
            const auto ppq = pos->getPpqPosition();
            if (gridOn && pos->getIsPlaying() && ppq.hasValue())
            {
                running = true; followingHost = true;
                ppq0 = *ppq;
                if (hostBpm > 0.0) bpm = hostBpm;
            }
        }
    }
    currentBpm = hostBpm > 0.0 ? hostBpm : (double) pSeqTempo->load();   // used by LFO sync + retrigger

    // ...otherwise the plugin's own Play button drives the grid.
    if (gridOn && ! running && internalRun.load())
    {
        if (! internalActive) { internalActive = true; internalPpq = 0.0; }
        running = true;
        ppq0 = internalPpq;
    }

    if (! running || followingHost) internalActive = false;
    if (! running || bpm < 1.0)
    {
        if (seqWasRunning)      // transport stopped: let looping grid hits fade out instead of hanging
            for (auto& v : voices)
                if (v.active && v.lane >= 0 && v.loop && ! v.releasing)
                {
                    v.releasing = true;
                    v.relStep = 1.0f / (float) juce::jmax (1.0, pRelease->load() * 0.001 * hostSampleRate);
                }
        seqWasRunning = false;
        playStep = -1;
        return;
    }
    seqWasRunning = true;

    const double ppqPerSample = bpm / 60.0 / hostSampleRate;
    const double ppq1 = ppq0 + n * ppqPerSample;
    const double spb = kStepsPerBeat[juce::jlimit (0, 3, (int) pRate->load())];
    const double swing = pSwing->load() * 0.5;      // odd steps are pushed late by up to half a step
    const int len = getNumSteps();
    stepLenSamples = 60.0 / bpm / spb * hostSampleRate;
    beatLenSamples = 60.0 / bpm * hostSampleRate;

    const long long sFirst = (long long) std::floor (ppq0 * spb) - 1;
    const long long sLast  = (long long) std::floor (ppq1 * spb) + 1;

    for (long long s = sFirst; s <= sLast && count + 1 <= maxSeqEvents; ++s)
    {
        const double t = ((double) s + ((s & 1) ? swing : 0.0)) / spb;
        if (t < ppq0 || t >= ppq1) continue;

        const int step = (int) (((s % len) + len) % len);
        const int offset = juce::jlimit (0, juce::jmax (0, n - 1), (int) ((t - ppq0) / ppqPerSample));

        if (grid[(size_t) outLane][(size_t) step].filled())      // lanes 0..2 are banks: never played by the grid
            out[count++] = { offset, outLane, step };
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
    {
        if (! (v.active && ! v.releasing && v.note == note)) continue;
        if (! (gate || v.loop || v.retrigLeft < 0)) continue;   // one-shots play on, unless they would repeat forever

        if (v.fx.tapeStop)
        {
            // lifting the key stops the "tape" instead of just fading out
            if (! v.tapeActive)
            {
                const double inc = (slots[(size_t) v.slot].sampleRate / hostSampleRate) * v.ratio;
                const double remaining = v.loop ? 0.0 : (v.reverse ? v.pos - v.start : v.end - v.pos);
                v.tapeActive = true;
                v.tapeStep = tapeStepFor (v.fx, hostSampleRate, remaining, inc);
            }
            v.tapeByRelease = true;
        }
        else
        {
            v.releasing = true;
            v.relStep = 1.0f / (float) juce::jmax (1.0, pRelease->load() * 0.001 * hostSampleRate);
        }
    }
}

void SliceSamplerProcessor::startVoice (int slot, int sliceIdx, int note, float vel, float semis, int lane,
                                        int retrig, bool cellReverse)
{
    auto& sd = slots[(size_t) slot];
    if (sd.buffer.getNumSamples() == 0 || sliceIdx < 0 || sliceIdx >= (int) sd.slices.size()) return;

    const auto& s = sd.slices[(size_t) sliceIdx];
    const bool loop = s.loop || (lane < 0 && isPitchedMode() && pLoop->load() > 0.5f);
    const int rev = (pReverse[slot]->load() > 0.5f ? 1 : 0) ^ (s.reverse ? 1 : 0) ^ (cellReverse ? 1 : 0);
    const Fx& fx = pFxScope[slot]->load() < 0.5f ? s.fx : sd.fx;      // per slice or per sample

    startRegion (slot, sliceIdx, s.start, s.end, loop, rev != 0, note, vel, semis, lane, retrig, fx);
}

void SliceSamplerProcessor::startRegion (int slot, int sliceIdx, int start, int end, bool loop, bool reverse,
                                         int note, float vel, float semis, int lane, int retrig, const Fx& fx)
{
    auto& sd = slots[(size_t) slot];
    if (sd.buffer.getNumSamples() == 0 || end - start < 2) return;

    const float fastRelease = 1.0f / (float) (0.004 * hostSampleRate);
    if (pPoly->load() < 0.5f)
    {
        // MONO (the default): one slice at a time. The loop lane is one voice (whichever sample the slice comes from)
        // and the keyboard / auditions are another, so playing a key doesn't cut the loop.
        for (auto& v : voices)
            if (v.active && ! v.releasing && ((v.lane >= 0) == (lane >= 0))) { v.releasing = true; v.relStep = fastRelease; }
    }
    else if (lane >= 0 && loop)
    {
        // POLY: hits overlap, but looping grid hits still replace the previous loop in their lane
        for (auto& v : voices)
            if (v.active && ! v.releasing && v.lane == lane && v.loop) { v.releasing = true; v.relStep = fastRelease; }
    }

    Voice* target = nullptr;
    for (auto& v : voices) if (! v.active) { target = &v; break; }
    if (target == nullptr) { target = &voices[stealIndex]; stealIndex = (stealIndex + 1) % maxVoices; }

    *target = Voice();
    target->active = true;
    target->fx = fx;
    if (fx.combMix > 0.001f)
    {
        auto& cs = combState[(int) (target - voices)];
        std::memset (cs.buf, 0, sizeof (cs.buf));
        cs.pos = 0;
    }
    target->note = note;     target->slot = slot;  target->slice = sliceIdx;  target->lane = lane;
    target->start = start;   target->end = end;
    target->reverse = reverse;
    target->pos = reverse ? (double) end - 1.0 : (double) start;
    target->ratio = juce::jlimit (1.0 / 64.0, 64.0, std::pow (2.0, (double) semis / 12.0));
    target->loop = loop;
    target->vel = vel;
    target->lfoHold = rng.nextFloat() * 2.f - 1.f;

    // retrigger
    if (lane < 0)
    {
        // keyboard / audition: repeat at the slice's retrigger rate while the key is held
        if (fx.retrig > 0 && currentBpm > 1.0)
        {
            const double interval = 60.0 / currentBpm * kRetrigBeats[juce::jlimit (0, 3, fx.retrig - 1)] * hostSampleRate;
            if (interval >= 64.0) { target->retrigInterval = interval; target->retrigLeft = -1; }
        }
    }
    else if (retrig > 1 && stepLenSamples > 0.0)
    {
        // grid cell with its own repeat count (1..8 repeats inside the step)
        const double interval = stepLenSamples / (double) retrig;
        if (interval >= 64.0)
        {
            target->retrigInterval = interval;
            target->retrigLeft = retrig - 1;
            target->retrigDecay = 0.9f;
        }
    }
    else if (fx.retrig > 0 && beatLenSamples > 0.0 && stepLenSamples > 0.0)
    {
        // grid hit on a slice that has a retrigger rate: as many repeats as fit in the step
        const double interval = beatLenSamples * kRetrigBeats[juce::jlimit (0, 3, fx.retrig - 1)];
        const int count = (int) (stepLenSamples / interval + 0.5);
        if (count > 1 && interval >= 64.0)
        {
            target->retrigInterval = interval;
            target->retrigLeft = count - 1;
        }
    }
}

void SliceSamplerProcessor::triggerCell (int lane, const Cell& c)
{
    if (! c.filled() || c.slot >= numSlots) return;
    const int idx = findSliceById (c.slot, c.sliceId);
    if (idx < 0) return;

    startVoice (c.slot, idx, -1, c.vel,
                slots[(size_t) c.slot].slices[(size_t) idx].pitch + pSamplePitch[c.slot]->load() + (float) c.semis,
                lane, c.retrig, c.rev);
}

void SliceSamplerProcessor::renderVoices (juce::AudioBuffer<float>& out, int start, int num)
{
    if (num <= 0) return;

    const float gain    = juce::Decibels::decibelsToGain (pGain->load());
    const float atkStep = 1.0f / (float) juce::jmax (1.0, pAttack->load() * 0.001 * hostSampleRate);
    const double piOverSr = juce::MathConstants<double>::pi / hostSampleRate;
    const float maxCut  = (float) (0.45 * hostSampleRate);

    float* oL = out.getWritePointer (0, start);
    float* oR = out.getNumChannels() > 1 ? out.getWritePointer (1, start) : nullptr;

    for (auto& v : voices)
    {
        if (! v.active) continue;

        auto& sd = slots[(size_t) v.slot];
        const int total = sd.buffer.getNumSamples();
        if (total == 0) { v.active = false; continue; }
        auto& cs = combState[(int) (&v - voices)];

        const float* sL = sd.buffer.getReadPointer (0);
        const float* sR = sd.buffer.getReadPointer (1);
        const double baseInc = (sd.sampleRate / hostSampleRate) * v.ratio;
        const double dir = v.reverse ? -1.0 : 1.0;

        // this voice's effects (a snapshot taken when it started)
        const Fx& fx = v.fx;
        const int   fType    = fx.filterType;                          // 0 off, 1 low-pass, 2 high-pass, 3 band-pass
        const float k        = 1.0f / (0.5f + fx.res * fx.res * 7.5f); // 1/Q
        const int   lfoDest  = fx.lfoDest;                             // 0 off, 1 filter, 2 pitch, 3 amp, 4 pan
        const float lfoDepth = fx.lfoDepth;
        const double lfoHz   = fx.lfoSync > 0 ? (currentBpm / 60.0) / kLfoBeats[juce::jlimit (0, 4, fx.lfoSync - 1)]
                                              : (double) fx.lfoRate;
        const double lfoInc  = lfoHz * kCtl / hostSampleRate;          // phase advance per control update
        const double tapeStartFrac = (double) juce::jlimit (0.f, 0.95f, fx.tapeStart);

        // bitcrusher + comb filter
        const bool  crushOn     = fx.crushMix > 0.001f && (fx.crushBits < 15.95f || fx.crushRate > 1.01f);
        const float crushLevels = std::pow (2.f, juce::jlimit (2.f, 16.f, fx.crushBits) - 1.f);
        const float crushFactor = juce::jmax (1.f, fx.crushRate);
        const bool  combOn      = fx.combMix > 0.001f;
        const float combFb      = juce::jlimit (0.f, 0.95f, fx.combFb);
        const float combDelay   = juce::jlimit (2.f, (float) (combSize - 4),
                                                (float) (hostSampleRate / (double) juce::jmax (20.f, fx.combFreq)));

        double inc = baseInc;
        float ampMod = 1.f, gL = 1.f, gR = 1.f, a1 = 0.f, a2 = 0.f, a3 = 0.f;

        auto svf = [&] (float x, int ch)
        {
            const float v3 = x - v.ic2[ch];
            const float v1 = a1 * v.ic1[ch] + a2 * v3;
            const float v2 = v.ic2[ch] + a2 * v.ic1[ch] + a3 * v3;
            v.ic1[ch] = 2.f * v1 - v.ic1[ch];
            v.ic2[ch] = 2.f * v2 - v.ic2[ch];
            return fType == 1 ? v2 : (fType == 2 ? x - k * v1 - v2 : k * v1);
        };

        for (int i = 0; i < num; ++i)
        {
            // ---- control-rate update: LFO value, pitch, amp, pan, filter coefficients
            if (v.ctlCount <= 0)
            {
                v.ctlCount = kCtl;
                float lfo = 0.f;
                if (lfoDest != 0)
                {
                    lfo = lfoValue (fx.lfoShape, v.lfoPhase, v.lfoHold);
                    v.lfoPhase += lfoInc;
                    if (v.lfoPhase >= 1.0)
                    {
                        v.lfoPhase -= std::floor (v.lfoPhase);
                        v.lfoHold = rng.nextFloat() * 2.f - 1.f;
                    }
                }
                const float mod = lfo * lfoDepth;

                inc = lfoDest == 2 ? baseInc * std::pow (2.0, (double) mod) : baseInc;     // +/- 12 semitones at full depth
                ampMod = lfoDest == 3 ? 1.f - lfoDepth * 0.5f * (1.f - lfo) : 1.f;          // tremolo
                if (lfoDest == 4)
                {
                    const float ang = (mod + 1.f) * 0.25f * juce::MathConstants<float>::pi;
                    gL = std::cos (ang) * 1.41421356f;
                    gR = std::sin (ang) * 1.41421356f;
                }
                else { gL = gR = 1.f; }

                if (fType != 0)
                {
                    float fc = fx.cutoff;
                    if (lfoDest == 1) fc *= std::pow (2.f, mod * 3.f);                      // +/- 3 octaves at full depth
                    fc = juce::jlimit (20.f, maxCut, fc);
                    const float g = (float) std::tan (piOverSr * (double) fc);
                    a1 = 1.f / (1.f + g * (g + k));
                    a2 = g * a1;
                    a3 = g * a2;
                }
            }
            --v.ctlCount;

            // ---- reached the end of the region?
            if (v.reverse ? (v.pos < v.start) : (v.pos >= v.end))
            {
                if (v.loop)
                {
                    v.pos += v.reverse ? (v.end - v.start) : -(v.end - v.start);
                    if (v.pos < v.start || v.pos >= v.end) v.pos = v.reverse ? v.end - 1.0 : v.start;
                }
                else { v.active = false; break; }
            }

            // ---- retrigger: jump back to the start, crossfading from where we were
            if (v.retrigInterval > 0.0 && ! v.tapeByRelease)
            {
                v.retrigClock += 1.0;
                if (v.retrigClock >= v.retrigInterval)
                {
                    v.retrigClock -= v.retrigInterval;
                    if (v.retrigLeft == 0)
                        v.retrigInterval = 0.0;
                    else
                    {
                        v.xPos = v.pos;
                        v.xFade = (int) kXfade;
                        v.pos = v.reverse ? v.end - 1.0 : v.start;
                        v.vel *= v.retrigDecay;
                        v.tapeActive = false;                    // every repeat gets its own tape stop
                        v.tapeSpeed = 1.f;
                        if (v.retrigLeft > 0) --v.retrigLeft;
                    }
                }
            }

            // ---- tape stop: playback slows down to a halt
            if (fx.tapeStop)
            {
                if (! v.tapeActive && ! v.loop)
                {
                    const double len = juce::jmax (1.0, v.end - v.start);
                    const double prog = v.reverse ? (v.end - v.pos) / len : (v.pos - v.start) / len;
                    if (prog >= tapeStartFrac)
                    {
                        v.tapeActive = true;
                        v.tapeStep = tapeStepFor (fx, hostSampleRate, v.reverse ? v.pos - v.start : v.end - v.pos, baseInc);
                    }
                }
                if (v.tapeActive)
                {
                    v.tapeSpeed -= v.tapeStep;
                    if (v.tapeSpeed <= 0.03f)
                    {
                        v.tapeSpeed = 0.03f;
                        if (! v.releasing) { v.releasing = true; v.relStep = 1.0f / (float) (0.01 * hostSampleRate); }
                    }
                }
            }

            // ---- envelope
            if (v.releasing)
            {
                v.env -= v.relStep;
                if (v.env <= 0.f) { v.active = false; break; }
            }
            else if (v.env < 1.f)
                v.env = juce::jmin (1.f, v.env + atkStep);

            // ---- read the sample (linear interpolation)
            const int   i0 = juce::jlimit (0, total - 1, (int) v.pos);
            const int   i1 = juce::jmin (i0 + 1, total - 1);
            const float f  = (float) (v.pos - std::floor (v.pos));
            float l = sL[i0] + f * (sL[i1] - sL[i0]);
            float r = sR[i0] + f * (sR[i1] - sR[i0]);

            const double step = inc * (double) v.tapeSpeed;

            if (v.xFade > 0)
            {
                const float fr = (float) v.xFade / kXfade;                       // old position fades out
                const int   j0 = juce::jlimit (0, total - 1, (int) v.xPos);
                const int   j1 = juce::jmin (j0 + 1, total - 1);
                const float jf = (float) (v.xPos - std::floor (v.xPos));
                const float xl = sL[j0] + jf * (sL[j1] - sL[j0]);
                const float xr = sR[j0] + jf * (sR[j1] - sR[j0]);
                l = l * (1.f - fr) + xl * fr;
                r = r * (1.f - fr) + xr * fr;
                v.xPos += dir * step;
                --v.xFade;
            }

            if (crushOn)
            {
                // sample-rate reduction: hold every Nth sample, then quantise to the chosen bit depth
                if (v.crushPhase <= 0.f) { v.crushPhase += crushFactor; v.crushHold[0] = l; v.crushHold[1] = r; }
                v.crushPhase -= 1.f;
                const float ql = std::round (v.crushHold[0] * crushLevels) / crushLevels;
                const float qr = std::round (v.crushHold[1] * crushLevels) / crushLevels;
                l += (ql - l) * fx.crushMix;
                r += (qr - r) * fx.crushMix;
            }

            if (combOn)
            {
                // feedback comb: y[n] = x[n] + fb * y[n - D], with D = sampleRate / frequency
                float rp = (float) cs.pos - combDelay;
                if (rp < 0.f) rp += (float) combSize;
                const int   c0 = (int) rp;
                const int   c1 = c0 + 1 >= combSize ? 0 : c0 + 1;
                const float cf = rp - (float) c0;
                for (int ch = 0; ch < 2; ++ch)
                {
                    float* b = cs.buf[ch];
                    const float x = ch == 0 ? l : r;
                    const float d = b[c0] + cf * (b[c1] - b[c0]);
                    const float y = x + combFb * d;
                    b[cs.pos] = y;
                    const float wet = y * (1.f - combFb);                  // keeps the loudness roughly constant
                    (ch == 0 ? l : r) = x + (wet - x) * fx.combMix;
                }
                cs.pos = cs.pos + 1 >= combSize ? 0 : cs.pos + 1;
            }

            if (fType != 0) { l = svf (l, 0); r = svf (r, 1); }

            const float fadeLen = juce::jmax (1.f, (float) (48.0 * inc));          // tiny fade at the region end
            const float remaining = v.reverse ? (float) (v.pos - v.start) : (float) (v.end - v.pos);
            const float endFade = v.loop ? 1.f : juce::jmin (1.f, remaining / fadeLen);
            const float g = v.env * endFade * v.vel * gain * ampMod;

            oL[i] += l * g * gL;
            if (oR != nullptr) oR[i] += r * g * gR;

            v.pos += dir * step;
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
        sd.fx = Fx();
        sd.edits.clear();
        sd.undo.clear();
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
        sd.fx = Fx();
        sd.edits.clear();
        sd.undo.clear();
        sd.slices.clear();
        sd.selected = 0;
        commitLocked (slot);
    }
    ++loadCounter;
}

//==============================================================================
// Sample folder
//==============================================================================
void SliceSamplerProcessor::setSampleFolder (const juce::File& folder)
{
    if (! folder.isDirectory()) return;
    sampleFolder = folder;

    juce::PropertiesFile props (settingsOptions());
    props.setValue ("sampleFolder", folder.getFullPathName());
    props.saveIfNeeded();
}

juce::Array<juce::File> SliceSamplerProcessor::listSampleFiles() const
{
    juce::Array<juce::File> files;
    if (sampleFolder.isDirectory())
        files = sampleFolder.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false,
                                             "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    NaturalNameOrder order;
    files.sort (order);
    return files;
}

bool SliceSamplerProcessor::loadNeighbourFile (int slot, int direction)
{
    if (slot < 0 || slot >= numSlots) return false;
    const auto files = listSampleFiles();
    const int n = files.size();
    if (n == 0) return false;

    const int current = files.indexOf (slots[(size_t) slot].file);        // -1 if the loaded file isn't in the folder
    if (current >= 0 && n == 1) return false;                              // nothing else to step to

    const int step = direction >= 0 ? 1 : -1;
    int idx = current < 0 ? (step > 0 ? 0 : n - 1) : (current + step + n) % n;

    for (int tries = 0; tries < n; ++tries)                                // skip files that can't be read
    {
        if (loadFileIntoSlot (slot, files[idx])) return true;
        idx = (idx + step + n) % n;
    }
    return false;
}

int SliceSamplerProcessor::loadRandomSamples()
{
    auto files = listSampleFiles();
    const int n = files.size();
    if (n == 0) return 0;

    juce::Random random;                                                   // seeded from the clock
    for (int i = n - 1; i > 0; --i) files.swap (i, random.nextInt (i + 1));    // shuffle

    // deal one file to each platter (different files when the folder has enough, repeats when it doesn't)
    int loaded = 0;
    for (int slot = 0; slot < numSlots; ++slot)
        for (int attempt = 0; attempt < n; ++attempt)
            if (loadFileIntoSlot (slot, files[(slot + attempt) % n])) { ++loaded; break; }
    return loaded;
}

//==============================================================================
// Banks (grid lanes 0..2)
//==============================================================================
int SliceSamplerProcessor::findInBank (int slot, int sliceId) const
{
    if (slot < 0 || slot >= numSlots) return -1;
    const juce::ScopedLock lock (dataLock);
    for (int step = 0; step < maxSteps; ++step)
    {
        const auto& c = grid[(size_t) slot][(size_t) step];
        if (c.filled() && c.sliceId == sliceId) return step;
    }
    return -1;
}

bool SliceSamplerProcessor::addToBank (int slot, int sliceId)
{
    if (slot < 0 || slot >= numSlots) return false;
    const juce::ScopedLock lock (dataLock);
    if (findSliceById (slot, sliceId) < 0 || findInBank (slot, sliceId) >= 0) return false;

    for (int step = 0; step < maxSteps; ++step)
    {
        auto& c = grid[(size_t) slot][(size_t) step];
        if (! c.filled())
        {
            c = Cell();
            c.slot = slot;
            c.sliceId = sliceId;
            ++gridVersion;
            return true;
        }
    }
    return false;                                      // the bank is full
}

void SliceSamplerProcessor::removeFromBank (int slot, int sliceId)
{
    if (slot < 0 || slot >= numSlots) return;
    const juce::ScopedLock lock (dataLock);
    for (auto& c : grid[(size_t) slot])
        if (c.filled() && c.sliceId == sliceId) c = Cell();
    ++gridVersion;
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
    for (int laneIdx = 0; laneIdx < numLanes; ++laneIdx)
        for (auto& c : grid[(size_t) laneIdx])
            if (c.filled() && ((laneIdx != outLane && c.slot != laneIdx)   // bank N only holds slices of sample N
                               || c.slot >= numSlots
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

SliceSamplerProcessor::Fx SliceSamplerProcessor::getFx() const
{
    const juce::ScopedLock lock (dataLock);
    const int slot = activeSlot.load();
    const auto& sd = slots[(size_t) slot];
    if (pFxScope[slot]->load() >= 0.5f) return sd.fx;

    const int sel = sd.selected.load();
    if (sel >= 0 && sel < (int) sd.slices.size()) return sd.slices[(size_t) sel].fx;
    return Fx();
}

void SliceSamplerProcessor::setFx (const Fx& fx)
{
    const juce::ScopedLock lock (dataLock);
    const int slot = activeSlot.load();
    auto& sd = slots[(size_t) slot];
    if (pFxScope[slot]->load() >= 0.5f) { sd.fx = fx; return; }

    const int sel = sd.selected.load();
    if (sel >= 0 && sel < (int) sd.slices.size()) sd.slices[(size_t) sel].fx = fx;
}

void SliceSamplerProcessor::copyFxToAllSlices()
{
    const juce::ScopedLock lock (dataLock);
    auto& sd = slots[(size_t) activeSlot.load()];
    const int sel = sd.selected.load();
    if (sel < 0 || sel >= (int) sd.slices.size()) return;

    const Fx fx = sd.slices[(size_t) sel].fx;
    for (auto& s : sd.slices) s.fx = fx;
}

void SliceSamplerProcessor::setSliceReverse (int index, bool on)
{
    const juce::ScopedLock lock (dataLock);
    auto& sd = slots[(size_t) activeSlot.load()];
    if (index < 0 || index >= (int) sd.slices.size()) return;
    sd.slices[(size_t) index].reverse = on;
    ++sliceVersion;
}

void SliceSamplerProcessor::setSliceLoop (int index, bool on)
{
    const juce::ScopedLock lock (dataLock);
    auto& sd = slots[(size_t) activeSlot.load()];
    if (index < 0 || index >= (int) sd.slices.size()) return;
    sd.slices[(size_t) index].loop = on;
    ++sliceVersion;
}

//==============================================================================
// Editing the sample itself
//==============================================================================
void SliceSamplerProcessor::pushUndo (int slot)
{
    auto& sd = slots[(size_t) slot];
    UndoState u;
    u.buffer.makeCopyOf (sd.buffer);
    u.slices = getSlices (slot);
    u.edits = sd.edits;
    u.selected = sd.selected.load();
    {
        const juce::ScopedLock lock (dataLock);
        for (int lane = 0; lane < numLanes; ++lane)
            for (int step = 0; step < maxSteps; ++step)
            {
                const auto& c = grid[(size_t) lane][(size_t) step];
                if (c.filled() && c.slot == slot) u.cells.push_back ({ lane, step, c });
            }
    }
    sd.undo.push_back (std::move (u));
    if (sd.undo.size() > 4) sd.undo.erase (sd.undo.begin());
}

bool SliceSamplerProcessor::applyEdit (int slot, char type, int a, int b, bool withUndo)
{
    if (slot < 0 || slot >= numSlots) return false;
    auto& sd = slots[(size_t) slot];
    const int n = sd.buffer.getNumSamples();
    if (n == 0) return false;

    a = juce::jlimit (0, n, a);
    b = juce::jlimit (0, n, b);
    if (b < a) std::swap (a, b);
    const int len = b - a;
    const int newN = type == 'c' ? len : n - len;
    if (len < minSliceSamples || newN < minSliceSamples) return false;

    if (withUndo) pushUndo (slot);

    auto sl = getSlices (slot);
    auto nb = editBuffer (sd.buffer, type, a, b, sl);

    {
        const juce::ScopedLock lock (dataLock);
        for (auto& v : voices) v.active = false;
        sd.buffer = std::move (nb);
        sd.slices = std::move (sl);
        if (sd.slices.empty())
        {
            Slice s;
            s.start = 0; s.end = sd.buffer.getNumSamples(); s.key = getStartNote(); s.id = sd.nextId++;
            sd.slices.push_back (s);
        }
        EditOp op;
        op.type = type; op.a = a; op.b = b;
        sd.edits.push_back (op);
        commitLocked (slot);       // grid cells whose slice was cut away are removed here
    }
    ++loadCounter;
    return true;
}

bool SliceSamplerProcessor::undoEdit()
{
    const int slot = activeSlot.load();
    auto& sd = slots[(size_t) slot];
    if (sd.undo.empty()) return false;

    UndoState u = std::move (sd.undo.back());
    sd.undo.pop_back();
    {
        const juce::ScopedLock lock (dataLock);
        for (auto& v : voices) v.active = false;
        sd.buffer = std::move (u.buffer);
        sd.slices = std::move (u.slices);
        sd.edits = std::move (u.edits);
        sd.selected = u.selected;
        for (auto& sc : u.cells)                       // bring back grid cells the edit removed
        {
            auto& c = grid[(size_t) sc.lane][(size_t) sc.step];
            if (! c.filled()) c = sc.cell;
        }
        commitLocked (slot);
        ++gridVersion;
    }
    ++loadCounter;
    return true;
}

void SliceSamplerProcessor::previewRange (int slot, int start, int end, bool on)
{
    PreviewEvent ev;
    ev.slot = slot; ev.on = on; ev.start = juce::jmax (0, start); ev.end = end;

    int s1, n1, s2, n2;
    previewFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 > 0)      previewBuf[s1] = ev;
    else if (n2 > 0) previewBuf[s2] = ev;
    previewFifo.finishedWrite (n1 + n2);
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
    if (c.filled() && lane != outLane && c.slot != lane) return;           // bank N only holds slices of sample N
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
    xml->setAttribute ("sampleFolder", sampleFolder.getFullPathName());

    for (int i = 0; i < numSlots; ++i)
    {
        if (! isSlotLoaded (i)) continue;

        auto* e = xml->createNewChildElement ("SLOT");
        e->setAttribute ("index", i);
        e->setAttribute ("path", slots[(size_t) i].file.getFullPathName());
        e->setAttribute ("selected", slots[(size_t) i].selected.load());

        juce::StringArray edits;
        for (auto& op : slots[(size_t) i].edits)
            edits.add (juce::String::charToString ((juce::juce_wchar) op.type) + ":" + juce::String (op.a) + ":" + juce::String (op.b));
        e->setAttribute ("edits", edits.joinIntoString (","));
        e->setAttribute ("fx", fxToString (slots[(size_t) i].fx));

        juce::StringArray parts;
        for (auto& s : getSlices (i))
            parts.add (juce::String (s.start) + ":" + juce::String (s.end) + ":" + juce::String (s.key)
                       + ":" + juce::String (s.pitch, 3) + ":" + juce::String (s.id)
                       + ":" + juce::String (s.reverse ? 1 : 0) + ":" + juce::String (s.loop ? 1 : 0)
                       + ":" + fxToString (s.fx));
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
                           + juce::String (c.sliceId) + ":" + juce::String (c.semis) + ":" + juce::String (c.vel, 3)
                           + ":" + juce::String (c.retrig) + ":" + juce::String (c.rev ? 1 : 0));
        }
    xml->createNewChildElement ("GRID")->setAttribute ("cells", cells.joinIntoString (","));

    copyXmlToBinary (*xml, dest);
}

void SliceSamplerProcessor::setStateInformation (const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, size));
    if (xml == nullptr) return;

    struct SlotState { int index, selected; juce::File file; juce::String slices, edits, fx; };
    std::vector<SlotState> slotStates;
    for (auto* e : xml->getChildWithTagNameIterator ("SLOT"))
        slotStates.push_back ({ e->getIntAttribute ("index", -1), e->getIntAttribute ("selected", 0),
                                juce::File (e->getStringAttribute ("path")), e->getStringAttribute ("slices"),
                                e->getStringAttribute ("edits"), e->getStringAttribute ("fx") });

    juce::String cellStr;
    if (auto* g = xml->getChildByName ("GRID")) cellStr = g->getStringAttribute ("cells");
    const int active = xml->getIntAttribute ("activeSlot", 0);
    const juce::File savedFolder (xml->getStringAttribute ("sampleFolder"));
    if (savedFolder.isDirectory()) sampleFolder = savedFolder;

    xml->deleteAllChildElementsWithTagName ("SLOT");
    xml->deleteAllChildElementsWithTagName ("GRID");
    if (xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));

    for (auto& st : slotStates)
    {
        if (st.index < 0 || st.index >= numSlots || ! st.file.existsAsFile()) continue;
        if (! loadFileIntoSlot (st.index, st.file)) continue;
        if (st.fx.isNotEmpty()) slots[(size_t) st.index].fx = fxFromString (st.fx);

        // replay crops / cuts so the audio matches the saved slice positions
        for (auto& tok : juce::StringArray::fromTokens (st.edits, ",", ""))
        {
            auto p = juce::StringArray::fromTokens (tok, ":", "");
            if (p.size() == 3 && p[0].isNotEmpty())
                applyEdit (st.index, (char) p[0][0], p[1].getIntValue(), p[2].getIntValue(), false);
        }

        if (st.slices.isEmpty()) continue;

        std::vector<Slice> v;
        for (auto& tok : juce::StringArray::fromTokens (st.slices, ",", ""))
        {
            auto p = juce::StringArray::fromTokens (tok, ":", "");
            if (p.size() >= 5)
            {
                Slice s;
                s.start = p[0].getIntValue(); s.end = p[1].getIntValue(); s.key = p[2].getIntValue();
                s.pitch = p[3].getFloatValue(); s.id = p[4].getIntValue();
                if (p.size() >= 7) { s.reverse = p[5].getIntValue() != 0; s.loop = p[6].getIntValue() != 0; }
                if (p.size() >= 8) s.fx = fxFromString (p[7]);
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
        if (p.size() < 6) continue;
        const int lane = p[0].getIntValue(), step = p[1].getIntValue();
        if (lane < 0 || lane >= numLanes || step < 0 || step >= maxSteps) continue;
        Cell c;
        c.slot = p[2].getIntValue(); c.sliceId = p[3].getIntValue();
        c.semis = p[4].getIntValue(); c.vel = p[5].getFloatValue();
        if (p.size() >= 8) { c.retrig = juce::jlimit (1, 8, p[6].getIntValue()); c.rev = p[7].getIntValue() != 0; }
        g[(size_t) lane][(size_t) step] = c;
    }
    setGrid (g);
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SliceSamplerProcessor();
}
