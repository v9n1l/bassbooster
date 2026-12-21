#include "PluginEditor.h"
#include "BinaryData.h"

BassBoosterEditor::BassBoosterEditor (BassBoosterProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    photo = juce::ImageFileFormat::loadFrom (BinaryData::garage_jpg,
                                             (size_t) BinaryData::garage_jpgSize);

    // Контуры в координатах исходного фото 1448 x 1086
    const float k = photo.isValid() ? photo.getWidth() / 1448.0f : 1.0f;

    static const float pts[][2] = {
        {52,640},{58,692},{100,728},{210,735},{225,770},{300,785},{385,770},{415,740},
        {1030,730},{1045,770},{1120,785},{1210,770},{1235,730},{1380,690},{1390,630},
        {1370,560},{1330,520},{1260,485},{1200,480},{1110,440},{1050,375},{960,358},
        {700,358},{620,378},{520,445},{400,490},{300,505},{150,540},{105,560},{60,610} };

    carPath.startNewSubPath (pts[0][0] * k, pts[0][1] * k);
    for (auto& pt : pts)
        carPath.lineTo (pt[0] * k, pt[1] * k);
    carPath.closeSubPath();

    shelfPath.addRectangle (0.0f, 215.0f * k, 140.0f * k, 335.0f * k);

    const char* ids[numKnobs]    = { "freq", "boost", "q", "harm", "drive", "lowcut", "out" };
    const char* names[numKnobs]  = { "Frequency", "Boost", "Width", "Harmonics", "Drive", "Low Cut", "Output" };
    const char* suffix[numKnobs] = { " Hz", " dB", "", " %", " %", " Hz", " dB" };

    for (int i = 0; i < numKnobs; ++i)
    {
        auto& kb = knobs[i];

        kb.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        kb.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 18);
        kb.slider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffff5a3c));
        kb.slider.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        kb.slider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        kb.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (kb.slider);

        kb.label.setText (names[i], juce::dontSendNotification);
        kb.label.setJustificationType (juce::Justification::centred);
        kb.label.setColour (juce::Label::textColourId, juce::Colour (0xffb8b6bd));
        addAndMakeVisible (kb.label);

        kb.attachment = std::make_unique<SliderAttachment> (processor.apvts, ids[i], kb.slider);
        kb.slider.setTextValueSuffix (suffix[i]);
    }

    setSize (640, photoHeight + controlsHeight);
    startTimerHz (30);
}

BassBoosterEditor::~BassBoosterEditor()
{
    stopTimer();
}

void BassBoosterEditor::timerCallback()
{
    const float peak = processor.outputPeak.exchange (0.0f);
    level = juce::jmax (peak, level * 0.86f);

    const float db = juce::Decibels::gainToDecibels (level, -100.0f);
    const float x = juce::jlimit (0.0f, 1.2f, (db + 36.0f) / 33.0f);
    amount = x * x;

    phase += 1.0f;
    repaint();
}

void BassBoosterEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff101114));
    if (! photo.isValid())
        return;

    const float W = (float) getWidth();
    const float s = W / (float) photo.getWidth();
    const float photoH = (float) photoHeight;
    const float cx = W * 0.5f, cy = photoH * 0.5f;
    const float a = amount;

    auto rnd = [this] { return rng.nextFloat() - 0.5f; };

    // Исходное положение: лёгкий зум 1.5%, чтобы при дрожи не были видны края
    const auto rest = juce::AffineTransform::scale (s)
                          .translated (-cx, -cy).scaled (1.015f).translated (cx, cy);

    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (0, 0, (int) W, photoHeight);

        // Гараж (чуть дрожит)
        g.drawImageTransformed (photo, rest.translated (rnd() * 6.0f * a, rnd() * 8.0f * a));

        auto drawLayer = [&] (const juce::Path& clip, const juce::AffineTransform& t)
        {
            juce::Graphics::ScopedSaveState layer (g);
            g.reduceClipRegion (clip, t);
            g.drawImageTransformed (photo, t);
        };

        // Полка с банками
        drawLayer (shelfPath, rest.translated (rnd() * 5.0f * a, rnd() * 12.0f * a));

        // Машина
        drawLayer (carPath, rest.rotated (rnd() * 0.02f * a, cx, photoH * 0.85f)
                                .translated (rnd() * 16.0f * a, rnd() * 22.0f * a));

        // Лампочка мигает
        const float u = W / 1448.0f;
        if (a > 0.02f)
        {
            const float lx = 707.0f * u, ly = 160.0f * u, r = 260.0f * u;
            const float alpha = juce::jlimit (0.0f, 0.6f, a * 0.5f * std::abs (std::sin (phase * 0.3f)));
            juce::ColourGradient gr (juce::Colours::white.withAlpha (alpha), lx, ly,
                                     juce::Colours::transparentWhite, lx + r, ly, true);
            g.setGradientFill (gr);
            g.fillEllipse (lx - r, ly - r, 2.0f * r, 2.0f * r);
        }

        // Волны от багажника
        const float rx = 1330.0f * u, ry = 570.0f * u;
        for (int i = 0; i < 3; ++i)
        {
            const float r = (std::fmod (phase * 3.2f + (float) i * 90.0f, 280.0f) + 30.0f) * u;
            const float alpha = juce::jmax (0.0f, a * 0.7f * (1.0f - r / (330.0f * u)));
            if (alpha > 0.01f)
            {
                g.setColour (juce::Colour (0xffff5a3c).withAlpha (alpha));
                g.drawEllipse (rx - r, ry - r, 2.0f * r, 2.0f * r, 3.0f);
            }
        }
    }

    g.setColour (juce::Colour (0xff17181c));
    g.fillRect (0, photoHeight, getWidth(), getHeight() - photoHeight);
}

void BassBoosterEditor::resized()
{
    auto area = getLocalBounds();
    area.removeFromTop (photoHeight);
    area.reduce (4, 6);

    const int w = area.getWidth() / numKnobs;
    for (auto& kb : knobs)
    {
        auto col = area.removeFromLeft (w);
        kb.label.setBounds (col.removeFromTop (20));
        kb.slider.setBounds (col);
    }
}
