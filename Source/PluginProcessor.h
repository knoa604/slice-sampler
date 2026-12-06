#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include <vector>

class SliceSamplerProcessor : public juce::AudioProcessor
{
public:
    static constexpr int numSlots = 4;
    static constexpr int numLanes = 4;
    static constexpr int maxSteps = 32;
    static constexpr int maxSlices = 96;
    static constexpr int maxVoices = 24;
    static constexpr int minSliceSamples = 32;

    // A slice is an independent region of one sample. `id` is stable, so grid cells keep pointing
    // at the right slice when slices are trimmed, reordered or re-pitched.
    struct Slice { int start = 0, end = 0, key = -1; float pitch = 0.f; int id = -1; };

    // One grid cell: which slice plays, plus per-step pitch (semitones) and velocity.
    struct Cell
    {
        int slot = -1, sliceId = -1, semis = 0;
        float vel = 1.f;
        bool filled() const { return slot >= 0 && sliceId >= 0; }
    };
    using Grid = std::array<std::array<Cell, maxSteps>, numLanes>;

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

    // ---- Sample slots (message thread) ----
    int  getActiveSlot() const { return activeSlot.load(); }
    void setActiveSlot (int slot);
    bool loadFile (const juce::File& f) { return loadFileIntoSlot (activeSlot.load(), f); }
    bool loadFileIntoSlot (int slot, const juce::File&);
    void unloadSlot (int slot);
    bool isSlotLoaded (int slot) const { return slots[(size_t) slot].buffer.getNumSamples() > 0; }
    juce::String getSlotName (int slot) const { return slots[(size_t) slot].file.getFileName(); }

    // The no-argument versions refer to the active slot.
    const juce::AudioBuffer<float>& getSample() const { return slots[(size_t) activeSlot.load()].buffer; }
    const juce::AudioBuffer<float>& getSample (int slot) const { return slots[(size_t) slot].buffer; }
    double getFileSampleRate() const { return slots[(size_t) activeSlot.load()].sampleRate; }
    juce::File getLoadedFile() const { return slots[(size_t) activeSlot.load()].file; }

    // ---- Slices ----
    std::vector<Slice> getSlices() const { return getSlices (activeSlot.load()); }
    std::vector<Slice> getSlices (int slot) const;
    void commitSlices (std::vector<Slice> s);          // sanitises + replaces (new slices: id = -1)
    void setSlicesFromPoints (std::vector<int> pts);   // contiguous slices, keys from "Map start"

    int  getSelected() const { return slots[(size_t) activeSlot.load()].selected.load(); }
    void setSelected (int index);
    void setSlicePitch (int index, float semitones);

    // ---- Key assignment (active slot) ----
    int  nextFreeKey() const;
    void assignKey (int sliceIndex, int note);         // swaps if another slice already owns the note
    void unassignKey (int sliceIndex);
    void resetKeys();
    void shiftKeys (int delta);
    int  sliceForNote (int note) const
    {
        return slots[(size_t) activeSlot.load()].noteSlice[(size_t) juce::jlimit (0, 127, note)].load();
    }

    // ---- Slicing tools (active slot) ----
    void sliceByTransients() { sliceByTransientsFor (activeSlot.load()); }
    void sliceByGrid();
    double guessBpmFromLength();

    // ---- Audition from the UI (lock-free) ----
    void previewSlice (int slot, int sliceIndex, int extraSemis, bool on);

    int exportSlices (const juce::File& parentFolder, juce::File& createdFolder);   // active slot

    // ---- Grid / sequencer ----
    Grid getGrid() const;
    void setGrid (const Grid&);                        // drops cells that point at missing slices
    void setCell (int lane, int step, const Cell&);
    int  getNumSteps() const { return juce::jlimit (1, maxSteps, (int) pSteps->load()); }

    std::atomic<bool> internalRun { false };           // transport used when the host isn't playing
    std::atomic<int>  playStep { -1 };                 // for the UI playhead

    bool isPitchedMode() const { return pPlayMode->load() > 0.5f; }
    int  getRootNote() const   { return (int) pRoot->load(); }
    int  getStartNote() const  { return (int) pStartNote->load(); }
    int  getNumSlices() const  { return slots[(size_t) activeSlot.load()].numSlices.load(); }

    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;

    std::atomic<int> loadCounter { 0 };
    std::atomic<int> sliceVersion { 0 };
    std::atomic<int> gridVersion { 0 };
    std::atomic<juce::uint64> activeMaskLo { 0 }, activeMaskHi { 0 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    struct SlotData
    {
        juce::AudioBuffer<float> buffer;               // always stereo when loaded
        double sampleRate = 44100.0;
        juce::File file;
        std::vector<Slice> slices;
        std::array<std::atomic<int>, 128> noteSlice;   // note -> slice index (or -1)
        std::atomic<int> numSlices { 0 };
        std::atomic<int> selected { 0 };
        int nextId = 1;
        SlotData() { for (auto& a : noteSlice) a.store (-1); }
    };

    struct Voice
    {
        bool active = false, releasing = false, loop = false;
        int note = -1, slot = 0, slice = -1, lane = -1;    // lane >= 0: started by the grid
        double pos = 0.0, start = 0.0, end = 0.0, ratio = 1.0;
        float vel = 1.f, env = 0.f, relStep = 0.f;
    };

    struct PreviewEvent { int slot = 0, slice = 0, semis = 0; bool on = true; };
    struct SeqEvent { int offset = 0, lane = 0, step = 0; };
    static constexpr int maxSeqEvents = 256;

    void commitLocked (int slot);                      // dataLock must be held
    void pruneGridLocked();
    void commitSlicesFor (int slot, std::vector<Slice>);
    void setSlicesFromPointsFor (int slot, std::vector<int>);
    void sliceByTransientsFor (int slot);
    int  findSliceById (int slot, int id) const;

    void handleMidi (const juce::MidiMessage&);
    void releaseNote (int note);
    void startVoice (int slot, int sliceIdx, int note, float vel, float semis, int lane);
    void triggerCell (int lane, const Cell&);
    void computeSequencerEvents (int numSamples, SeqEvent* out, int& count);
    void renderVoices (juce::AudioBuffer<float>&, int start, int num);

    juce::CriticalSection dataLock;
    juce::AudioFormatManager formatManager;
    std::array<SlotData, numSlots> slots;
    std::atomic<int> activeSlot { 0 };
    Grid grid;

    double hostSampleRate = 44100.0;
    double internalPpq = 0.0;
    bool internalActive = false;

    Voice voices[maxVoices];
    int stealIndex = 0;

    juce::AbstractFifo previewFifo { 64 };
    PreviewEvent previewBuf[64];

    std::atomic<float> *pGain, *pAttack, *pRelease, *pMode, *pChoke, *pStartNote, *pSens, *pBpm,
                       *pDivision, *pPlayMode, *pRoot, *pLoop, *pSwing, *pSteps, *pRate, *pSeqTempo,
                       *pGridOn, *pLaneChoke;
    std::atomic<float>* pSamplePitch[numSlots];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SliceSamplerProcessor)
};
