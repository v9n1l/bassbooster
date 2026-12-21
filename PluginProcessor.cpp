#include "PluginProcessor.h"
#include "PluginEditor.h"

BassBoosterProcessor::BassBoosterProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout BassBoosterProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    // Частота, на которой усиливаем бас (Гц)
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "freq", 1 }, "Frequency",
        NormalisableRange<float> (20.0f, 250.0f, 0.1f, 0.5f), 60.0f,
        AudioParameterFloatAttributes().withLabel ("Hz")));

    // Усиление на этой частоте (дБ)
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "boost", 1 }, "Boost",
        NormalisableRange<float> (-12.0f, 18.0f, 0.1f), 6.0f,
        AudioParameterFloatAttributes().withLabel ("dB")));

    // Ширина полосы (Q): меньше = шире, больше = уже
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "q", 1 }, "Width (Q)",
        NormalisableRange<float> (0.3f, 4.0f, 0.01f), 1.0f));

    // Гармоники: добавляют "звук" баса, чтобы он был слышен на маленьких колонках
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "harm", 1 }, "Harmonics",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 20.0f,
        AudioParameterFloatAttributes().withLabel ("%")));

    // Насколько сильно насыщать гармоники
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "drive", 1 }, "Drive",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 30.0f,
        AudioParameterFloatAttributes().withLabel ("%")));

    // Срез самых нижних частот (убирает ненужный гул)
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "lowcut", 1 }, "Low Cut",
        NormalisableRange<float> (10.0f, 60.0f, 0.1f), 20.0f,
        AudioParameterFloatAttributes().withLabel ("Hz")));

    // Громкость на выходе (дБ)
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "out", 1 }, "Output",
        NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("dB")));

    return { p.begin(), p.end() };
}

void BassBoosterProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) samplesPerBlock, 2 };

    peakFilter.prepare (spec);
    bandFilter.prepare (spec);
    lowCutFilter.prepare (spec);
    bandBuffer.setSize (2, samplesPerBlock);

    updateFilters();
}

bool BassBoosterProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
}

void BassBoosterProcessor::updateFilters()
{
    const float freq   = apvts.getRawParameterValue ("freq")->load();
    const float boost  = apvts.getRawParameterValue ("boost")->load();
    const float q      = apvts.getRawParameterValue ("q")->load();
    const float lowcut = apvts.getRawParameterValue ("lowcut")->load();

    *peakFilter.state = *Coeffs::makePeakFilter (currentSampleRate, freq, q,
                                                 juce::Decibels::decibelsToGain (boost));

    // Для гармоник берём только низ: всё что ниже 1.5 x частоты
    *bandFilter.state = *Coeffs::makeLowPass (currentSampleRate, freq * 1.5f);

    *lowCutFilter.state = *Coeffs::makeHighPass (currentSampleRate, lowcut);
}

void BassBoosterProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numChannels = juce::jmin (buffer.getNumChannels(), 2);
    const int numSamples  = buffer.getNumSamples();

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    updateFilters();

    const float harm  = apvts.getRawParameterValue ("harm")->load()  / 100.0f;
    const float drive = apvts.getRawParameterValue ("drive")->load() / 100.0f;
    const float outG  = juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("out")->load());

    // 1) Копия сигнала для генерации гармоник
    if (bandBuffer.getNumSamples() < numSamples)
        bandBuffer.setSize (2, numSamples, false, false, true);

    for (int ch = 0; ch < numChannels; ++ch)
        bandBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

    {
        juce::dsp::AudioBlock<float> block (bandBuffer);
        auto sub = block.getSubBlock (0, (size_t) numSamples);
        juce::dsp::ProcessContextReplacing<float> ctx (sub);
        bandFilter.process (ctx);
    }

    // 2) Усиление выбранной частоты
    {
        juce::dsp::AudioBlock<float> block (buffer);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        peakFilter.process (ctx);
    }

    // 3) Добавляем насыщенные гармоники
    const float gain = 1.0f + drive * 8.0f;
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* out  = buffer.getWritePointer (ch);
        auto* band = bandBuffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
            out[i] += std::tanh (band[i] * gain) * harm * 0.5f;
    }

    // 4) Срез низа и громкость на выходе
    {
        juce::dsp::AudioBlock<float> block (buffer);
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        lowCutFilter.process (ctx);
    }

    buffer.applyGain (outG);

    const float pk = buffer.getMagnitude (0, numSamples);
    if (pk > outputPeak.load())
        outputPeak.store (pk);
}

juce::AudioProcessorEditor* BassBoosterProcessor::createEditor()
{
    return new BassBoosterEditor (*this);
}

void BassBoosterProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void BassBoosterProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BassBoosterProcessor();
}
