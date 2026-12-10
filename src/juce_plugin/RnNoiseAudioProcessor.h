#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <memory>
#include <vector>

class RnNoiseCommonPlugin;

class RnNoiseAudioProcessor : public juce::AudioProcessor,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private juce::AsyncUpdater {
public:
    RnNoiseAudioProcessor();

    ~RnNoiseAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;

    void releaseResources() override;

    void reset() override;

    bool isBusesLayoutSupported(const BusesLayout &layouts) const override;

    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

    using juce::AudioProcessor::processBlockBypassed;
    void processBlockBypassed(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

    juce::AudioProcessorEditor *createEditor() override;

    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;

    bool producesMidi() const override;

    double getTailLengthSeconds() const override;

    int getNumPrograms() override;

    int getCurrentProgram() override;

    void setCurrentProgram(int index) override;

    const juce::String getProgramName(int index) override;

    void changeProgramName(int index, const juce::String &newName) override;

    void getStateInformation(juce::MemoryBlock &destData) override;

    void setStateInformation(const void *data, int sizeInBytes) override;

private:
    void parameterChanged(const juce::String &parameterID, float newValue) override;

    void handleAsyncUpdate() override;

    void updateLatency();

    void processAudio(juce::AudioBuffer<float> &buffer, bool bypassed);

public:

    juce::AudioProcessorValueTreeState m_parameters;

    juce::AudioParameterFloat* m_vadThresholdParam;
    juce::AudioParameterInt* m_vadGracePeriodParam;
    juce::AudioParameterInt* m_vadRetroactiveGracePeriodParam;
    juce::AudioParameterFloat* m_mixParam;
    juce::AudioParameterBool* m_monoSumParam;

    std::shared_ptr<RnNoiseCommonPlugin> m_rnNoisePlugin;
    /* One RNNoise state for the average of all input channels, used while "Mono sum" is on. */
    std::shared_ptr<RnNoiseCommonPlugin> m_rnNoiseMonoPlugin;

    /* The RNNoise instance that processes audio now. The editor reads its statistics. */
    std::shared_ptr<RnNoiseCommonPlugin> getActivePlugin() const;

private:
    /* Channel average of the current slice. Allocated in prepareToPlay(), not on the audio thread. */
    std::vector<float> m_monoBuffer;
    std::atomic<bool> m_monoSumActive{false};

public:

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RnNoiseAudioProcessor)
};
