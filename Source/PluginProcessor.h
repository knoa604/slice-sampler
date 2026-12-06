#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include <vector>

class SliceSamplerProcessor : public juce::AudioProcessor
{
public:
    static constexpr int maxSlices = 96;
    static constexpr int maxVoices = 16;
    static constexpr int minSliceSamples = 32;

    // A slice is an independent region of the sample with its own start, end and key.
    // Regions may overlap, leave gaps, or be in any order.
    struct Slice { int start = 0, end = 0, key = -1; };

    SliceSamplerProcessor();
    ~SliceSamplerProcessor() override = default;

    // ---- AudioProcessor ----
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SliceSampler"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- Sample (message thread) ----
    bool loadFile (const juce::File&);
    const juce::AudioBuffer<float>& getSample() const { return sample; }
    double getFileSampleRate() const { return fileSampleRate; }
    juce::File getLoadedFile() const { return loadedFile; }

    // ---- Slices (message thread) ----
    std::vector<Slice> getSlices() const;
    void commitSlices (std::vector<Slice>);          // sanitises + replaces, keeps list order
    void setSlicesFromPoints (std::vector<int>);     // contiguous slices, keys mapped from "Map start"

    int  getSelected() const { return selected.load(); }
    void setSelected (int index);

    // ---- Key assignment ----
    int  nextFreeKey() const;
    void assignKey (int sliceIndex, int note);       // swaps if another slice already owns the note
    void unassignKey (int sliceIndex);
    void resetKeys();                                // sequential from "Map start", in list order
    void shiftKeys (int delta);                      // moves the whole map up/down
    int  sliceForNote (int note) const { return noteSlice[(size_t) juce::jlimit (0, 127, note)].load(); }

    // ---- Slicing tools ----
    void sliceByTransients();
    void sliceByGrid();
    double guessBpmFromLength();

    // ---- Audition from the UI (lock-free) ----
    void previewSlice (int sliceIndex, bool on);

    int exportSlices (const juce::File& folder);

    bool isPitchedMode() const { return pPlayMode->load() > 0.5f; }
    int  getRootNote() const   { return (int) pRoot->load(); }
    int  getStartNote() const  { return (int) pStartNote->load(); }
    int  getNumSlices() const  { return numSlices.load(); }

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;

    std::atomic<int> loadCounter { 0 };
    std::atomic<int> sliceVersion { 0 };
    std::atomic<juce::uint64> activeMaskLo { 0 }, activeMaskHi { 0 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    struct Voice
    {
        bool active = false, releasing = false, loop = false;
        int note = -1, slice = -1;
        double pos = 0.0, start = 0.0, end = 0.0, ratio = 1.0;
        float vel = 1.f, env = 0.f, relStep = 0.f;
    };

    struct PreviewEvent { int slice = 0; bool on = true; };

    void commitLocked();                              // call with dataLock held
    void handleMidi (const juce::MidiMessage&);
    void releaseNote (int note);
    void startVoice (int slice, int note, float vel, double ratio);
    void renderVoices (juce::AudioBuffer<float>&, int start, int num);

    juce::CriticalSection dataLock;
    juce::AudioFormatManager formatManager;
    juce::AudioBuffer<float> sample;                  // always stereo
    double fileSampleRate = 44100.0, hostSampleRate = 44100.0;
    std::vector<Slice> slices;
    std::array<std::atomic<int>, 128> noteSlice;      // note -> slice index (or -1)
    std::atomic<int> numSlices { 0 };
    std::atomic<int> selected { 0 };
    juce::File loadedFile;

    Voice voices[maxVoices];
    int stealIndex = 0;

    juce::AbstractFifo previewFifo { 64 };
    PreviewEvent previewBuf[64];

    std::atomic<float> *pGain, *pAttack, *pRelease, *pMode, *pChoke, *pStartNote, *pSens,
                       *pBpm, *pDivision, *pPlayMode, *pRoot, *pLoop;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SliceSamplerProcessor)
};
