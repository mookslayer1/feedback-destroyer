#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "SjamPresetBar.h"

class FeedbackDestroyerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                              private juce::Timer
{
public:
    explicit FeedbackDestroyerAudioProcessorEditor (FeedbackDestroyerAudioProcessor&);
    ~FeedbackDestroyerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void timerCallback() override;
    float xForFreq (double freq) const;
    float yForDb (float db) const;
    int nearestNotch (int x) const;

    FeedbackDestroyerAudioProcessor& proc;
    sjam::PresetBar presets;

    juce::TextButton startButton { "START" };
    juce::TextButton resetButton { "Reset" };

    juce::Slider lowLimitSlider, safetySlider, pushSlider, maxCutSlider;
    juce::ComboBox modeBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> lowLimitAttach, safetyAttach, pushAttach, maxCutAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAttach;

    // desk-first and sequential mode (v7.0)
    juce::ToggleButton deskToggle { "Desk first" }, seqToggle { "Sequence" };
    juce::ComboBox deskTargetBox;
    juce::Slider deskMaxSlider;
    juce::TextButton undoDeskButton { "Undo desk" };
    std::array<juce::ToggleButton, sjam::QuDesk::kTargets> seqButtons;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> deskAttach, seqAttach;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, sjam::QuDesk::kTargets> seqButtonAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> deskTargetAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> deskMaxAttach;

    juce::Rectangle<int> strip, heatStrip;
    int selected = -1;
    int hovered = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FeedbackDestroyerAudioProcessorEditor)
};
