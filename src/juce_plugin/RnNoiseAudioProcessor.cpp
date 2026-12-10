#include "RnNoiseAudioProcessor.h"
#include "RnNoisePluginEditor.h"

#include "common/RnNoiseCommonPlugin.h"

#include <algorithm>

/* RNNoise almost never gives a VAD probability of 1. Thus a threshold of 1 mutes all output.
 * The LADSPA plugin uses the same limit.
 */
static const float k_maxVadThreshold = 0.99f;

//==============================================================================
RnNoiseAudioProcessor::RnNoiseAudioProcessor()
        : AudioProcessor(BusesProperties()
                                 .withInput("Input", juce::AudioChannelSet::namedChannelSet(NUM_CHANNELS), true)
                                 .withOutput("Output", juce::AudioChannelSet::namedChannelSet(NUM_CHANNELS), true)
), m_parameters(*this, nullptr, juce::Identifier("RNNoise"),
                {
                        std::make_unique<juce::AudioParameterFloat>("vad_threshold",
                                                                    "VAD Threshold",
                                                                    0.0f,
                                                                    1.0f,
                                                                    0.85f),
                        std::make_unique<juce::AudioParameterInt>("vad_grace_period",
                                                                  "VAD Grace Period (10ms per unit)",
                                                                  0,
                                                                  500,
                                                                  20),
                        std::make_unique<juce::AudioParameterInt>("vad_retroactive_grace_period",
                                                                  "Retroactive VAD Grace Period (10ms per unit)",
                                                                  0,
                                                                  10,
                                                                  0),
                        std::make_unique<juce::AudioParameterFloat>("mix",
                                                                    "Mix",
                                                                    0.0f,
                                                                    1.0f,
                                                                    1.0f),
                        /* Most microphones are mono, even when Windows or the host present them
                         * as stereo. Denoising the channel average once halves the CPU cost.
                         */
                        std::make_unique<juce::AudioParameterBool>("mono_sum",
                                                                   "Mono sum",
                                                                   false)
                }) {
    m_vadThresholdParam = (juce::AudioParameterFloat *) m_parameters.getParameter("vad_threshold");
    m_vadGracePeriodParam = (juce::AudioParameterInt *) m_parameters.getParameter("vad_grace_period");
    m_vadRetroactiveGracePeriodParam = (juce::AudioParameterInt *) m_parameters.getParameter(
            "vad_retroactive_grace_period");
    m_mixParam = (juce::AudioParameterFloat *) m_parameters.getParameter("mix");
    m_monoSumParam = (juce::AudioParameterBool *) m_parameters.getParameter("mono_sum");

    m_parameters.addParameterListener("vad_retroactive_grace_period", this);
    updateLatency();
}

RnNoiseAudioProcessor::~RnNoiseAudioProcessor() {
    m_parameters.removeParameterListener("vad_retroactive_grace_period", this);
    cancelPendingUpdate();
}

void RnNoiseAudioProcessor::parameterChanged(const juce::String &parameterID, float newValue) {
    juce::ignoreUnused(parameterID, newValue);

    /* Hosts can change parameters on the audio thread. Report the latency on the message thread. */
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr
        && juce::MessageManager::getInstance()->isThisTheMessageThread()) {
        updateLatency();
    } else {
        triggerAsyncUpdate();
    }
}

void RnNoiseAudioProcessor::handleAsyncUpdate() {
    updateLatency();
}

void RnNoiseAudioProcessor::updateLatency() {
    const auto retroactiveVADGraceBlocks = static_cast<uint32_t>(m_vadRetroactiveGracePeriodParam->get());
    setLatencySamples(static_cast<int>(RnNoiseCommonPlugin::getLatencySamples(retroactiveVADGraceBlocks)));
}

//==============================================================================
const juce::String RnNoiseAudioProcessor::getName() const {
    return JucePlugin_Name;
}

bool RnNoiseAudioProcessor::acceptsMidi() const {
    return false;
}

bool RnNoiseAudioProcessor::producesMidi() const {
    return false;
}

double RnNoiseAudioProcessor::getTailLengthSeconds() const {
    return 0.0;
}

int RnNoiseAudioProcessor::getNumPrograms() {
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
    // so this should be at least 1, even if you're not really implementing programs.
}

int RnNoiseAudioProcessor::getCurrentProgram() {
    return 0;
}

void RnNoiseAudioProcessor::setCurrentProgram(int index) {
    juce::ignoreUnused(index);
}

const juce::String RnNoiseAudioProcessor::getProgramName(int index) {
    juce::ignoreUnused(index);
    return {};
}

void RnNoiseAudioProcessor::changeProgramName(int index, const juce::String &newName) {
    juce::ignoreUnused(index, newName);
}

//==============================================================================
void RnNoiseAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    juce::ignoreUnused(sampleRate, samplesPerBlock);

    const auto numChannels = getTotalNumInputChannels();
    m_rnNoisePlugin = std::make_shared<RnNoiseCommonPlugin>(static_cast<uint32_t>(numChannels));
    m_rnNoisePlugin->init();

    if (numChannels >= 2) {
        /* Hosts may send larger blocks than announced, so processAudio() works in slices. */
        m_monoBuffer.assign(static_cast<size_t>(std::max(samplesPerBlock, 512)), 0.0f);
        m_rnNoiseMonoPlugin = std::make_shared<RnNoiseCommonPlugin>(1u);
        m_rnNoiseMonoPlugin->init();
    } else {
        m_monoBuffer.clear();
        m_rnNoiseMonoPlugin.reset();
    }
    m_monoSumActive = false;
    updateLatency();
}

