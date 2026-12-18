#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace Params;

namespace
{
// a dial: 0 to 10, shown with one decimal (or as given)
std::unique_ptr<juce::AudioParameterFloat> dial (int i, const juce::String& name, float def, std::function<juce::String (float, int)> text = {})
{
    auto attrs = juce::AudioParameterFloatAttributes().withStringFromValueFunction (text ? text : [] (float v, int) { return juce::String (v, 1); });
    return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id (i), 1 }, name, juce::NormalisableRange<float> (0.0f, 10.0f), def, attrs);
}
std::unique_ptr<juce::AudioParameterChoice> choice (int i, const juce::String& name, const juce::StringArray& names, int def)
{
    return std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id (i), 1 }, name, names, def);
}
std::unique_ptr<juce::AudioParameterBool> toggle (int i, const juce::String& name, bool def)
{
    return std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id (i), 1 }, name, def);
}
juce::String secText (float s) { return s < 1.0f ? juce::String (juce::roundToInt (s * 1000.0f)) + " ms" : juce::String (s, 2) + " s"; }
juce::String panText (float v)
{
    const int p = juce::roundToInt ((v - 5.0f) * 20.0f);
    return p == 0 ? juce::String ("Centre") : (p < 0 ? "L " + juce::String (-p) : "R " + juce::String (p));
}

// the starting patch: one saw as you play, and three echoes of it in octaves, each a little later
// and running a little fast or slow, so they ripple apart and come back together. 5-8 wait, switched off.
struct ShadowDefault { bool on; int follow, delay; float speed; int repeats; int wave, coarse; float fine, tone, pan, level; bool tape; };
const ShadowDefault shadowDefaults[Wisp::numShadows] {
    //  on    follows delay  speed    repeats wave coarse fine  tone  pan   level tape
    { true,  0,  0,  0.0f,     0,   2,    0,   0.0f, 5.0f, 5.0f, 6.5f, false },   // saw, as you play
    { true,  0,  3,  0.1416f,  3,   1,   12,   3.0f, 5.5f, 2.5f, 5.5f, false },   // an octave up, 1/8 dot behind, a touch fast (1.014x)
    { true,  0,  5, -0.10f,    3,   3,  -12,  -3.0f, 4.0f, 7.5f, 5.5f, false },   // an octave down, 1/4 dot behind, a touch slow (0.986x)
    { true,  0,  6, -0.14f,    5,   0,   24,   0.0f, 6.0f, 6.0f, 4.0f, false },   // two octaves up, 1/2 behind, slower still (0.973x), longest tail
    { false, 0, 11, -0.7071f,  2,   3,    0,   0.0f, 3.5f, 4.0f, 5.5f, true  },   // two bars behind at half speed: an octave down on tape
    { false, 2,  2,  0.0f,     2,   0,   12,   0.0f, 6.0f, 8.5f, 4.5f, false },   // a quick shadow of oscillator 2
    { false, 0,  8, -0.2f,     8,   2,    7,   0.0f, 4.5f, 3.0f, 4.5f, false },   // a fifth up, a bar behind, looping
    { false, 5, 12, -1.0f,     1,   0,    0,   0.0f, 3.0f, 5.0f, 6.0f, true  },   // the deepest: 4 bars behind oscillator 5, quarter speed
};
} // namespace

WispProcessor::WispProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "WISP", createLayout())
{
    events.reserve (1024);
}

int WispProcessor::followSetting (int shadow) const
{
    return followSource (shadow, juce::roundToInt (raw (shadowParam (shadow, sFollow))));
}

juce::AudioProcessorValueTreeState::ParameterLayout WispProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back (choice (voiceMode, "Voice Mode", voiceModeNames, 0));
    p.push_back (dial (glide, "Glide", 0.0f, [] (float v, int) { return v <= 0.0f ? juce::String ("Off") : secText (glideSec (v)); }));
    p.push_back (dial (attack, "Attack", 1.5f, [] (float v, int) { return secText (attackSec (v)); }));
    p.push_back (dial (decay, "Decay", 5.0f, [] (float v, int) { return secText (decaySec (v)); }));
    p.push_back (dial (sustain, "Sustain", 5.0f));
    p.push_back (dial (release, "Release", 5.0f, [] (float v, int) { return secText (releaseSec (v)); }));
    p.push_back (dial (cutoff, "Cutoff", 6.5f, [] (float v, int) { const float hz = cutoffHz (v); return hz < 1000.0f ? juce::String (juce::roundToInt (hz)) + " Hz" : juce::String (hz / 1000.0f, 2) + " kHz"; }));
    p.push_back (dial (resonance, "Resonance", 2.5f));
    p.push_back (dial (drift, "Drift", 2.5f));
    p.push_back (dial (spring, "Spring", 4.0f));
    p.push_back (dial (wow, "Wow", 3.0f));
    p.push_back (dial (master, "Master", 7.0f));

    for (int k = 0; k < Wisp::numShadows; ++k)
    {
        const auto& d = shadowDefaults[k];
        const juce::String n = "Osc " + juce::String (k + 1) + " ";
        p.push_back (toggle (shadowParam (k, sOn), n + "On", d.on));
        p.push_back (toggle (shadowParam (k, sTape), n + "Pitch Free", d.tape));
        p.push_back (choice (shadowParam (k, sDelay), n + "Delay", delayNames, d.delay));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id (shadowParam (k, sSpeed)), 1 }, n + "Speed",
                                                                  juce::NormalisableRange<float> (-1.0f, 1.0f), d.speed,
                                                                  juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return speedText (v); })));
        p.push_back (choice (shadowParam (k, sRepeats), n + "Repeats", repeatNames, d.repeats));
        p.push_back (choice (shadowParam (k, sWave), n + "Wave", waveNames, d.wave));
        p.push_back (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { id (shadowParam (k, sCoarse)), 1 }, n + "Coarse", -24, 24, d.coarse,
                                                                juce::AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return (v > 0 ? "+" : "") + juce::String (v) + " st"; })));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id (shadowParam (k, sFine)), 1 }, n + "Fine",
                                                                  juce::NormalisableRange<float> (-50.0f, 50.0f), d.fine,
                                                                  juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return (v > 0.05f ? "+" : "") + juce::String (v, 1) + " ct"; })));
        p.push_back (dial (shadowParam (k, sTone), n + "Tone", d.tone));
        p.push_back (dial (shadowParam (k, sPan), n + "Pan", d.pan, [] (float v, int) { return panText (v); }));
        p.push_back (dial (shadowParam (k, sLevel), n + "Level", d.level));
        p.push_back (choice (shadowParam (k, sFollow), n + "Follows", followNames (k), followChoice (k, d.follow)));
    }
    return { p.begin(), p.end() };
}

