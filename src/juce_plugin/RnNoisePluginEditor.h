#pragma once

#include "RnNoiseAudioProcessor.h"

//==============================================================================
class RnNoiseAudioProcessorEditor : public juce::AudioProcessorEditor, public juce::Timer {
public:
    explicit RnNoiseAudioProcessorEditor(RnNoiseAudioProcessor &p,
                                         juce::AudioProcessorValueTreeState &vts);

    ~RnNoiseAudioProcessorEditor() override;

    void resized() override;

    void paint(juce::Graphics &g) override;

    void visibilityChanged() override;

    void timerCallback() override;

private:
    typedef juce::AudioProcessorValueTreeState::SliderAttachment SliderAttachment;
    typedef juce::AudioProcessorValueTreeState::ButtonAttachment ButtonAttachment;

    juce::AudioProcessorValueTreeState &m_valueTreeState;

    juce::Label m_headerLabel;

    juce::Label m_vadThresholdLabel;
    juce::Slider m_vadThresholdSlider;
    std::unique_ptr<SliderAttachment> m_vadThresholdAttachment;

    juce::Label m_vadGracePeriodLabel;
    juce::Slider m_vadGracePeriodSlider;
    std::unique_ptr<SliderAttachment> m_vadGracePeriodAttachment;

    juce::Label m_vadRetroactiveGracePeriodLabel;
    juce::Slider m_vadRetroactiveGracePeriodSlider;
    std::unique_ptr<SliderAttachment> m_vadRetroactiveGracePeriodAttachment;

    juce::Label m_mixLabel;
    juce::Slider m_mixSlider;
    std::unique_ptr<SliderAttachment> m_mixAttachment;

    juce::ToggleButton m_monoSumButton;
    std::unique_ptr<ButtonAttachment> m_monoSumAttachment;

    juce::Label m_statsHeaderLabel;
    juce::Label m_statsVadGraceBlocksLabel;
    juce::Label m_statsRetroactiveVadGraceBlocksLabel;
    juce::Label m_statsLatencyLabel;

    RnNoiseAudioProcessor &m_processorRef;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RnNoiseAudioProcessorEditor)
};