void RnNoiseAudioProcessor::releaseResources() {
    m_rnNoisePlugin.reset();
    m_rnNoiseMonoPlugin.reset();
}

void RnNoiseAudioProcessor::reset() {
    if (m_rnNoisePlugin) {
        m_rnNoisePlugin->reset();
    }
    if (m_rnNoiseMonoPlugin) {
        m_rnNoiseMonoPlugin->reset();
    }
}

std::shared_ptr<RnNoiseCommonPlugin> RnNoiseAudioProcessor::getActivePlugin() const {
    return m_monoSumActive ? m_rnNoiseMonoPlugin : m_rnNoisePlugin;
}

bool RnNoiseAudioProcessor::isBusesLayoutSupported(const BusesLayout &layouts) const {
    if (layouts.getMainInputChannelSet() == juce::AudioChannelSet::disabled()
        || layouts.getMainOutputChannelSet() == juce::AudioChannelSet::disabled())
        return false;

    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainInputChannelSet() == layouts.getMainOutputChannelSet();
}

void RnNoiseAudioProcessor::processBlock(juce::AudioBuffer<float> &buffer,
                                         juce::MidiBuffer &midiMessages) {
    juce::ignoreUnused(midiMessages);
    processAudio(buffer, false);
}

/* The bypassed output is the dry input, delayed by the reported latency.
 * RNNoise continues to process the input. Thus the queue has no old audio when the bypass ends.
 */
void RnNoiseAudioProcessor::processBlockBypassed(juce::AudioBuffer<float> &buffer,
                                                 juce::MidiBuffer &midiMessages) {
    juce::ignoreUnused(midiMessages);
    processAudio(buffer, true);
}

void RnNoiseAudioProcessor::processAudio(juce::AudioBuffer<float> &buffer, bool bypassed) {
    juce::ScopedNoDenormals noDenormals;

    auto totalNumInputChannels = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();
    auto numSamples = buffer.getNumSamples();

    // In case we have more outputs than inputs, this code clears any output
    // channels that didn't contain input data, (because these aren't
    // guaranteed to be empty - they may contain garbage).
    // This is here to avoid people getting screaming feedback
    // when they first compile a plugin, but obviously you don't need to keep
    // this code if your algorithm always overwrites all the output channels.
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear(i, 0, numSamples);

    const float *in[8] = {nullptr};
    float *out[8] = {nullptr};
    for (int channel = 0; channel < totalNumInputChannels; ++channel) {
        in[channel] = buffer.getReadPointer(channel);
        out[channel] = buffer.getWritePointer(channel);
    }

    if (!m_rnNoisePlugin) {
        buffer.clear();
        return;
    }

    const float dryMix = bypassed ? 1.0f : 1.0f - m_mixParam->get();
    const float vadThreshold = std::min(m_vadThresholdParam->get(), k_maxVadThreshold);
    const auto vadGrace = static_cast<uint32_t>(m_vadGracePeriodParam->get());
    const auto retroGrace = static_cast<uint32_t>(m_vadRetroactiveGracePeriodParam->get());

    const bool monoSum = m_rnNoiseMonoPlugin && !m_monoBuffer.empty()
                         && totalNumInputChannels >= 2 && m_monoSumParam->get();
    if (monoSum != m_monoSumActive) {
        /* The instance that takes over may hold audio from its last use. Start it clean.
         * Both modes have the same latency, so the switch only drops the queued audio.
         */
        (monoSum ? m_rnNoiseMonoPlugin : m_rnNoisePlugin)->reset();
        m_monoSumActive = monoSum;
    }

    if (monoSum) {
        const size_t total = static_cast<size_t>(numSamples);
        const size_t slice = m_monoBuffer.size();
        for (size_t pos = 0; pos < total; pos += slice) {
            const size_t n = std::min(slice, total - pos);
            /* in[c] and out[c] share memory. Read this slice before out[0] is written. */
            for (size_t i = 0; i < n; ++i) {
                float sum = 0.0f;
                for (int channel = 0; channel < totalNumInputChannels; ++channel)
                    sum += in[channel][pos + i];
                m_monoBuffer[i] = sum / static_cast<float>(totalNumInputChannels);
            }
            const float *monoIn[1] = {m_monoBuffer.data()};
            float *monoOut[1] = {out[0] + pos};
            m_rnNoiseMonoPlugin->process(monoIn, monoOut, n, vadThreshold, vadGrace, retroGrace, dryMix);
            for (int channel = 1; channel < totalNumInputChannels; ++channel)
                std::copy(out[0] + pos, out[0] + pos + n, out[channel] + pos);
        }
        return;
    }

    m_rnNoisePlugin->process(in, out, static_cast<size_t>(numSamples), vadThreshold,
                             vadGrace, retroGrace, dryMix);
}

//==============================================================================
bool RnNoiseAudioProcessor::hasEditor() const {
    return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor *RnNoiseAudioProcessor::createEditor() {
    return new RnNoiseAudioProcessorEditor(*this, m_parameters);
}

//==============================================================================
void RnNoiseAudioProcessor::getStateInformation(juce::MemoryBlock &destData) {
    auto state = m_parameters.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void RnNoiseAudioProcessor::setStateInformation(const void *data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));

    if (!xml || !xml->hasTagName(m_parameters.state.getType()))
        return;

    m_parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
    return new RnNoiseAudioProcessor();
}
