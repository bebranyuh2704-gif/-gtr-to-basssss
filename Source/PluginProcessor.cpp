#include "PluginProcessor.h"

using APVTS = juce::AudioProcessorValueTreeState;

GuitarToBassProcessor::GuitarToBassProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
}

APVTS::ParameterLayout GuitarToBassProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "octave", 1 }, "Bass (-1 oct)",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 1.0f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "sub", 1 }, "Sub (-2 oct)",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.0f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "dry", 1 }, "Dry (low)",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.25f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "tone", 1 }, "Tone (Hz)",
        juce::NormalisableRange<float> (80.0f, 1000.0f, 1.0f, 0.5f), 260.0f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "gate", 1 }, "Gate",
        juce::NormalisableRange<float> (0.0f, 0.2f, 0.0005f, 0.5f), 0.01f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "out", 1 }, "Output (dB)",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f));

    return { p.begin(), p.end() };
}

bool GuitarToBassProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == l.getMainInputChannelSet();
}

void GuitarToBassProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;

    // Выделяем основной тон: НЧ-фильтр ~ 450 Гц, 4-й порядок
    preFilter1.setLowpass (sr, 450.0);
    preFilter2.setLowpass (sr, 450.0);

    envAttack  = 1.0f - std::exp (-1.0f / (0.003f * (float) sr));
    envRelease = 1.0f - std::exp (-1.0f / (0.120f * (float) sr));

    for (auto* f : { &preFilter1, &preFilter2, &octLP1, &octLP2,
                     &subLP1, &subLP2, &dryLP1, &dryLP2 })
        f->reset();

    env = 0.0f;
    schmittHigh = flip1 = flip2 = false;
    lastTone = -1.0f;
}

void GuitarToBassProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh = buffer.getNumChannels();
    const int n     = buffer.getNumSamples();

    const float octLevel = apvts.getRawParameterValue ("octave")->load();
    const float subLevel = apvts.getRawParameterValue ("sub")->load();
    const float dryLevel = apvts.getRawParameterValue ("dry")->load();
    const float tone     = apvts.getRawParameterValue ("tone")->load();
    const float gate     = apvts.getRawParameterValue ("gate")->load();
    const float outGain  = juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("out")->load());

    if (tone != lastTone)
    {
        lastTone = tone;
        octLP1.setLowpass (sr, tone);
        octLP2.setLowpass (sr, tone);
        subLP1.setLowpass (sr, tone * 0.6);
        subLP2.setLowpass (sr, tone * 0.6);
        dryLP1.setLowpass (sr, tone * 1.5);
        dryLP2.setLowpass (sr, tone * 1.5);
    }

    auto* ch0 = buffer.getWritePointer (0);

    for (int i = 0; i < n; ++i)
    {
        // моно-сумма входа
        float in = ch0[i];
        for (int c = 1; c < numCh; ++c)
            in += buffer.getReadPointer (c)[i];
        in /= (float) numCh;

        // выделяем основной тон
        const float fund = preFilter2.process (preFilter1.process (in));

        // огибающая
        const float a = std::abs (fund);
        env += (a > env ? envAttack : envRelease) * (a - env);

        const bool open = env > gate;

        // триггер Шмитта с гистерезисом, привязанным к огибающей
        const float th = juce::jmax (gate * 0.5f, env * 0.25f);
        if (open)
        {
            if (! schmittHigh && fund > th)
            {
                schmittHigh = true;
                flip1 = ! flip1;               // делим частоту на 2
                if (flip1) flip2 = ! flip2;    // и ещё раз на 2
            }
            else if (schmittHigh && fund < -th)
            {
                schmittHigh = false;
            }
        }

        const float envShape = open ? juce::jmin (env * 4.0f, 1.0f) : 0.0f;

        const float sq1 = (flip1 ? 1.0f : -1.0f) * envShape;
        const float sq2 = (flip2 ? 1.0f : -1.0f) * envShape;

        const float bass = octLP2.process (octLP1.process (sq1));
        const float sub  = subLP2.process (subLP1.process (sq2));
        const float dry  = dryLP2.process (dryLP1.process (in));

        const float y = (bass * octLevel + sub * subLevel * 1.2f + dry * dryLevel) * outGain;

        for (int c = 0; c < numCh; ++c)
            buffer.getWritePointer (c)[i] = y;
    }
}

juce::AudioProcessorEditor* GuitarToBassProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor (*this);
}

void GuitarToBassProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void GuitarToBassProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GuitarToBassProcessor();
}
