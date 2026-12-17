#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

// Простой biquad (RBJ low-pass), без аллокаций в аудиопотоке
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void setLowpass (double sr, double freq, double q = 0.7071)
    {
        freq = juce::jlimit (10.0, sr * 0.45, freq);
        const double w0 = juce::MathConstants<double>::twoPi * freq / sr;
        const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b0 = (float) (((1.0 - cw) * 0.5) / a0);
        b1 = (float) ((1.0 - cw) / a0);
        b2 = b0;
        a1 = (float) ((-2.0 * cw) / a0);
        a2 = (float) ((1.0 - alpha) / a0);
    }

    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    void reset() { z1 = z2 = 0; }
};

class GuitarToBassProcessor : public juce::AudioProcessor
{
public:
    GuitarToBassProcessor();
    ~GuitarToBassProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Guitar To Bass"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    double sr = 44100.0;

    // детектор основного тона (делитель частоты)
    Biquad preFilter1, preFilter2;   // выделяем основной тон гитары
    Biquad octLP1, octLP2;           // сглаживаем прямоугольник -> «бас»
    Biquad subLP1, subLP2;
    Biquad dryLP1, dryLP2;           // низы исходного сигнала

    float env = 0.0f;                // огибающая
    bool  schmittHigh = false;
    bool  flip1 = false;             // f / 2
    bool  flip2 = false;             // f / 4
    float envAttack = 0.0f, envRelease = 0.0f;
    float lastTone = -1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitarToBassProcessor)
};
