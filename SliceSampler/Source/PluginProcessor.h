#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <cstring>
#include <atomic>
#include <vector>

class SliceSamplerProcessor : public juce::AudioProcessor
{
public:
    static constexpr int numSlots = 3;     // three samples
    static constexpr int numLanes = 4;     // lanes 0..2 = the sample banks, lane 3 = the loop that gets played
    static constexpr int outLane = 3;
    static constexpr int maxSteps = 32;
    static constexpr int maxSlices = 96;
    static constexpr int maxVoices = 24;
    static constexpr int minSliceSamples = 32;

    // Effect settings. Every slice has a set and every sample has a set; the sample's "FX scope" switch
    // decides which one is used (per slice = the slice's own, per sample = the sample's, for all its slices).
    struct Fx
    {
        int filterType = 0;            // 0 off, 1 low-pass, 2 high-pass, 3 band-pass
        float cutoff = 8000.f, res = 0.2f;
        int lfoDest = 0;               // 0 off, 1 filter, 2 pitch, 3 amp, 4 pan
        int lfoShape = 0;              // sine, triangle, square, saw, random
        float lfoRate = 4.f;           // Hz (used when lfoSync == 0)
        int lfoSync = 0;               // 0 free, 1..5 = 1 bar .. 1/16
        float lfoDepth = 0.5f;
        int retrig = 0;                // 0 off, 1..4 = 1/4 .. 1/32
        bool tapeStop = false;
        float tapeTime = 600.f;        // ms the slowdown takes
        float tapeStart = 0.5f;        // where it begins, as a fraction of the slice

        // comb filter: a short feedback delay that rings at combFreq (mix 0 = off)
        float combFreq = 220.f;        // Hz
        float combFb = 0.6f;           // feedback, 0..0.95
        float combMix = 0.f;

        // bitcrusher (off when bits = 16 and rate = 1)
        float crushBits = 16.f;        // bit depth, 2..16
        float crushRate = 1.f;         // sample-rate reduction: keep every Nth sample, 1..40
        float crushMix = 1.f;
    };

    // A slice is an independent region of one sample. `id` is stable, so grid cells keep pointing
    // at the right slice when slices are trimmed, reordered or re-pitched.
    struct Slice { int start = 0, end = 0, key = -1; float pitch = 0.f; int id = -1; bool reverse = false, loop = false; Fx fx; };

    // One grid cell: a slice (slot + stable slice id), plus per-step pitch (semitones), velocity, repeats, reverse.
    // Lanes 0..2 are BANKS: bank N only holds slices of sample N and is never played by the transport.
    // Lane 3 (outLane) is the LOOP: it holds slices from any bank and is what the sequencer plays.
    struct Cell
    {
        int slot = -1, sliceId = -1, semis = 0;
        float vel = 1.f;
        int retrig = 1;          // 1 = off, 2..8 = repeat the slice this many times inside the step
        bool rev = false;        // play this hit backwards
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

    // ---- Sample folder: Load opens it, Prev / Next / Random step through it ----
    juce::File getSampleFolder() const { return sampleFolder; }
    void setSampleFolder (const juce::File&);               // also remembered between sessions
    juce::Array<juce::File> listSampleFiles() const;        // audio files in the folder, in natural name order
    bool loadNeighbourFile (int slot, int direction);       // +1 next file, -1 previous; replaces that platter's sample
    int  loadRandomSamples();                               // a random file onto every platter; returns how many loaded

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

    // ---- Effects: edit the current target (the selected slice, or the sample, depending on the FX scope) ----
    bool isFxPerSlice() const { return pFxScope[activeSlot.load()]->load() < 0.5f; }
    Fx   getFx() const;
    void setFx (const Fx&);
    void copyFxToAllSlices();                          // current slice's effects -> every slice of this sample

    bool isSampleReversed (int slot) const { return pReverse[juce::jlimit (0, numSlots - 1, slot)]->load() > 0.5f; }
    // ---- Banks (the first three grid lanes): the slices you picked from each sample ----
    int  findInBank (int slot, int sliceId) const;           // step in the bank, or -1
    bool addToBank (int slot, int sliceId);                  // false if it is already there or the bank is full
    void removeFromBank (int slot, int sliceId);

    int  getSelected (int slot) const { return slots[(size_t) juce::jlimit (0, numSlots - 1, slot)].selected.load(); }

    void setSliceReverse (int index, bool on);
    void setSliceLoop (int index, bool on);

