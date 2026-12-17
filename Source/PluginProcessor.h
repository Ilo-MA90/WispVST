#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include "Engine.h"

class WispProcessor : public juce::AudioProcessor
{
public:
    WispProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Wisp"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // who each oscillator follows, as set: 0 = the keys, 1..8 = that oscillator
    int followSetting (int shadow) const;
    // would following `source` make oscillators chase each other in a circle?
    bool wouldLoop (int shadow, int source) const;

    juce::AudioProcessorValueTreeState apvts;
    Wisp::Engine engine;
    std::atomic<juce::uint32> youPlayed { 0 };   // the clock's centre glows as you play
    std::atomic<int> page { 0 };                 // oscillators 1-4 or 5-8 on show (kept with the project)
    std::atomic<int> display { 0 };              // the screen: 0 OSC (oscilloscope), 1 CLOCK (kept with the project)

    float raw (int p) const { return apvts.getRawParameterValue (Params::id (p))->load(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void readSettings();
    Wisp::Settings settings;
    std::vector<Wisp::NoteEvent> events;
    juce::AudioBuffer<float> scratch;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WispProcessor)
};