bool WispProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void WispProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate);
    scratch.setSize (2, juce::jmax (512, samplesPerBlock));
}

bool WispProcessor::wouldLoop (int shadow, int source) const
{
    // walk up the chain from the new source; if it ever comes back to this oscillator, it's a circle
    int s = source, steps = 0;
    while (s > 0 && steps++ <= Wisp::numShadows)
    {
        if (s - 1 == shadow) return true;
        s = followSetting (s - 1);
    }
    return false;
}

void WispProcessor::readSettings()
{
    auto& s = settings;
    s.mono = raw (voiceMode) > 0.5f;
    s.glide = glideSec (raw (glide));
    s.attack = attackSec (raw (attack));
    s.decay = decaySec (raw (decay));
    s.sustain = raw (sustain) * 0.1f;
    s.release = releaseSec (raw (release));
    s.cutoffHz = cutoffHz (raw (cutoff));
    s.resonance = raw (resonance);
    s.drift = raw (drift);
    s.spring = raw (spring);
    s.wow = raw (wow);
    s.master = raw (master);
    for (int k = 0; k < Wisp::numShadows; ++k)
    {
        auto& sh = s.shadow[k];
        sh.on = raw (shadowParam (k, sOn)) > 0.5f;
        sh.tape = raw (shadowParam (k, sTape)) > 0.5f;
        sh.delayBeats = delayBeats[juce::jlimit (0, numDelays - 1, juce::roundToInt (raw (shadowParam (k, sDelay))))];
        sh.speed = speedRatio (raw (shadowParam (k, sSpeed)));
        sh.repeats = repeatCounts[juce::jlimit (0, 8, juce::roundToInt (raw (shadowParam (k, sRepeats))))];
        sh.wave = juce::jlimit (0, 4, juce::roundToInt (raw (shadowParam (k, sWave))));
        sh.tune = (float) juce::roundToInt (raw (shadowParam (k, sCoarse))) + raw (shadowParam (k, sFine)) * 0.01f;
        sh.tone = raw (shadowParam (k, sTone));
        sh.pan = (raw (shadowParam (k, sPan)) - 5.0f) * 0.2f;
        sh.level = raw (shadowParam (k, sLevel)) * 0.1f;
        // an oscillator caught in a circle (only possible via automation) just follows the keys
        const int src = followSetting (k);
        sh.follow = src > 0 && wouldLoop (k, src) ? 0 : src;
    }
}

void WispProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    readSettings();

    Wisp::HostTime host;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            host.playing = pos->getIsPlaying();
            if (auto b = pos->getBpm()) host.bpm = *b;
            if (auto q = pos->getPpqPosition()) host.ppq = *q;
            if (auto sig = pos->getTimeSignature()) { host.sigNum = sig->numerator; host.sigDen = sig->denominator; }
        }

    events.clear();
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        if (msg.isNoteOn()) { events.push_back ({ m.samplePosition, true, msg.getNoteNumber(), msg.getFloatVelocity() }); youPlayed.fetch_add (1); }
        else if (msg.isNoteOff()) events.push_back ({ m.samplePosition, false, msg.getNoteNumber(), 0.0f });
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            for (int n = 0; n < 128; ++n) events.push_back ({ m.samplePosition, false, n, 0.0f });
        if (events.size() >= events.capacity() - 130) break;   // never grow on the audio thread
    }

    const int n = buffer.getNumSamples();
    if (scratch.getNumSamples() < n) scratch.setSize (2, n, false, false, true);   // only if the host lied about the block size
    engine.process (scratch.getWritePointer (0), scratch.getWritePointer (1), n, events, settings, host);

    if (buffer.getNumChannels() >= 2)
    {
        buffer.copyFrom (0, 0, scratch, 0, 0, n);
        buffer.copyFrom (1, 0, scratch, 1, 0, n);
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);
    }
    else if (buffer.getNumChannels() == 1)
    {
        buffer.copyFrom (0, 0, scratch, 0, 0, n);
        buffer.addFrom (0, 0, scratch, 1, 0, n);
        buffer.applyGain (0, 0, n, 0.5f);
    }
}

void WispProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("page", page.load(), nullptr);
    state.setProperty ("display", display.load(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void WispProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            apvts.replaceState (state);
            page.store (juce::jlimit (0, 1, (int) state.getProperty ("page", 0)));
            display.store (juce::jlimit (0, 1, (int) state.getProperty ("display", 0)));
        }
}

juce::AudioProcessorEditor* WispProcessor::createEditor() { return new WispEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new WispProcessor(); }
