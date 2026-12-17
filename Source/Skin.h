#pragma once
#include <juce_graphics/juce_graphics.h>
#include "Parameters.h"

// Everything visual, in a fixed 1240 x 960 design space. The BdV house style, as on The Putney:
// walnut cheeks, brass nameplate, a face of aged cream aluminium, Moog-style knobs, nickel switches,
// and a round green phosphor screen.
namespace Skin
{
constexpr float W = 1240.0f, H = 960.0f;

namespace Col
{
    const juce::Colour face       { 0xff1f1d1a };
    const juce::Colour legend     { 0xffeae0c8 };
    const juce::Colour legendDim  { 0xffa89c84 };
    const juce::Colour amber      { 0xfff2a93b };
    const juce::Colour lampRed    { 0xffff4a26 };
    const juce::Colour lampAmber  { 0xffffb22e };
    const juce::Colour lampGreen  { 0xff8cff6a };
    const juce::Colour silverHi   { 0xffe4e0d6 };
    const juce::Colour silverLo   { 0xff8f8a80 };
    const juce::Colour ink        { 0xff25221e };
    const juce::Colour inkDim     { 0xff5e564a };
    // the screens' phosphor: an old tube's soft, slightly warm green, and the dark face it glows on
    const juce::Colour phosphor   { 0xffa2d89c };
    const juce::Colour tubeFace   { 0xff131a15 };
    const juce::Colour tubeEdge   { 0xff050706 };
}

void setTypefaces (juce::Typeface::Ptr logoItalic, juce::Typeface::Ptr display,
                   juce::Typeface::Ptr label, juce::Typeface::Ptr labelHeavy);
juce::Font logoFont (float h);
juce::Font displayFont (float h);
juce::Font labelFont (float h);
juce::Font heavyFont (float h);
void setExtraTypefaces (juce::Typeface::Ptr wideFace, juce::Typeface::Ptr toyFace);
juce::Font wideFont (float h);
juce::Font toyFont (float h);

//==============================================================================
// Layout
enum class Kind { Knob, Selector, Toggle, Stepped, Number };

struct ControlLayout
{
    int param;
    const char* label;
    Kind kind;
    juce::Rectangle<float> widget;
    juce::Rectangle<float> labelArea;
};

struct SectionLayout
{
    juce::String title;
    int lamp;
    juce::Rectangle<float> box;
    std::vector<ControlLayout> controls;
    juce::Point<float> lampCentre() const { return { box.getRight() - 16.0f, box.getY() }; }
};

const std::vector<SectionLayout>& sections();
void drawSectionFrame (juce::Graphics&, const SectionLayout&);

// the oscillator strips, four to a page: section index of oscillator k, and the page keys
int stripSection (int shadow);
inline int pageOf (int shadow) { return shadow / 4; }
const juce::Rectangle<float> pageKeys[2] { { 1006.0f, 505.0f, 90.0f, 28.0f }, { 1104.0f, 505.0f, 90.0f, 28.0f } };

// the display: one green screen showing either all 8 oscillators, or the phase clock
const juce::Rectangle<float> clockBox    { 46.0f, 90.0f, 420.0f, 398.0f };
const juce::Rectangle<float> screenRect  { 70.0f, 120.0f, 372.0f, 306.0f };
constexpr float screenRadius = 14.0f;   // the tube's corners (its dark rim curves in further)
const juce::Point<float>     clockCentre { 256.0f, 273.0f };
constexpr float clockRadius = 146.0f;
const juce::Rectangle<float> viewKeys[2] { { 200.0f, 452.0f, 90.0f, 28.0f }, { 298.0f, 452.0f, 90.0f, 28.0f } };   // OSC, CLOCK (centred under the screen with their legend)
const juce::Point<float>     powerLamp  { W - 84.0f, 38.0f };

//==============================================================================
// Drawing
void setSignature (juce::Image signatureInk);
void paintTextures (juce::Image& img, float scale);
void drawBackground (juce::Graphics&, int page);   // page: which four oscillators show

void drawKnobBase (juce::Graphics&, juce::Rectangle<float> square);
void drawKnobPointer (juce::Graphics&, juce::Rectangle<float> square, float pos);
void selectorParts (juce::Rectangle<float> bounds, juce::Rectangle<float>& window, juce::Rectangle<float>& knob);
void drawSelector (juce::Graphics&, juce::Rectangle<float> bounds, int index, int numSteps, const juce::String& text);
void drawToggle (juce::Graphics&, juce::Rectangle<float> area, bool on);
void setToggleArt (juce::Image off, juce::Image on);
void drawLamp (juce::Graphics&, juce::Point<float> centre, float radius, bool on, juce::Colour colour);
void drawRubberButton (juce::Graphics&, juce::Rectangle<float> area, bool down, const juce::String& text);
void drawRedButton (juce::Graphics&, juce::Rectangle<float> area, bool down);
void drawScrew (juce::Graphics&, juce::Point<float> centre, float radius, float angle);

// the phase clock: each shadow on its own ring, round from 12 o'clock as it slips out of step
struct ClockView
{
    float drift[Params::numShadows] {};   // 0..1
    float speed[Params::numShadows] {};
    bool on[Params::numShadows] {};
    float flash[Params::numShadows] {};   // 1 when it just played, dying away
    int carrying[Params::numShadows] {};
    float youFlash = 0.0f, stitchFlash = 0.0f;
};
void drawClock (juce::Graphics&, const ClockView&);

// OSC: an oscilloscope with a lane for each oscillator, showing its live waveform
struct ScopeView
{
    static constexpr int points = 360;
    float trace[Params::numShadows][points] {};   // -1 .. +1, already triggered and scaled
    bool on[Params::numShadows] {};
    float flash[Params::numShadows] {};
    int wave[Params::numShadows] {};
};
void drawScope (juce::Graphics&, const ScopeView&);
// the tube itself: the layer under the traces (face, graticule) or over them (old glass). Both never change, so keep them.
void drawScreen (juce::Graphics&, int view, bool layerUnder, int lanes = 8);   // lanes: how many oscillators are on
void drawLitKey (juce::Graphics&, juce::Rectangle<float> r, const juce::String& text, bool lit);
}
