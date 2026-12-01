#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "DSP/ToneMatch.h"
#include <atomic>
#include <memory>

class AmpMatchProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    AmpMatchProcessor();
    ~AmpMatchProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    // ---- tonmatchning (anropas från GUI-tråden) ----
    void addReferenceFiles (const juce::Array<juce::File>& files);
    void clearReferences();
    void startCapture();
    void stopCapture();
    void runMatch();
    void resetMatch();

    bool  isCapturing() const     { return capturing.load(); }
    float capturedSeconds() const { return captureSr > 0 ? (float) capturePos.load() / (float) captureSr : 0.0f; }
    float maxCaptureSeconds() const { return kMaxCaptureSec; }
    bool  isBusy() const          { return busy.load(); }
    float progress() const        { return progressValue.load(); }
    bool  canMatch() const        { return ! refs.empty() && capturedDI.size() > (size_t) (3 * captureSr) && ! busy.load(); }

    juce::StringArray referenceNames() const;
    juce::String status;          // visas i GUI:t
    bool hasCurve = false;
    am::Bands curve {}, refDb {}, ownDb {};
    bool hasRef = false, hasOwn = false;

private:
    static constexpr float kMaxCaptureSec = 30.0f;
    void timerCallback() override;
    void rebuildCombinedReference();
    void requestFirUpdate() { firDirty = true; }
    void designFirNow (bool direct);
    void finalizeCapture();
    bool wasCapturing = false;

    am::AmpSim amp;
    am::FIR fir;
    std::vector<float> monoIn, wet, firOut;
    int maxBlock = 512;
    double sr = 48000.0;
    float matchMix = 0.0f, outGain = 1.0f;

    // inspelning av torr gitarr
    std::vector<float> captureBuf, capturedDI;
    std::atomic<int>  capturePos { 0 };
    std::atomic<bool> capturing { false };
    double captureSr = 48000.0;

    // FIR-byte mellan trådar
    juce::SpinLock tapsLock;
    std::vector<float> pendingTaps;
    std::atomic<bool> tapsPending { false };
    std::atomic<bool> curveActive { false };
    bool firDirty = false;
    float lastAmount = -1.0f;

    // referenser
    struct Ref { juce::String name; am::Analysis analysis; };
    std::vector<Ref> refs;
    am::Analysis combinedRef;

    juce::AudioFormatManager formats;
    juce::ThreadPool pool { 1 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<bool> busy { false };
    std::atomic<float> progressValue { 0.0f };

    std::atomic<float>* pModel = nullptr; std::atomic<float>* pGain = nullptr;
    std::atomic<float>* pBass = nullptr;  std::atomic<float>* pMid = nullptr;
    std::atomic<float>* pTreble = nullptr; std::atomic<float>* pPresence = nullptr;
    std::atomic<float>* pMaster = nullptr; std::atomic<float>* pGate = nullptr;
    std::atomic<float>* pCab = nullptr;   std::atomic<float>* pMatchOn = nullptr;
    std::atomic<float>* pAmount = nullptr; std::atomic<float>* pMatchGain = nullptr;
    std::atomic<float>* pOutput = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpMatchProcessor)
};
