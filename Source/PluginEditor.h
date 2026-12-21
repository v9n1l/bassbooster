#pragma once

#include "PluginProcessor.h"

class BassBoosterEditor : public juce::AudioProcessorEditor,
                          private juce::Timer
{
public:
    explicit BassBoosterEditor (BassBoosterProcessor&);
    ~BassBoosterEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<SliderAttachment> attachment;
    };

    static constexpr int photoHeight = 480;
    static constexpr int controlsHeight = 150;
    static constexpr int numKnobs = 7;

    BassBoosterProcessor& processor;
    juce::Image photo;
    juce::Path carPath, shelfPath;
    juce::Random rng;
    Knob knobs[numKnobs];

    float level = 0.0f;   // сглаженный уровень сигнала
    float amount = 0.0f;  // сила тряски 0..1.4
    float phase = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BassBoosterEditor)
};
