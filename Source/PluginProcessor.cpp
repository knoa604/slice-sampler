#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
    constexpr float kDivisionsPerBeat[] = { 0.25f, 0.5f, 1.f, 2.f, 4.f }; // bar, 1/2, 1/4, 1/8, 1/16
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
    return l;
}

SliceSamplerProcessor::SliceSamplerProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    formatManager.registerBasicFormats();
    for (auto& a : noteSlice) a.store (-1);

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
    if (! lock.isLocked() || sample.getNumSamples() == 0)
    {
        activeMaskLo = 0; activeMaskHi = 0;
        return;
    }

    // Auditions coming from the waveform (note numbers >= 128 are reserved for these)
    while (previewFifo.getNumReady() > 0)
    {
        int s1, n1, s2, n2;
        previewFifo.prepareToRead (1, s1, n1, s2, n2);
        const PreviewEvent ev = n1 > 0 ? previewBuf[s1] : previewBuf[s2];
        previewFifo.finishedRead (n1 + n2);

        if (ev.slice < 0 || ev.slice >= (int) slices.size()) continue;
        if (ev.on) startVoice (ev.slice, 128 + ev.slice, 0.8f, 1.0);
        else       releaseNote (128 + ev.slice);
    }

    int cursor = 0;
    for (const auto meta : midi)
    {
        const int pos = juce::jlimit (cursor, n, meta.samplePosition);
        renderVoices (buffer, cursor, pos - cursor);
        cursor = pos;
        handleMidi (meta.getMessage());
    }
    renderVoices (buffer, cursor, n - cursor);

    juce::uint64 lo = 0, hi = 0;
    for (auto& v : voices)
    {
        if (! v.active || v.slice < 0) continue;
        if (v.slice < 64) lo |= (juce::uint64) 1 << v.slice;
        else              hi |= (juce::uint64) 1 << (v.slice - 64);
    }
    activeMaskLo = lo; activeMaskHi = hi;
}

void SliceSamplerProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
    {
        const int note = m.getNoteNumber();

        if (isPitchedMode())
        {
            // The selected slice is played chromatically; the root note plays it at original pitch.
            int idx = selected.load();
            if (idx < 0 || idx >= (int) slices.size()) idx = slices.empty() ? -1 : 0;
            if (idx >= 0)
                startVoice (idx, note, m.getFloatVelocity(), std::pow (2.0, (note - getRootNote()) / 12.0));
        }
        else
        {
            const int idx = noteSlice[(size_t) note].load();
            if (idx >= 0 && idx < (int) slices.size())
                startVoice (idx, note, m.getFloatVelocity(), 1.0);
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

void SliceSamplerProcessor::startVoice (int slice, int note, float vel, double ratio)
{
    const auto& s = slices[(size_t) slice];
    if (s.end - s.start < 2) return;

    if (pChoke->load() > 0.5f)
        for (auto& v : voices)
            if (v.active && ! v.releasing)
            {
                v.releasing = true;
                v.relStep = 1.0f / (float) (0.004 * hostSampleRate);
            }

    Voice* target = nullptr;
    for (auto& v : voices) if (! v.active) { target = &v; break; }
    if (target == nullptr) { target = &voices[stealIndex]; stealIndex = (stealIndex + 1) % maxVoices; }

    target->active = true;   target->releasing = false;
    target->note = note;     target->slice = slice;
    target->start = s.start; target->end = s.end; target->pos = s.start;
    target->ratio = juce::jlimit (1.0 / 32.0, 32.0, ratio);
    target->loop = isPitchedMode() && pLoop->load() > 0.5f;
    target->vel = vel;       target->env = 0.f;   target->relStep = 0.f;
}

void SliceSamplerProcessor::renderVoices (juce::AudioBuffer<float>& out, int start, int num)
{
    if (num <= 0) return;

    const float gain    = juce::Decibels::decibelsToGain (pGain->load());
    const float atkStep = 1.0f / (float) juce::jmax (1.0, pAttack->load() * 0.001 * hostSampleRate);
    const double base   = fileSampleRate / hostSampleRate;
    const int total     = sample.getNumSamples();

    const float* sL = sample.getReadPointer (0);
    const float* sR = sample.getReadPointer (1);
    float* oL = out.getWritePointer (0, start);
    float* oR = out.getNumChannels() > 1 ? out.getWritePointer (1, start) : nullptr;

    for (auto& v : voices)
    {
        if (! v.active) continue;

        const double inc = base * v.ratio;
        const float fadeLen = (float) (48.0 * inc);   // tiny fade at the slice end to avoid clicks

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

            const int   i0 = (int) v.pos;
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
// Loading
//==============================================================================
bool SliceSamplerProcessor::loadFile (const juce::File& file)
{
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
        sample = std::move (tmp);
        fileSampleRate = reader->sampleRate;
        loadedFile = file;
        for (auto& v : voices) v.active = false;
        slices.clear();
        selected = 0;
        commitLocked();
    }

    ++loadCounter;
    sliceByTransients();   // sensible starting point
    return true;
}

//==============================================================================
// Slices
//==============================================================================
void SliceSamplerProcessor::commitLocked()
{
    numSlices = (int) slices.size();
    selected = juce::jlimit (-1, (int) slices.size() - 1, selected.load());
    for (auto& a : noteSlice) a.store (-1);
    for (size_t i = 0; i < slices.size(); ++i)
        if (slices[i].key >= 0 && slices[i].key <= 127)
            noteSlice[(size_t) slices[i].key].store ((int) i);
    ++sliceVersion;
}

std::vector<SliceSamplerProcessor::Slice> SliceSamplerProcessor::getSlices() const
{
    const juce::ScopedLock sl (dataLock);
    return slices;
}

void SliceSamplerProcessor::commitSlices (std::vector<Slice> s)
{
    const int n = sample.getNumSamples();
    if (n < minSliceSamples) return;

    std::vector<Slice> out;
    std::array<bool, 128> used {};
    for (auto sl : s)
    {
        if ((int) out.size() >= maxSlices) break;
        sl.start = juce::jlimit (0, n - minSliceSamples, sl.start);
        sl.end   = juce::jlimit (sl.start + minSliceSamples, n, sl.end);
        if (sl.end - sl.start < minSliceSamples) continue;
        if (sl.key < 0 || sl.key > 127 || used[(size_t) sl.key]) sl.key = -1;
        else used[(size_t) sl.key] = true;
        out.push_back (sl);
    }

    const juce::ScopedLock lock (dataLock);
    slices = std::move (out);
    commitLocked();
}

void SliceSamplerProcessor::setSlicesFromPoints (std::vector<int> pts)
{
    const int n = sample.getNumSamples();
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
    std::vector<Slice> out;
    for (size_t i = 0; i < clean.size(); ++i)
    {
        Slice s;
        s.start = clean[i];
        s.end   = (i + 1 < clean.size()) ? clean[i + 1] : n;
        const int k = base + (int) i;
        s.key = k <= 127 ? k : -1;
        out.push_back (s);
    }

    const juce::ScopedLock lock (dataLock);
    slices = std::move (out);
    selected = 0;
    commitLocked();
}

void SliceSamplerProcessor::setSelected (int index)
{
    selected = juce::jlimit (-1, numSlices.load() - 1, index);
}

//==============================================================================
// Key assignment
//==============================================================================
int SliceSamplerProcessor::nextFreeKey() const
{
    const juce::ScopedLock lock (dataLock);
    std::array<bool, 128> used {};
    for (auto& s : slices) if (s.key >= 0) used[(size_t) s.key] = true;

    const int base = juce::jlimit (0, 127, getStartNote());
    for (int k = base; k < 128; ++k) if (! used[(size_t) k]) return k;
    for (int k = 0; k < base; ++k)   if (! used[(size_t) k]) return k;
    return -1;
}

void SliceSamplerProcessor::assignKey (int idx, int note)
{
    if (note < 0 || note > 127) return;
    const juce::ScopedLock lock (dataLock);
    if (idx < 0 || idx >= (int) slices.size()) return;

    const int oldKey = slices[(size_t) idx].key;
    for (size_t i = 0; i < slices.size(); ++i)
        if ((int) i != idx && slices[i].key == note)
            slices[i].key = oldKey;           // swap: the other slice takes our previous key

    slices[(size_t) idx].key = note;
    commitLocked();
}

void SliceSamplerProcessor::unassignKey (int idx)
{
    const juce::ScopedLock lock (dataLock);
    if (idx < 0 || idx >= (int) slices.size()) return;
    slices[(size_t) idx].key = -1;
    commitLocked();
}

void SliceSamplerProcessor::resetKeys()
{
    const int base = getStartNote();
    const juce::ScopedLock lock (dataLock);
    for (size_t i = 0; i < slices.size(); ++i)
    {
        const int k = base + (int) i;
        slices[i].key = k <= 127 ? k : -1;
    }
    commitLocked();
}

void SliceSamplerProcessor::shiftKeys (int delta)
{
    const juce::ScopedLock lock (dataLock);
    int mn = 128, mx = -1;
    for (auto& s : slices) if (s.key >= 0) { mn = juce::jmin (mn, s.key); mx = juce::jmax (mx, s.key); }
    if (mx < 0) return;

    delta = juce::jlimit (-mn, 127 - mx, delta);
    if (delta == 0) return;
    for (auto& s : slices) if (s.key >= 0) s.key += delta;
    commitLocked();
}

void SliceSamplerProcessor::previewSlice (int slice, bool on)
{
    int s1, n1, s2, n2;
    previewFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 > 0)      previewBuf[s1] = { slice, on };
    else if (n2 > 0) previewBuf[s2] = { slice, on };
    previewFifo.finishedWrite (n1 + n2);
}

//==============================================================================
// Slicing tools
//==============================================================================
void SliceSamplerProcessor::sliceByGrid()
{
    const int n = sample.getNumSamples();
    if (n == 0) return;

    const double bpm = pBpm->load();
    const int divIdx = juce::jlimit (0, 4, (int) pDivision->load());
    const double step = fileSampleRate * 60.0 / bpm / (double) kDivisionsPerBeat[divIdx];
    if (step < minSliceSamples) return;

    std::vector<int> pts;
    for (double p = 0.0; p < n && (int) pts.size() < maxSlices; p += step)
        pts.push_back ((int) (p + 0.5));
    setSlicesFromPoints (std::move (pts));
}

double SliceSamplerProcessor::guessBpmFromLength()
{
    const int n = sample.getNumSamples();
    if (n == 0) return pBpm->load();

    const double seconds = n / fileSampleRate;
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
void SliceSamplerProcessor::sliceByTransients()
{
    const int n = sample.getNumSamples();
    if (n < 4096) return;

    constexpr int hop = 256, win = 512;
    const float* L = sample.getReadPointer (0);
    const float* R = sample.getReadPointer (1);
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
    const int minGap   = juce::jmax (1, (int) (0.06 * fileSampleRate / hop));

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
    setSlicesFromPoints (std::move (pts));
}

//==============================================================================
// Export
//==============================================================================
int SliceSamplerProcessor::exportSlices (const juce::File& folder)
{
    if (sample.getNumSamples() == 0 || ! folder.isDirectory()) return 0;

    const auto sl = getSlices();
    const auto base = loadedFile.getFileNameWithoutExtension();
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
            wav.createWriterFor (stream.get(), fileSampleRate, 2, 24, {}, 0));
        if (writer == nullptr) continue;

        stream.release();   // writer owns it now
        writer->writeFromAudioSampleBuffer (sample, s.start, s.end - s.start);
        ++written;
    }
    return written;
}

//==============================================================================
// State
//==============================================================================
void SliceSamplerProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());

    auto* s = xml->createNewChildElement ("SAMPLE");
    s->setAttribute ("path", loadedFile.getFullPathName());
    s->setAttribute ("selected", getSelected());

    juce::StringArray parts;
    for (auto& sl : getSlices())
        parts.add (juce::String (sl.start) + ":" + juce::String (sl.end) + ":" + juce::String (sl.key));
    s->setAttribute ("slices", parts.joinIntoString (","));

    copyXmlToBinary (*xml, dest);
}

void SliceSamplerProcessor::setStateInformation (const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, size));
    if (xml == nullptr) return;

    if (auto* s = xml->getChildByName ("SAMPLE"))
    {
        const juce::File f (s->getStringAttribute ("path"));
        const auto sliceStr = s->getStringAttribute ("slices");
        const int sel = s->getIntAttribute ("selected", 0);
        xml->removeChildElement (s, true);

        if (f.existsAsFile() && loadFile (f) && sliceStr.isNotEmpty())
        {
            std::vector<Slice> v;
            for (auto& tok : juce::StringArray::fromTokens (sliceStr, ",", ""))
            {
                auto p = juce::StringArray::fromTokens (tok, ":", "");
                if (p.size() == 3)
                {
                    Slice sl;
                    sl.start = p[0].getIntValue();
                    sl.end   = p[1].getIntValue();
                    sl.key   = p[2].getIntValue();
                    v.push_back (sl);
                }
            }
            if (! v.empty()) { commitSlices (std::move (v)); setSelected (sel); }
        }
    }

    if (xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SliceSamplerProcessor();
}
