#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "core/EqEngine.h"
#include "core/LinearPhase.h"
#include "core/SharedLink.h"
#include "Analyzer.h"
#include "Parameters.h"
#include "Presets.h"

#ifndef RQ_IS_POST
 #define RQ_IS_POST 0
#endif

namespace rq
{
struct LinkStatus
{
    int group = -1;          // 0-based, -1 = none
    bool partnerAlive = false; // Pre: a Post is linked. Post: its Pre is alive.
    bool rateMismatch = false;
    bool sharedWithOther = false; // Post: another Post reads the same Pre
    bool movedOnLoad = false;     // Pre: restored link was taken (duplicated track), moved
    int movedFrom = -1;
    juce::String partnerName;
};

class ReciprocalProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
    static constexpr bool isPost = RQ_IS_POST != 0;

    ReciprocalProcessor();
    ~ReciprocalProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return isPost ? "Reciprocal Post" : "Reciprocal Pre"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    void updateTrackProperties (const TrackProperties& properties) override;

    // ---------------------------------------------------------------- GUI API
    juce::UndoManager undo;
    juce::AudioProcessorValueTreeState apvts;
    PresetManager presets { apvts };

    LinkStatus linkStatus() const;
    bool selectLinkGroup (int g);   // Pre: claim group; Post: follow group
    void setPostAuto();             // Post: auto-pair with newest unpaired Pre
    bool postIsAuto() const noexcept { return autoLink.load(); }

    SpectrumTap tapIn, tapOut;
    std::atomic<int> editorsOpen { 0 };
    double getCurrentSampleRate() const noexcept { return sampleRateUsed.load(); }
    int getCurrentLatency() const noexcept { return latencyNow.load(); }

    std::array<std::atomic<float>, kMaxBands> dynOffsetUi {};  // Pre: live dynamic gain (dB)
    bool getUiFrame (LinkFrame& out);                           // Post: last frame received

    // A/B (Pre)
    int getAB() const noexcept { return abCurrent; }
    void switchAB (int slot);
    void copyAToB();

    int displayRange = 12;  // GUI only, saved with state
    juce::String trackName;

private:
    void timerCallback() override;
    void handleAsyncUpdate() override;
    void process (juce::AudioBuffer<float>& buffer, bool forceBypass);
    void processPre (int n, int nch, bool forceBypass);
    void processPost (int n, int nch, bool forceBypass);
    void resolvePostGroup();
    void buildFirIfNeeded();
    void setLatencyAsync (int samples);
    void writeDelay (int n, int nch);
    void readDelayInto (int n, int nch, int delay);

    struct FirWorker : juce::Thread
    {
        explicit FirWorker (ReciprocalProcessor& p) : juce::Thread ("ReciprocalEQ FIR"), owner (p) {}
        void run() override
        {
            while (! threadShouldExit())
            {
                owner.buildFirIfNeeded();
                wait (30);
            }
        }
        ReciprocalProcessor& owner;
    };

    params::ParamCache cache;
    const uint32_t instanceId;
    std::atomic<int> group { -1 };
    std::atomic<bool> autoLink { true };
    std::atomic<bool> postResolved { false };
    std::atomic<int> desiredGroup { -1 };
    int resolveWaitBlocks = 0;
    std::atomic<bool> movedOnLoad { false };
    std::atomic<int> movedFrom { -1 };
    std::atomic<bool> rateMismatch { false };

    std::atomic<double> sampleRateUsed { 48000.0 };
    std::atomic<int> latencyNow { 0 };
    std::atomic<int> latencyPending { 0 };
    bool prepared = false;

    PreEngine preEngine;
    PostEngine postEngine;
    std::unique_ptr<LinkFrame> frame, readFrame, uiFrame;
    bool frameValid = false;
    juce::SpinLock uiLock;
    bool uiFrameValid = false;
    uint64_t seq = 0;
    EqParams eq;

    // linear phase
    PartitionedConvolver conv;
    static constexpr int kPartition = 256;
    FirWorker worker { *this };
    juce::SpinLock staticLock;
    StaticResponse postStatic;      // Post: written by audio thread
    int postQuality = 1;
    bool postStaticValid = false;
    uint32_t builtHash = 0;
    int builtN = 0;
    int lastPhase = 0;

    // buffers
    std::vector<double> buf[2], scratch[2];
    std::vector<double> delay[2];
    int delayPos = 0;
    double* ptr[2] {};

    // A/B
    std::array<juce::ValueTree, 2> abStates;
    int abCurrent = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReciprocalProcessor)
};

} // namespace rq
