#pragma once
#include <juce_core/juce_core.h>

// Wisp's controls. Eight oscillators; each can play as you press a key, or follow you
// (or another oscillator) at its own delay and speed, like a shadow.
namespace Params
{
constexpr int numShadows = 8;   // the oscillators

// each oscillator's own controls, in this order
enum ShadowField { sOn, sTape, sDelay, sSpeed, sRepeats, sWave, sCoarse, sFine, sTone, sPan, sLevel, sFollow, perShadow };

enum Index
{
    voiceMode, glide,
    attack, decay, sustain, release,
    cutoff, resonance, drift,
    spring, wow, master,
    shadowBase,
    count = shadowBase + numShadows * perShadow
};

inline int shadowParam (int shadow, ShadowField f) { return shadowBase + shadow * perShadow + (int) f; }

inline juce::String id (int i)
{
    static const char* ids[] = { "voiceMode", "glide", "attack", "decay", "sustain", "release",
                                 "cutoff", "resonance", "drift", "spring", "wow", "master" };
    if (i < shadowBase) return ids[i];
    static const char* fields[] = { "On", "Tape", "Delay", "Speed", "Repeats", "Wave", "Coarse", "Fine", "Tone", "Pan", "Level", "Follow" };
    const int k = (i - shadowBase) / perShadow, f = (i - shadowBase) % perShadow;
    return "osc" + juce::String (k + 1) + fields[f];
}

// DELAY: how far behind the oscillator follows, in beats (quarter notes). NONE plays as you press the key.
inline const juce::StringArray delayNames { "NONE", "1/16", "1/8", "1/8 DOT", "1/4", "1/4 DOT", "1/2", "3 BEATS", "1 BAR", "5 BEATS", "6 BEATS", "2 BARS", "4 BARS" };
inline constexpr double delayBeats[] { 0.0, 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0, 16.0 };
constexpr int numDelays = 13;

// WAVE: five classic shapes
inline const juce::StringArray waveNames { "SINE", "TRIANGLE", "SAW", "SQUARE", "PULSE" };

// REPEATS: how many times it echoes; LOOP never fades
inline const juce::StringArray repeatNames { "1", "2", "3", "4", "6", "8", "12", "16", "LOOP" };
inline constexpr int repeatCounts[] { 1, 2, 3, 4, 6, 8, 12, 16, -1 };

inline const juce::StringArray voiceModeNames { "POLY", "MONO" };
inline float glideSec (float d) { return d <= 0.0f ? 0.0f : 0.005f * std::pow (400.0f, d * 0.1f); }   // off, then 5 ms - 2 s

// FOLLOWS: the keys, or any other oscillator. Oscillator k's list leaves itself out, so
// choice i (1..7) means oscillator i, skipping k.
inline juce::StringArray followNames (int k)
{
    juce::StringArray names { "KEYS" };
    for (int s = 1; s <= numShadows; ++s)
        if (s != k + 1) names.add ("OSC " + juce::String (s));
    return names;
}
inline int followSource (int k, int choice) { return choice <= 0 ? 0 : (choice < k + 1 ? choice : choice + 1); }   // 0 keys, 1..8 osc
inline int followChoice (int k, int source) { return source <= 0 ? 0 : (source < k + 1 ? source : source - 1); }

// SPEED: the dial runs -1..+1. The middle is exactly 1.00x; it creeps away slowly at first
// (the gentle Reich drift lives near the middle) and reaches 0.25x and 2x at the ends.
inline float speedRatio (float v)
{
    v = juce::jlimit (-1.0f, 1.0f, v);
    return std::exp2 (v < 0.0f ? -2.0f * v * v : v * v);
}
inline juce::String speedText (float v)
{
    const float s = speedRatio (v);
    return juce::String (s, s < 0.995f || s > 1.005f ? (std::abs (s - 1.0f) < 0.1f ? 3 : 2) : 2) + "x";
}

// the dials that are times
inline float attackSec (float d)  { return 0.001f * std::pow (3000.0f, d * 0.1f); }   // 1 ms - 3 s
inline float decaySec (float d)   { return 0.005f * std::pow (2000.0f, d * 0.1f); }   // 5 ms - 10 s
inline float releaseSec (float d) { return 0.005f * std::pow (2000.0f, d * 0.1f); }   // 5 ms - 10 s
inline float cutoffHz (float d)   { return 40.0f * std::pow (450.0f, d * 0.1f); }     // 40 Hz - 18 kHz

} // namespace Params