    // ---- Editing the sample itself (undoable; recorded so it survives save/reload) ----
    bool cropToRange (int start, int end) { return applyEdit (activeSlot.load(), 'c', start, end, true); }
    bool cutRange (int start, int end)    { return applyEdit (activeSlot.load(), 'x', start, end, true); }
    bool undoEdit();
    bool canUndo() const { return ! slots[(size_t) activeSlot.load()].undo.empty(); }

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
    void previewRange (int slot, int start, int end, bool on);   // loops the section while on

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

    struct EditOp { char type = 'c'; int a = 0, b = 0; };          // 'c' = crop to a..b, 'x' = cut a..b out
    struct SavedCell { int lane = 0, step = 0; Cell cell; };
    struct UndoState
    {
        juce::AudioBuffer<float> buffer;
        std::vector<Slice> slices;
        std::vector<EditOp> edits;
        std::vector<SavedCell> cells;
        int selected = 0;
    };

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
        Fx fx;                                         // used when this sample's FX scope is "per sample"
        std::vector<EditOp> edits;                     // replayed when a project is reloaded
        std::vector<UndoState> undo;
        SlotData() { for (auto& a : noteSlice) a.store (-1); }
    };

    struct Voice
    {
        bool active = false, releasing = false, loop = false, reverse = false;
        Fx fx;                                             // effects snapshot taken when the voice started
        float tapeSpeed = 1.f, tapeStep = 0.f;             // tape stop: playback speed 1 -> 0
        float crushPhase = 0.f, crushHold[2] { 0.f, 0.f }; // bitcrusher sample-and-hold
        bool tapeActive = false, tapeByRelease = false;
        int note = -1, slot = 0, slice = -1, lane = -1;    // lane >= 0: started by the grid
        double pos = 0.0, start = 0.0, end = 0.0, ratio = 1.0;
        float vel = 1.f, env = 0.f, relStep = 0.f;

        // retrigger: restart the slice every `retrigInterval` samples (retrigLeft < 0 = until released)
        double retrigInterval = 0.0, retrigClock = 0.0, xPos = 0.0;
        int retrigLeft = 0, xFade = 0;
        float retrigDecay = 1.f;

        // per-voice effects state
        float ic1[2] { 0.f, 0.f }, ic2[2] { 0.f, 0.f };    // filter
        double lfoPhase = 0.0;
        float lfoHold = 0.f;
        int ctlCount = 0;
    };

    static constexpr int combSize = 8192;              // comb delay line length (covers 40 Hz up to 192 kHz)
    struct CombState
    {
        float buf[2][combSize];
        int pos = 0;
        CombState() { std::memset (buf, 0, sizeof (buf)); }
    };

    struct PreviewEvent { int slot = 0, slice = 0, semis = 0; bool on = true; int start = -1, end = -1; };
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
    void startVoice (int slot, int sliceIdx, int note, float vel, float semis, int lane,
                     int retrig = 1, bool cellReverse = false);
    void startRegion (int slot, int sliceIdx, int start, int end, bool loop, bool reverse, int note,
                      float vel, float semis, int lane, int retrig, const Fx& fx);
    bool applyEdit (int slot, char type, int a, int b, bool withUndo);
    void pushUndo (int slot);
    void triggerCell (int lane, const Cell&);
    void computeSequencerEvents (int numSamples, SeqEvent* out, int& count);
    void renderVoices (juce::AudioBuffer<float>&, int start, int num);

    juce::File sampleFolder;
    juce::CriticalSection dataLock;
    juce::AudioFormatManager formatManager;
    std::array<SlotData, numSlots> slots;
    std::atomic<int> activeSlot { 0 };
    Grid grid;

    double hostSampleRate = 44100.0;
    double internalPpq = 0.0;
    bool internalActive = false;
    bool seqWasRunning = false;
    double currentBpm = 120.0;          // host tempo if there is one, else the internal tempo
    double stepLenSamples = 0.0, beatLenSamples = 0.0;
    juce::Random rng;                   // audio thread only

    Voice voices[maxVoices];
    CombState combState[maxVoices];                    // one delay line per voice (cleared when a voice starts)
    int stealIndex = 0;

    juce::AbstractFifo previewFifo { 64 };
    PreviewEvent previewBuf[64];

    std::atomic<float> *pGain, *pAttack, *pRelease, *pMode, *pStartNote, *pSens, *pBpm,
                       *pDivision, *pPlayMode, *pRoot, *pLoop, *pSwing, *pSteps, *pRate, *pSeqTempo,
                       *pGridOn;
    std::atomic<float>* pSamplePitch[numSlots];
    std::atomic<float>* pReverse[numSlots];
    std::atomic<float>* pFxScope[numSlots];            // 0 = per slice, 1 = per sample
    std::atomic<float>* pPoly;                         // 0 = mono (one slice at a time), 1 = poly

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SliceSamplerProcessor)
};
