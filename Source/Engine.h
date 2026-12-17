#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

// Wisp's sound and its shadows.
//
// Eight oscillators. One with no delay sounds as you play, like any synth. One with a DELAY is a
// shadow: it plays your note again DELAY later, and keeps repeating it. Each shadow's tape runs at its own SPEED: at 1.00x the repeats land exactly
// DELAY apart; a touch slower and each repeat lands a little later, so shadows drift against
// you and each other and slowly come round again (Steve Reich's phasing). With TAPE on, a slow
// shadow also sinks in pitch and its notes stretch, like a tape loop running slow.
// An oscillator can follow another oscillator instead of the keys, echoing everything that one plays.
namespace Wisp
{
constexpr int numShadows = 8;
constexpr int maxVoices = 64;
constexpr int maxEntries = 256;    // notes each shadow can be carrying at once
constexpr int chunk = 16;          // scheduling resolution in samples

struct ShadowSettings             // one oscillator
{
    bool on = false, tape = false;
    double delayBeats = 4.0;       // 0 = plays as the key goes down
    float speed = 1.0f;
    int repeats = 4;               // -1 = LOOP, never fades
    int wave = 2;                  // 0 sine, 1 triangle, 2 saw, 3 square, 4 pulse
    float tune = 0.0f;             // semitones: coarse + fine
    float tone = 5.0f;             // 0 dark ... 10 bright
    float pan = 0.0f;              // -1 ... +1
    float level = 0.7f;
    int follow = 0;                // 0 = you, 1..8 = that shadow
};

struct Settings
{
    bool mono = false;             // each oscillator plays one note at a time
    float glide = 0.0f;            // seconds to slide between notes in mono
    float attack = 0.01f, decay = 0.6f, sustain = 0.5f, release = 0.4f;
    float cutoffHz = 2500.0f, resonance = 2.0f, drift = 2.0f, spring = 3.0f, wow = 3.0f, master = 7.0f;
    ShadowSettings shadow[numShadows];
};

struct HostTime
{
    bool playing = false;
    double bpm = 120.0, ppq = 0.0;
    int sigNum = 4, sigDen = 4;
};

struct NoteEvent { int sample; bool on; int note; float velocity; };

namespace Dsp
{
inline float polyBlep (float t, float dt)
{
    if (t < dt)        { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

struct OnePole
{
    float s = 0.0f;
    float lp (float x, float g) { const float v = (x - s) * g / (1.0f + g); const float y = v + s; s = y + v; return y; }
};

// The Putney's spring: chirpy all-pass dispersion inside a short feedback loop, two springs summed.
struct Spring
{
    static constexpr int maxDelay = 4096;
    float buf[2][maxDelay] {};
    int pos = 0;
    float ap[2][14] {}, apIn[2][14] {}, apIn2[2][14] {}, ap2[2][14] {};
    OnePole damp[2], hp[2];
    int len[2] { 1500, 1820 };

    void prepare (double sr, float stretch)
    {
        len[0] = juce::jlimit (64, maxDelay - 1, (int) (sr * 0.0338 * stretch));
        len[1] = juce::jlimit (64, maxDelay - 1, (int) (sr * 0.0413 * stretch));
        reset();
    }
    void reset()
    {
        for (auto& b : buf) std::fill (std::begin (b), std::end (b), 0.0f);
        for (int s = 0; s < 2; ++s) for (int i = 0; i < 14; ++i) ap[s][i] = apIn[s][i] = apIn2[s][i] = ap2[s][i] = 0.0f;
        damp[0].s = damp[1].s = hp[0].s = hp[1].s = 0.0f;
    }
    float process (float x, float gDamp, float gHp)
    {
        float out = 0.0f;
        for (int s = 0; s < 2; ++s)
        {
            const int rd = (pos - len[s] + maxDelay) % maxDelay;
            float v = x + buf[s][rd] * 0.72f;
            for (int i = 0; i < 14; ++i)
            {
                const float a = 0.62f;
                const float y = -a * v + apIn2[s][i] + a * ap2[s][i];
                apIn2[s][i] = apIn[s][i]; apIn[s][i] = v;
                ap2[s][i] = ap[s][i];     ap[s][i] = y;
                v = y;
            }
            v = damp[s].lp (v, gDamp);
            v -= hp[s].lp (v, gHp);
            buf[s][pos] = std::tanh (v);
            out += v;
        }
        pos = (pos + 1) % maxDelay;
        return out * 0.5f;
    }
};
} // namespace Dsp

//==============================================================================
class Engine
{
public:
    // what the panel shows
    std::atomic<float> driftShown[numShadows] {};       // 0..1 round the clock; 0 = in step
    std::atomic<juce::uint32> firedCount[numShadows] {}; // bumps every time a shadow plays a note
    std::atomic<int> carrying[numShadows] {};            // notes each shadow is holding
    std::atomic<juce::uint32> stitchCount { 0 };   // bumps when Logic starts or stops (everything back in step)

    // the oscilloscope: the last moments of each oscillator's own sound, before panning and reverb
    static constexpr int scopeSize = 4096;
    std::atomic<float> scope[numShadows][scopeSize] {};
    std::atomic<int> scopePos { 0 };
    double sampleRate() const { return sr; }

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        springL.prepare (sr, 1.0f);
        springR.prepare (sr, 1.13f);
        reset();
    }

    void reset()
    {
        for (auto& v : voices) v = {};
        for (auto& row : entries) for (auto& e : row) e.active = false;
        for (auto& r : records) r = {};
        for (auto& h : held) h = 0;
        for (int k = 0; k < numShadows; ++k) { drift[k] = 0.0; driftShown[k].store (0.0f); carrying[k].store (0); }
        springL.reset(); springR.reset();
        now = 0.0;
    }

    // render n samples (adding nothing to what's in the buffers: they're overwritten)
    void process (float* outL, float* outR, int n, const std::vector<NoteEvent>& events, const Settings& s, const HostTime& host)
    {
        settings = &s;
        bpm = juce::jlimit (20.0, 999.0, host.bpm);
        // starting or stopping Logic clears the echoes still to come and puts everyone back in step,
        // the way a delay plug-in is cleared. Notes already sounding ring out.
        if (host.playing != wasPlaying)
        {
            wasPlaying = host.playing;
            for (auto& row : entries) for (auto& e : row) e.active = false;
            for (auto& d : drift) d = 0.0;
            for (auto& d : driftShown) d.store (0.0f);
            stitchCount.fetch_add (1);
        }

        const float gDamp = std::tan (juce::MathConstants<float>::pi * juce::jmin (0.45f, 4200.0f / (float) sr));
        const float gHp = std::tan (juce::MathConstants<float>::pi * juce::jmin (0.45f, 120.0f / (float) sr));
        const float wet = s.spring * 0.12f;
        const float masterGain = std::pow (s.master * 0.1f, 2.0f) * 2.0f;
        size_t ev = 0;

        for (int pos = 0; pos < n;)
        {
            const int len = juce::jmin (chunk, n - pos);
            const double t0 = now;

            // notes you played in this stretch
            while (ev < events.size() && events[ev].sample < pos + len)
            {
                const auto& e = events[ev++];
                if (e.on && e.velocity > 0.0f) youNoteOn (e.note, e.velocity, t0);
                else youNoteOff (e.note, t0);
            }

            fireShadows (t0, t0 + len);
            updateReleases (t0);
            advanceLfos (len);

            // voices
            float bufL[chunk] {}, bufR[chunk] {}, send[chunk] {}, each[numShadows][chunk] {};
            for (auto& v : voices)
                if (v.active) renderVoice (v, bufL, bufR, send, v.owner >= 0 ? each[v.owner] : nullptr, len);
            int sp = scopePos.load (std::memory_order_relaxed);
            for (int i = 0; i < len; ++i)
            {
                for (int k = 0; k < numShadows; ++k) scope[k][sp].store (each[k][i], std::memory_order_relaxed);
                sp = (sp + 1) & (scopeSize - 1);
            }
            scopePos.store (sp, std::memory_order_release);

            for (int i = 0; i < len; ++i)
            {
                const float rl = springL.process (send[i], gDamp, gHp);
                const float rr = springR.process (send[i], gDamp, gHp);
                const float l = (bufL[i] + rl * wet) * masterGain;
                const float r = (bufR[i] + rr * wet) * masterGain;
                outL[pos + i] = std::tanh (l);
                outR[pos + i] = std::tanh (r);
            }
            now += len;
            pos += len;
        }

        // the clock's hands: how far each shadow has slipped against its own delay since the last stitch
        const double secs = (double) n / sr;
        for (int k = 0; k < numShadows; ++k)
        {
            const auto& sh = s.shadow[k];
            if (! sh.on || sh.delayBeats <= 0.0) { drift[k] = 0.0; driftShown[k].store (0.0f); continue; }
            const double dSec = sh.delayBeats * 60.0 / bpm;
            drift[k] += secs * (1.0 - (double) sh.speed) / juce::jmax (0.01, dSec);
            drift[k] -= std::floor (drift[k]);
            driftShown[k].store ((float) drift[k]);
        }
        for (int k = 0; k < numShadows; ++k)
        {
            int c = 0;
            for (auto& e : entries[k]) c += e.active ? 1 : 0;
            carrying[k].store (c);
        }
    }

private:
    struct Record { juce::uint32 id = 0; double start = 0.0, dur = -1.0; };   // one note you played
    struct Entry                                                                 // one note a shadow is repeating
    {
        bool active = false;
        float pitch = 60.0f;      // as the one it follows played it
        float gain = 1.0f;        // loudness as it arrived
        float fade = 1.0f;        // shrinks with each repeat
        int depth = 0;            // how many shadows deep it already is
        juce::uint32 record = 0;
        float durScale = 1.0f;
        double origin = 0.0;      // when it arrived
        double anchor = 0.0;      // when it last played (or arrived): the next is one period on
        int fired = 0, remaining = 0;
    };
    struct Voice
    {
        bool active = false, released = false;
        int owner = -1;           // -1 you, 0..7 a shadow
        int midiNote = -1;
        juce::uint32 record = 0;
        float durScale = 1.0f;
        double start = 0.0, releaseAt = -1.0;
        int wave = 2;
        float pitch = 60.0f, phase = 0.0f, gain = 0.0f, panL = 0.7f, panR = 0.7f, toneMul = 1.0f, send = 0.2f;
        float env = 0.0f; int stage = 0;   // 0 attack, 1 decay/sustain, 2 release
        float ic1 = 0.0f, ic2 = 0.0f;
        float driftCents = 0.0f, driftTarget = 0.0f; int driftTimer = 0;
        float heardPitch = 60.0f; // where the pitch is right now (slides to `pitch` with glide)
        bool fast = false;        // being cut short by a new note in mono
    };

    //--------------------------------------------------------------------------
    double periodSamples (int k) const
    {
        const auto& sh = settings->shadow[k];
        return sh.delayBeats * 60.0 / bpm * sr / juce::jmax (0.05f, sh.speed);
    }

    void youNoteOn (int note, float vel, double t)
    {
        const juce::uint32 id = nextRecord++;
        records[id % records.size()] = { id, t, -1.0 };
        held[note & 127] = id;
        emit (0, (float) note, 0.3f + 0.7f * vel, 0, id, 1.0f, t);
    }

    void youNoteOff (int note, double t)
    {
        const juce::uint32 id = held[note & 127];
        if (id == 0) return;
        held[note & 127] = 0;
        auto& r = records[id % records.size()];
        if (r.id == id) r.dur = juce::jmax (0.0, t - r.start);
        for (auto& v : voices)
            if (v.active && v.owner < 0 && v.record == id && ! v.released) releaseVoice (v);
    }

    // a note played by `source` (0 = the keys, k+1 = oscillator k) reaches everyone following it
    void emit (int source, float pitch, float gain, int depth, juce::uint32 record, float durScale, double t)
    {
        for (int k = 0; k < numShadows; ++k)
        {
            const auto& sh = settings->shadow[k];
            if (! sh.on || sh.follow != source || k + 1 == source) continue;
            if (sh.delayBeats <= 0.0)
            {
                // no delay: an ordinary oscillator, sounding with the note it follows, for as long as it's held
                const float p = pitch + sh.tune;
                if (p > 8.0f && p < 124.0f)
                    startVoice (k, p, gain * std::pow (sh.level, 1.5f), sh.pan, sh.wave, std::exp2 ((sh.tone - 5.0f) * 0.5f) * std::pow (0.86f, (float) juce::jmin (8, depth)),
                                juce::jmin (0.85f, 0.15f + 0.09f * (float) depth), record, durScale, t, -1);
                firedCount[k].fetch_add (1);
                emit (k + 1, p, gain, depth, record, durScale, t);
                continue;
            }
            for (auto& e : entries[k])
                if (! e.active)
                {
                    e = {};
                    e.active = true;
                    e.pitch = pitch; e.gain = gain; e.depth = depth; e.record = record; e.durScale = durScale;
                    e.origin = e.anchor = t;
                    e.remaining = sh.repeats;
                    break;
                }
        }
    }

    void fireShadows (double t0, double t1)
    {
        for (int k = 0; k < numShadows; ++k)
        {
            const auto& sh = settings->shadow[k];
            if (! sh.on || sh.delayBeats <= 0.0) continue;
            const double period = periodSamples (k);
            // each repeat a little quieter so the last of them sits about 18 dB down; LOOP never fades
            const float fadeStep = sh.repeats < 0 ? 1.0f : (sh.repeats <= 1 ? 1.0f : std::pow (10.0f, -18.0f / 20.0f / (float) (sh.repeats - 1)));
            const float tapeShift = sh.tape ? 12.0f * std::log2 (sh.speed) : 0.0f;
            for (auto& e : entries[k])
            {
                if (! e.active) continue;
                const double due = e.anchor + period;
                if (due >= t1) continue;
                const double when = juce::jmax (due, t0);
                const float pitch = e.pitch + sh.tune + tapeShift;
                const float durScale = e.durScale * (sh.tape ? 1.0f / juce::jmax (0.05f, sh.speed) : 1.0f);
                const float heard = e.gain * e.fade;
                const int dark = juce::jmin (8, e.depth + e.fired);   // later repeats and deeper shadows sit further back
                const float toneMul = std::exp2 ((sh.tone - 5.0f) * 0.5f) * std::pow (0.86f, (float) dark);
                const float send = juce::jmin (0.85f, 0.2f + 0.09f * (float) dark);
                if (pitch > 8.0f && pitch < 124.0f)
                    startVoice (k, pitch, heard * std::pow (sh.level, 1.5f), sh.pan, sh.wave, toneMul, send, e.record, durScale, when, -1);
                firedCount[k].fetch_add (1);
                emit (k + 1, pitch, heard, e.depth + 1, e.record, durScale, when);

                e.anchor = when;
                ++e.fired;
                e.fade *= fadeStep;
                if (e.remaining > 0 && --e.remaining == 0) e.active = false;
                if (e.fade < 0.002f) e.active = false;
            }
        }
    }

    void startVoice (int owner, float pitch, float gain, float pan, int wave, float toneMul, float send,
                     juce::uint32 record, float durScale, double t, int midiNote)
    {
        // MONO: this oscillator's last note gives way, and the new one can slide from it
        float slideFrom = pitch;
        if (settings->mono && owner >= 0)
        {
            for (auto& c : voices)
                if (c.active && c.owner == owner && ! c.fast)
                {
                    if (! c.released) slideFrom = c.heardPitch;
                    c.released = true; c.stage = 2; c.fast = true;
                }
            if (settings->glide <= 0.0f) slideFrom = pitch;
        }
        Voice* v = nullptr;
        for (auto& c : voices) if (! c.active) { v = &c; break; }
        if (v == nullptr)
        {
            // steal: the quietest releasing voice, else the quietest shadow, else anything
            float best = 1.0e9f;
            for (auto& c : voices)
            {
                const float score = c.env * c.gain + (c.released ? 0.0f : 10.0f) + (c.owner < 0 && ! c.released ? 100.0f : 0.0f);
                if (score < best) { best = score; v = &c; }
            }
        }
        *v = {};
        v->active = true;
        v->owner = owner; v->midiNote = midiNote; v->record = record; v->durScale = durScale;
        v->start = t; v->pitch = pitch; v->heardPitch = slideFrom; v->wave = juce::jlimit (0, 4, wave); v->gain = gain; v->toneMul = toneMul; v->send = send;
        const float a = (juce::jlimit (-1.0f, 1.0f, pan) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        v->panL = std::cos (a); v->panR = std::sin (a);
        v->phase = rand01();
        v->driftCents = v->driftTarget = (rand01() - 0.5f) * settings->drift * 1.2f;
        if (owner >= 0)
        {
            const auto& r = records[record % records.size()];
            if (r.id == record && r.dur >= 0.0) v->releaseAt = t + r.dur * durScale;
        }
    }

    void releaseVoice (Voice& v) { v.released = true; v.stage = 2; }

    void updateReleases (double t)
    {
        for (auto& v : voices)
        {
            if (! v.active || v.released || v.owner < 0) continue;
            if (v.releaseAt < 0.0)
            {
                const auto& r = records[v.record % records.size()];
                if (r.id != v.record) v.releaseAt = v.start + 0.5 * sr;              // long forgotten
                else if (r.dur >= 0.0) v.releaseAt = v.start + r.dur * v.durScale;   // you've let go now
                else if (t - v.start > 30.0 * sr) v.releaseAt = t;                   // never held forever
            }
            if (v.releaseAt >= 0.0 && t >= v.releaseAt) releaseVoice (v);
        }
    }

    void advanceLfos (int len)
    {
        const float dt = (float) len / (float) sr;
        for (int k = 0; k < numShadows; ++k)
        {
            wowPhase[k] += dt * (0.55f + 0.09f * (float) k);
            wowPhase[k] -= std::floor (wowPhase[k]);
        }
        flutterPhase += dt * 6.7f;
        flutterPhase -= std::floor (flutterPhase);
    }

    float wowCents (int owner) const
    {
        const float w = settings->wow * 0.1f;
        const float flutter = std::sin (flutterPhase * juce::MathConstants<float>::twoPi);
        if (owner < 0) return w * (1.5f * flutter);
        const bool tape = settings->shadow[owner].tape;
        return w * ((tape ? 16.0f : 4.0f) * std::sin (wowPhase[owner] * juce::MathConstants<float>::twoPi) + (tape ? 3.0f : 1.0f) * flutter);
    }

    static float waveAt (int type, float p, float dt)
    {
        switch (type)
        {
            case 0:  return std::sin (p * juce::MathConstants<float>::twoPi);
            case 1:  return 1.0f - 4.0f * std::abs (p - 0.5f);
            case 2:  return 2.0f * p - 1.0f - Dsp::polyBlep (p, dt);
            case 3:
            {
                float q = p + 0.5f; q -= std::floor (q);
                return (p < 0.5f ? 1.0f : -1.0f) + Dsp::polyBlep (p, dt) - Dsp::polyBlep (q, dt);
            }
            default:
            {
                const float pw = 0.14f;
                float q = p + 1.0f - pw; q -= std::floor (q);
                return (p < pw ? 1.0f : -1.0f) + Dsp::polyBlep (p, dt) - Dsp::polyBlep (q, dt) + (1.0f - 2.0f * pw);
            }
        }
    }

    void renderVoice (Voice& v, float* L, float* R, float* send, float* own, int len)
    {
        const auto& s = *settings;
        // slow analog wander
        if (--v.driftTimer <= 0)
        {
            v.driftTimer = 128 + (int) (rand01() * 256.0f);
            v.driftTarget = (rand01() - 0.5f) * s.drift * 1.2f;
        }
        v.driftCents += (v.driftTarget - v.driftCents) * 0.02f;
        const float cents = v.driftCents + wowCents (v.owner);
        if (v.heardPitch != v.pitch)   // gliding
        {
            const float k = s.glide > 0.0f ? 1.0f - std::exp (-(float) len / (s.glide * (float) sr * 0.35f)) : 1.0f;
            v.heardPitch += (v.pitch - v.heardPitch) * k;
            if (std::abs (v.pitch - v.heardPitch) < 0.002f) v.heardPitch = v.pitch;
        }
        const float hz = 440.0f * std::exp2 ((v.heardPitch - 69.0f + cents * 0.01f) / 12.0f);
        const float dt = juce::jlimit (0.0f, 0.45f, hz / (float) sr);

        // the filter opens a little with the envelope
        const float fc = juce::jlimit (20.0f, 0.45f * (float) sr, s.cutoffHz * v.toneMul * std::exp2 (1.2f * v.env));
        const float g = std::tan (juce::MathConstants<float>::pi * fc / (float) sr);
        const float q = 0.6f + s.resonance * s.resonance * 0.11f;
        const float k = 1.0f / q;
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;


        const float attackInc = 1.0f / juce::jmax (1.0f, s.attack * (float) sr);
        const float decayCoef = std::exp (-1.0f / juce::jmax (1.0f, s.decay * (float) sr * 0.3f));
        const float relCoef = std::exp (-1.0f / juce::jmax (1.0f, (v.fast ? 0.004f : s.release) * (float) sr * 0.3f));
        const float amp = v.gain * 0.4f;

        for (int i = 0; i < len; ++i)
        {
            switch (v.stage)
            {
                case 0: v.env += attackInc; if (v.env >= 1.0f) { v.env = 1.0f; v.stage = 1; } break;
                case 1: v.env = s.sustain + (v.env - s.sustain) * decayCoef; break;
                default: v.env *= relCoef; break;
            }
            // the plain shapes differ a lot in loudness; even them out
            static constexpr float trim[5] { 1.15f, 1.1f, 0.8f, 0.62f, 0.75f };
            const float x = waveAt (v.wave, v.phase, dt) * trim[v.wave];
            v.phase += dt;
            if (v.phase >= 1.0f) v.phase -= 1.0f;

            const float v3 = x - v.ic2;
            const float v1 = a1 * v.ic1 + a2 * v3;
            const float v2 = v.ic2 + a2 * v.ic1 + a3 * v3;
            v.ic1 = 2.0f * v1 - v.ic1;
            v.ic2 = 2.0f * v2 - v.ic2;

            const float y = v2 * v.env * amp;
            L[i] += y * v.panL;
            R[i] += y * v.panR;
            send[i] += y * v.send;
            if (own != nullptr) own[i] += y;
        }
        if (v.stage == 2 && v.env < 0.0002f) v.active = false;
    }

    float rand01() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 16777216.0f; }

    //--------------------------------------------------------------------------
    double sr = 44100.0, now = 0.0, bpm = 120.0;
    bool wasPlaying = false;
    const Settings* settings = nullptr;
    std::array<Voice, maxVoices> voices {};
    std::array<std::array<Entry, maxEntries>, numShadows> entries {};
    std::array<Record, 2048> records {};
    std::array<juce::uint32, 128> held {};
    juce::uint32 nextRecord = 1, seed = 22222u;
    double drift[numShadows] {};
    float wowPhase[numShadows] {}, flutterPhase = 0.0f;
    Dsp::Spring springL, springR;
};
} // namespace Wisp
