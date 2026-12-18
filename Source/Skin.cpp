#include "Skin.h"
#include <optional>

namespace Skin
{
namespace
{
constexpr float startAngle = juce::MathConstants<float>::pi * 1.2f;
constexpr float endAngle   = juce::MathConstants<float>::pi * 2.8f;
constexpr float lightAngle = -0.75f;   // light comes from the top left

juce::Typeface::Ptr tfLogo, tfDisplay, tfLabel, tfHeavy, tfWide, tfToy;
juce::Image signatureImage;

//==============================================================================
// Tiny noise toolkit for the textures (deterministic, so the panel looks the same every time).
float hash2 (int x, int y)
{
    juce::uint32 h = (juce::uint32) x * 374761393u + (juce::uint32) y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float) ((h ^ (h >> 16)) & 0xffffffu) / 16777215.0f;
}

float valueNoise (float x, float y)
{
    const float fx = std::floor (x), fy = std::floor (y);
    const int xi = (int) fx, yi = (int) fy;
    float tx = x - fx, ty = y - fy;
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    const float a = hash2 (xi, yi), b = hash2 (xi + 1, yi), c = hash2 (xi, yi + 1), d = hash2 (xi + 1, yi + 1);
    return a + (b - a) * tx + (c - a) * ty + (a - b - c + d) * tx * ty;
}

float fbm (float x, float y, int octaves = 4)
{
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    for (int o = 0; o < octaves; ++o)
    {
        sum += valueNoise (x, y) * amp;
        norm += amp;
        x *= 2.03f; y *= 2.03f; amp *= 0.5f;
    }
    return sum / norm;
}

juce::Colour blendColour (juce::Colour a, juce::Colour b, float t) { return a.interpolatedWith (b, juce::jlimit (0.0f, 1.0f, t)); }

juce::Font makeFont (juce::Typeface::Ptr tf, float h, bool boldFallback)
{
    if (tf != nullptr)
        return juce::Font (juce::FontOptions (tf).withHeight (h));
    return juce::Font (juce::FontOptions (h, boldFallback ? juce::Font::bold : juce::Font::plain));
}

juce::Point<float> polar (juce::Point<float> c, float r, float a)
{
    return { c.x + r * std::sin (a), c.y - r * std::cos (a) };
}

float textWidth (const juce::Font& f, const juce::String& t)
{
    return juce::GlyphArrangement::getStringWidth (f, t);
}

// dials that sit at zero in the middle (tuning, speed, pan): marked - 0 + instead of 0 to 10
const char* const* centredMarks (int param)
{
    static const char* tune[] { "-24", "0", "+24" };
    static const char* fine[] { "-50", "0", "+50" };
    static const char* speed[] { "0.25", "1x", "2x" };
    static const char* pan[] { "L", "C", "R" };
    if (param < Params::shadowBase) return nullptr;
    switch ((param - Params::shadowBase) % Params::perShadow)
    {
        case Params::sCoarse: return tune;
        case Params::sFine:   return fine;
        case Params::sSpeed:  return speed;
        case Params::sPan:    return pan;
        default:              return nullptr;
    }
}

void drawKnobScale (juce::Graphics& g, juce::Rectangle<float> sq, const char* const* marks = nullptr)
{
    const float S = sq.getWidth();
    const auto c = sq.getCentre();
    for (int i = 0; i <= 20; ++i)
    {
        const bool major = i % 2 == 0;
        const float a = startAngle + (endAngle - startAngle) * (float) i / 20.0f;
        const auto p1 = polar (c, S * 0.395f, a);
        const auto p2 = polar (c, S * (major ? 0.445f : 0.425f), a);
        g.setColour (Col::ink.withAlpha (major ? 0.85f : 0.5f));
        g.drawLine ({ p1, p2 }, major ? 1.3f : 0.8f);
    }
    if (marks != nullptr && S >= 40.0f)
    {
        g.setFont (labelFont (juce::jmax (6.5f, S * 0.095f)));
        g.setColour (Col::inkDim);
        const float angles[] { startAngle, (startAngle + endAngle) * 0.5f, endAngle };
        for (int i = 0; i < 3; ++i)
            g.drawText (marks[i], juce::Rectangle<float> (26.0f, 10.0f).withCentre (polar (c, S * 0.53f + (i == 1 ? 0.0f : 4.0f), angles[i])),
                        juce::Justification::centred, false);
    }
    else if (S >= 56.0f)
    {
        g.setFont (labelFont (juce::jmax (6.5f, S * 0.095f)));
        g.setColour (Col::inkDim);
        for (int i = 0; i <= 10; ++i)
        {
            const float a = startAngle + (endAngle - startAngle) * (float) i / 10.0f;
            const auto p = polar (c, S * 0.505f, a);
            g.drawText (juce::String (i), juce::Rectangle<float> (14.0f, 10.0f).withCentre (p),
                        juce::Justification::centred, false);
        }
    }
}

void engraveText (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, const juce::Font& f,
                  juce::Colour c, juce::Justification j = juce::Justification::centred)
{
    g.setFont (f);
    const bool darkInk = c.getPerceivedBrightness() < 0.5f;
    g.setColour (darkInk ? juce::Colour (0xfff4efe0).withAlpha (0.35f) : juce::Colours::black.withAlpha (0.55f));
    g.drawText (t, r.translated (0.0f, 1.0f), j, false);
    g.setColour (c);
    g.drawText (t, r, j, false);
}

using Rows = std::vector<std::vector<std::tuple<int, const char*, Kind>>>;
float knobCap = 92.0f;   // the biggest a dial may be in the section being laid out

SectionLayout makeSectionIn (const char* title, int lamp, juce::Rectangle<float> box, juce::Rectangle<float> content, Rows rows)
{
    SectionLayout s { title, lamp, box, {} };
    const float rowH = content.getHeight() / (float) juce::jmax ((size_t) 1, rows.size());

    for (auto& row : rows)
    {
        auto rowRect = content.removeFromTop (rowH);
        const float cellW = rowRect.getWidth() / (float) row.size();
        for (auto& [param, label, kind] : row)
        {
            auto cell = rowRect.removeFromLeft (cellW);
            auto labelArea = cell.removeFromBottom (14.0f);
            juce::Rectangle<float> widget;
            if (kind == Kind::Knob)
            {
                const float side = juce::jmin (cell.getWidth(), cell.getHeight(), knobCap);
                widget = cell.withSizeKeepingCentre (side, side);
            }
            else if (kind == Kind::Stepped)
            {
                // a little smaller, to leave room for the position names round it
                const float side = juce::jmin (cell.getWidth() - 30.0f, cell.getHeight() - 30.0f, 88.0f);
                widget = cell.withSizeKeepingCentre (side, side);
            }
            else if (kind == Kind::Selector)
            {
                const float side = juce::jmin (cell.getWidth(), cell.getHeight() - 19.0f, 86.0f);
                const float w = juce::jmax (side, juce::jmin (cell.getWidth() - 4.0f, 88.0f));
                widget = cell.withSizeKeepingCentre (w, side + 19.0f);
            }
            else if (kind == Kind::Number)
            {
                // LCD readout with - and + keys under it
                widget = cell.withSizeKeepingCentre (juce::jmin (cell.getWidth() - 10.0f, 78.0f), 60.0f);
            }
            else
            {
                const float side = juce::jmin (cell.getWidth(), cell.getHeight() - 22.0f, 52.0f);
                widget = cell.withSizeKeepingCentre (side, side);
            }
            s.controls.push_back ({ param, label, kind, widget, labelArea });
        }
    }
    return s;
}

SectionLayout makeSection (const char* title, int lamp, juce::Rectangle<float> box, Rows rows)
{
    return makeSectionIn (title, lamp, box, { box.getX() + 8.0f, box.getY() + 16.0f, box.getWidth() - 16.0f, box.getHeight() - 24.0f }, std::move (rows));
}

// a switch that names its positions: PITCH stays FIXED or goes FREE with the tape speed
const juce::StringArray* stepNames (int param)
{
    static const juce::StringArray pitch { "FIXED", "FREE" };
    if (param >= Params::shadowBase && (param - Params::shadowBase) % Params::perShadow == Params::sTape) return &pitch;
    return nullptr;
}
} // namespace

//==============================================================================
void setTypefaces (juce::Typeface::Ptr logoItalic, juce::Typeface::Ptr display,
                   juce::Typeface::Ptr label, juce::Typeface::Ptr labelHeavy)
{
    tfLogo = logoItalic; tfDisplay = display; tfLabel = label; tfHeavy = labelHeavy;
}

juce::Font logoFont (float h)    { return makeFont (tfLogo, h, true); }

juce::Font displayFont (float h) { return makeFont (tfDisplay, h, true); }

juce::Font labelFont (float h)   { return makeFont (tfLabel, h, false); }

juce::Font heavyFont (float h)   { return makeFont (tfHeavy, h, true); }
void setExtraTypefaces (juce::Typeface::Ptr wideFace, juce::Typeface::Ptr toyFace) { tfWide = wideFace; tfToy = toyFace; }
juce::Font wideFont (float h)    { return makeFont (tfWide, h, true).withHorizontalScale (1.28f); }
juce::Font toyFont (float h)     { return makeFont (tfToy, h, true); }
void selectorParts (juce::Rectangle<float> b, juce::Rectangle<float>& window, juce::Rectangle<float>& knob)
{
    window = b.removeFromTop (16.0f);
    window = window.withSizeKeepingCentre (juce::jmin (window.getWidth(), 88.0f), window.getHeight());
    b.removeFromTop (3.0f);
    const float side = juce::jmin (b.getWidth(), b.getHeight());
    knob = juce::Rectangle<float> (side, side).withCentre ({ b.getCentreX(), b.getY() + side * 0.5f });
}

void drawScrew (juce::Graphics& g, juce::Point<float> c, float r, float angle)
{
    // tri-wing: a nickel pan head with three slots at 120 degrees
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillEllipse (juce::Rectangle<float> (r * 2.3f, r * 2.3f).withCentre (c.translated (0.3f, 0.9f)));
    juce::ColourGradient head (juce::Colour (0xfff2f1ec), c.x - r * 0.5f, c.y - r * 0.7f, juce::Colour (0xff6f6c66), c.x + r * 0.7f, c.y + r * 0.9f, true);
    head.addColour (0.55, juce::Colour (0xffb9b6ae));
    g.setGradientFill (head);
    g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c), juce::jmax (0.5f, r * 0.08f));

    juce::Path wings;
    for (int k = 0; k < 3; ++k)
    {
        const float a = angle + (float) k * juce::MathConstants<float>::twoPi / 3.0f;
        const juce::Point<float> dir (std::sin (a), -std::cos (a));
        const juce::Point<float> side (-dir.y, dir.x);
        const auto tip = c + dir * (r * 0.72f);
        const float w = r * 0.17f;
        juce::Path wing;
        wing.startNewSubPath (c + side * w);
        wing.lineTo (tip + side * (w * 0.8f));
        wing.lineTo (tip - side * (w * 0.8f));
        wing.lineTo (c - side * w);
        wing.closeSubPath();
        wings.addPath (wing);
    }
    wings.addEllipse (juce::Rectangle<float> (r * 0.42f, r * 0.42f).withCentre (c));
    wings.setUsingNonZeroWinding (true);
    g.setColour (juce::Colours::white.withAlpha (0.55f));            // lit lower lip of the recess
    g.fillPath (wings, juce::AffineTransform::translation (r * 0.06f, r * 0.1f));
    g.setColour (juce::Colour (0xff1b1a18));
    g.fillPath (wings);
}

void drawLamp (juce::Graphics& g, juce::Point<float> c, float r, bool on, juce::Colour colour)
{
    if (on)
    {
        juce::ColourGradient halo (colour.withAlpha (0.45f), c.x, c.y, colour.withAlpha (0.0f), c.x + r * 3.4f, c.y, true);
        g.setGradientFill (halo);
        g.fillEllipse (juce::Rectangle<float> (r * 6.8f, r * 6.8f).withCentre (c));
    }
    // chrome bezel
    juce::ColourGradient bez (Col::silverHi, c.x, c.y - r * 1.5f, Col::silverLo.darker (0.5f), c.x, c.y + r * 1.5f, false);
    g.setGradientFill (bez);
    g.fillEllipse (juce::Rectangle<float> (r * 2.9f, r * 2.9f).withCentre (c));
    g.setColour (juce::Colour (0xff0e0d0c));
    g.fillEllipse (juce::Rectangle<float> (r * 2.3f, r * 2.3f).withCentre (c));

    // jewel
    const auto jewel = juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c);
    if (on)
    {
        juce::ColourGradient jg (juce::Colour (0xfffff3d6), c.x - r * 0.3f, c.y - r * 0.35f,
                                 colour.darker (0.5f), c.x + r, c.y + r, true);
        jg.addColour (0.35, colour.brighter (0.3f));
        g.setGradientFill (jg);
    }
    else
    {
        juce::ColourGradient jg (colour.darker (1.6f), c.x - r * 0.3f, c.y - r * 0.35f,
                                 colour.darker (4.0f), c.x + r, c.y + r, true);
        g.setGradientFill (jg);
    }
    g.fillEllipse (jewel);

    // facets + specular
    g.setColour (juce::Colours::white.withAlpha (on ? 0.18f : 0.08f));
    for (int k = 0; k < 6; ++k)
    {
        const float a = (float) k * juce::MathConstants<float>::pi / 3.0f;
        g.drawLine ({ c, polar (c, r * 0.95f, a) }, 0.5f);
    }
    g.setColour (juce::Colours::white.withAlpha (on ? 0.7f : 0.3f));
    g.fillEllipse (juce::Rectangle<float> (r * 0.55f, r * 0.4f).withCentre (c.translated (-r * 0.35f, -r * 0.45f)));
}

void drawSelector (juce::Graphics& g, juce::Rectangle<float> bounds, int index, int numSteps, const juce::String& text)
{
    juce::Rectangle<float> win, sq;
    selectorParts (bounds, win, sq);

    // a tiny green tube, the same make as the big scope: black surround, dull rim, phosphor text
    const juce::Colour green = Col::phosphor;
    g.setColour (juce::Colour (0xff0b0a09));
    g.fillRoundedRectangle (win.expanded (2.0f), 4.5f);
    g.setColour (juce::Colour (0xff6e695f).withAlpha (0.7f));
    g.drawRoundedRectangle (win.expanded (1.6f), 4.3f, 0.7f);
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path tube; tube.addRoundedRectangle (win, 3.5f);
        g.reduceClipRegion (tube);
        juce::ColourGradient face (Col::tubeFace, win.getCentreX(), win.getCentreY(), Col::tubeEdge, win.getX(), win.getY(), true);
        g.setGradientFill (face);
        g.fillRect (win);
        // the reading, glowing
        g.setFont (heavyFont (9.5f).withExtraKerningFactor (0.08f));
        g.setColour (green.withAlpha (0.14f));
        for (float dx : { -0.7f, 0.7f })
            g.drawText (text, win.translated (dx, 0.0f), juce::Justification::centred, true);
        g.drawText (text, win.translated (0.0f, 0.7f), juce::Justification::centred, true);
        g.setColour (green);
        g.drawText (text, win, juce::Justification::centred, true);
        // scanlines, dark curved edges, a glint on the glass
        g.setColour (juce::Colours::black.withAlpha (0.28f));
        for (float y = win.getY(); y < win.getBottom(); y += 1.6f)
            g.fillRect (win.getX(), y, win.getWidth(), 0.55f);
        juce::ColourGradient vig (juce::Colours::transparentBlack, win.getCentreX(), win.getCentreY(), juce::Colours::black.withAlpha (0.75f), win.getX() - 2.0f, win.getY() - 2.0f, true);
        vig.addColour (0.6, juce::Colours::transparentBlack);
        g.setGradientFill (vig);
        g.fillRect (win);
        juce::ColourGradient glint (juce::Colours::white.withAlpha (0.1f), win.getX(), win.getY(), juce::Colours::transparentWhite, win.getX() + win.getWidth() * 0.4f, win.getCentreY(), false);
        g.setGradientFill (glint);
        g.fillRect (win.withHeight (win.getHeight() * 0.5f));
    }

    const float S = sq.getWidth();
    const auto c = sq.getCentre();
    const int n = juce::jmax (2, numSteps);
    const auto stepAngle = [&] (int k) { return startAngle + (endAngle - startAngle) * (float) k / (float) (n - 1); };

    // position dots
    for (int k = 0; k < n; ++k)
    {
        const auto p = polar (c, S * 0.47f, stepAngle (k));
        const float dr = juce::jmax (1.6f, S * 0.024f);
        if (k == index)
        {
            const juce::Colour led = Col::phosphor;   // a little green indicator, to match the screens
            g.setColour (led.withAlpha (0.3f));
            g.fillEllipse (juce::Rectangle<float> (dr * 5.0f, dr * 5.0f).withCentre (p));
            g.setColour (led.interpolatedWith (juce::Colours::white, 0.15f));
        }
        else
        {
            g.setColour (Col::ink.withAlpha (0.55f));
        }
        g.fillEllipse (juce::Rectangle<float> (dr * 2.0f, dr * 2.0f).withCentre (p));
    }

    // the same knurled Moog-style knob as the dials, pointing at the chosen step
    const float a = stepAngle (juce::jlimit (0, n - 1, index));
    drawKnobBase (g, sq);
    drawKnobPointer (g, sq, (a - startAngle) / (endAngle - startAngle));
}

// scratches and pitting on old worn metal, clipped to a shape
void wearMetal (juce::Graphics& g, const juce::Path& shape, int seed, float size, float amount = 1.0f)
{
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (shape);
    const auto r = shape.getBounds();
    const int n = (int) (r.getWidth() * r.getHeight() * 0.06f * amount) + 6;
    for (int i = 0; i < n; ++i)
    {
        const float x = r.getX() + hash2 (seed + i, 31) * r.getWidth(), y = r.getY() + hash2 (seed + i, 37) * r.getHeight();
        const float k = hash2 (seed + i, 41);
        if (k > 0.72f)   // fine scratch
        {
            const float ang = hash2 (seed + i, 43) * 3.14159f, len = size * (0.05f + 0.18f * hash2 (seed + i, 47));
            g.setColour ((hash2 (seed + i, 53) > 0.5f ? juce::Colour (0xfff1e9d8) : juce::Colour (0xff1e1a14)).withAlpha (0.18f + 0.2f * hash2 (seed + i, 59)));
            g.drawLine (x, y, x + std::cos (ang) * len, y + std::sin (ang) * len, 0.45f);
        }
        else             // pit or speck of tarnish
        {
            const float d = 0.4f + size * 0.012f * hash2 (seed + i, 61);
            g.setColour ((k > 0.6f ? juce::Colour (0xffe8dfcc) : juce::Colour (0xff2a2116)).withAlpha (0.15f + 0.25f * hash2 (seed + i, 67)));
            g.fillEllipse (x, y, d, d);
        }
    }
    juce::ColourGradient tarnish (juce::Colour (0x00000000), r.getCentreX(), r.getY(), juce::Colour (0xff4a3a22).withAlpha (0.18f * amount), r.getRight(), r.getBottom(), false);
    g.setGradientFill (tarnish);
    g.fillRect (r);
}

int headerStyle = 1;   // the strip across the top: 0 brass nameplate, 1 the grey panel carried on up, 2 walnut
juce::uint32 faceTop = 0xffcfcdc7, faceBottom = 0xffaeaba3;   // the panel's aluminium, top to bottom: aged, warm grey
juce::Colour brassAt (float l);
juce::Image brassify (const juce::Image& src);
namespace { juce::Image toggleArt[2]; }
void setToggleArt (juce::Image off, juce::Image on) { toggleArt[0] = brassify (off); toggleArt[1] = brassify (on); }

// an old brass bat-handle toggle: thick washer, bevelled hex nut, threaded bushing, tapered lever with a ball tip
void drawToggle (juce::Graphics& g, juce::Rectangle<float> area, bool on)
{
    g.setOpacity (1.0f);
    const float s = juce::jmin (area.getWidth(), area.getHeight());
    const auto c = area.getCentre();
    if (const auto& art = toggleArt[on ? 1 : 0]; art.isValid())
    {
        const float k = s * 0.27f / 80.0f;                                          // the washer matches the drawn version's size
        const auto dst = juce::Rectangle<float> ((float) art.getWidth() * k, (float) art.getHeight() * k).withCentre (c);
        juce::Graphics::ScopedSaveState ss (g);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (art, dst);
        return;
    }
    const int seed = (int) (c.x * 3.0f) * 97 + (int) (c.y * 3.0f);
    const juce::Point<float> L { -0.6f, -0.8f };                                   // light from top left
    auto chrome = [] (float t) { t = 0.06f + 0.86f * t; return juce::Colour::fromFloatRGBA (t, t * 0.955f, t * 0.88f, 1.0f); };   // aged nickel, warm

    // thick washer: a dark edge below, a worn flat face
    const float rw = s * 0.27f;
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillEllipse (juce::Rectangle<float> (rw * 2.12f, rw * 2.12f).withCentre (c.translated (s * 0.02f, s * 0.04f)));
    g.setColour (chrome (0.16f));
    g.fillEllipse (juce::Rectangle<float> (rw * 2.0f, rw * 2.0f).withCentre (c.translated (0.0f, s * 0.018f)));
    {
        juce::Path wface; wface.addEllipse (juce::Rectangle<float> (rw * 2.0f, rw * 2.0f).withCentre (c));
        juce::ColourGradient wg (chrome (0.66f), c.x - rw, c.y - rw, chrome (0.26f), c.x + rw, c.y + rw, false);
        wg.addColour (0.5, chrome (0.46f));
        g.setGradientFill (wg);
        g.fillPath (wface);
        wearMetal (g, wface, seed, s, 1.2f);
        g.setColour (chrome (0.85f).withAlpha (0.5f));
        juce::Path lip; lip.addCentredArc (c.x, c.y, rw - 0.8f, rw - 0.8f, 0.0f, -2.2f, -0.2f, true);
        g.strokePath (lip, juce::PathStrokeType (0.8f));
    }

    // hex nut: bevelled sides lit facet by facet, a broad flat top
    const float rn = s * 0.215f;
    {
        juce::Path sh; sh.addPolygon (c.translated (s * 0.02f, s * 0.035f), 6, rn, 0.0f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillPath (sh);
    }
    juce::Path nutAll; nutAll.addPolygon (c, 6, rn, 0.0f);
    for (int i = 0; i < 6; ++i)
    {
        const float a0 = (float) i / 6.0f * juce::MathConstants<float>::twoPi, a1 = a0 + juce::MathConstants<float>::twoPi / 6.0f;
        const float mid = 0.5f * (a0 + a1);
        const float nx = std::sin (mid), ny = -std::cos (mid);
        const float lit = juce::jlimit (0.0f, 1.0f, 0.5f + 0.5f * (nx * L.x + ny * L.y) / std::hypot (L.x, L.y));
        juce::Path f;
        f.startNewSubPath (polar (c, rn, a0));
        f.lineTo (polar (c, rn, a1));
        f.lineTo (polar (c, rn * 0.8f, a1));
        f.lineTo (polar (c, rn * 0.8f, a0));
        f.closeSubPath();
        g.setColour (chrome (0.12f + 0.8f * lit * lit));
        g.fillPath (f);
    }
    juce::Path top; top.addPolygon (c, 6, rn * 0.8f, 0.0f);
    {
        juce::ColourGradient tg (chrome (0.78f), c.x - rn * 0.6f, c.y - rn * 0.7f, chrome (0.34f), c.x + rn * 0.6f, c.y + rn * 0.7f, false);
        tg.addColour (0.45, chrome (0.56f));
        g.setGradientFill (tg);
        g.fillPath (top);
    }
    wearMetal (g, nutAll, seed + 500, s, 1.4f);
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.strokePath (nutAll, juce::PathStrokeType (0.6f));
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.strokePath (top, juce::PathStrokeType (0.5f));

    // a turned recess in the nut, then the threaded bushing
    const float rch = rn * 0.68f;
    g.setColour (chrome (0.2f));
    g.drawEllipse (juce::Rectangle<float> (rch * 2.0f, rch * 2.0f).withCentre (c), juce::jmax (0.8f, s * 0.016f));
    const float rb = s * 0.125f;
    for (int i = 0; i < 48; ++i)
    {
        const float a0 = (float) i / 48.0f * juce::MathConstants<float>::twoPi, a1 = a0 + juce::MathConstants<float>::twoPi / 48.0f + 0.01f;
        const float m = 0.5f * (a0 + a1);
        const float t = 0.45f + 0.3f * std::cos (2.0f * (m + 0.65f)) + 0.12f * std::cos (m + 0.65f);
        juce::Path w; w.addPieSegment (juce::Rectangle<float> (rb * 2.0f, rb * 2.0f).withCentre (c), a0, a1, 0.0f);
        g.setColour (chrome (t));
        g.fillPath (w);
    }
    for (int k = 1; k <= 3; ++k)
    {
        const float rr = rb * (0.66f + 0.11f * (float) k);
        g.setColour (juce::Colours::black.withAlpha (0.3f));
        g.drawEllipse (juce::Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (c), 0.6f);
    }

    // the dark socket and the rounded pivot sitting in it
    const float rp = rb * 0.6f;
    g.setColour (juce::Colour (0xff060504));
    g.fillEllipse (juce::Rectangle<float> (rp * 2.35f, rp * 2.35f).withCentre (c));
    {
        const auto pr = juce::Rectangle<float> (rp * 2.0f, rp * 2.0f).withCentre (c);
        juce::ColourGradient ball (chrome (0.8f), c.x - rp * 0.4f, c.y - rp * 0.45f, chrome (0.08f), c.x + rp * 0.95f, c.y + rp * 0.95f, true);
        ball.addColour (0.35, chrome (0.5f));
        ball.addColour (0.7, chrome (0.2f));
        g.setGradientFill (ball);
        g.fillEllipse (pr);
    }

    // the lever
    const float dir = on ? -1.0f : 1.0f;
    const float len = s * 0.37f;
    const auto base = c;
    const auto tip = c.translated (0.0f, dir * len);
    const float wb = s * 0.04f, wt = s * 0.054f, rt = s * 0.078f;
    juce::Path lever;
    lever.startNewSubPath (base.x - wb, base.y);
    lever.lineTo (tip.x - wt, tip.y);
    lever.lineTo (tip.x + wt, tip.y);
    lever.lineTo (base.x + wb, base.y);
    lever.cubicTo (base.x + wb, base.y - dir * wb * 0.95f, base.x - wb, base.y - dir * wb * 0.95f, base.x - wb, base.y);
    lever.closeSubPath();
    const auto tipR = juce::Rectangle<float> (rt * 2.0f, rt * 2.0f).withCentre (tip);

    for (int k = 4; k >= 1; --k)   // soft cast shadow, falling down and right
    {
        const float o = (float) k;
        const auto sx = juce::AffineTransform::translation (s * (0.03f + 0.012f * o), s * (0.05f + 0.012f * o));
        g.setColour (juce::Colours::black.withAlpha (0.11f));
        g.fillPath (lever, sx);
        g.fillEllipse (tipR.expanded (o * 0.5f).transformedBy (sx));
    }
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (juce::Rectangle<float> (wb * 2.6f, wb * 2.0f).withCentre (base.translated (s * 0.01f, s * 0.012f)));

    juce::ColourGradient rod (chrome (0.12f), tip.x - wt, 0.0f, chrome (0.16f), tip.x + wt, 0.0f, false);
    rod.addColour (0.18, chrome (0.46f));
    rod.addColour (0.33, chrome (0.86f));
    rod.addColour (0.44, chrome (0.6f));
    rod.addColour (0.68, chrome (0.28f));
    rod.addColour (0.87, chrome (0.5f));
    g.setGradientFill (rod);
    g.fillPath (lever);
    juce::ColourGradient sink (juce::Colours::black.withAlpha (0.4f), base.x, base.y, juce::Colours::transparentBlack, base.x, base.y + dir * len * 0.22f, false);
    g.setGradientFill (sink);
    g.fillPath (lever);
    wearMetal (g, lever, seed + 900, s, 1.6f);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.strokePath (lever, juce::PathStrokeType (0.5f));

    // the ball tip
    juce::Path ballP; ballP.addEllipse (tipR);
    juce::ColourGradient dome (chrome (0.88f), tip.x - rt * 0.4f, tip.y - rt * 0.45f, chrome (0.1f), tip.x + rt * 0.9f, tip.y + rt * 0.9f, true);
    dome.addColour (0.35, chrome (0.55f));
    dome.addColour (0.7, chrome (0.22f));
    g.setGradientFill (dome);
    g.fillPath (ballP);
    wearMetal (g, ballP, seed + 1300, s, 2.0f);
    g.setColour (chrome (0.66f).withAlpha (0.55f));
    juce::Path rim; rim.addCentredArc (tip.x, tip.y, rt * 0.86f, rt * 0.86f, 0.0f, 1.9f, 3.0f, true);
    g.strokePath (rim, juce::PathStrokeType (juce::jmax (0.6f, s * 0.012f)));
    g.setColour (juce::Colour (0xfff4ecdc).withAlpha (0.7f));                      // softer, duller specular
    g.fillEllipse (juce::Rectangle<float> (rt * 0.46f, rt * 0.32f).withCentre (tip.translated (-rt * 0.32f, -rt * 0.4f)));
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawEllipse (tipR, 0.6f);
}

void drawRedButton (juce::Graphics& g, juce::Rectangle<float> area, bool down)
{
    g.setColour (juce::Colour (0xff0d0c0b));
    g.fillRoundedRectangle (area.expanded (3.0f), 6.0f);
    auto cap = area.reduced (1.0f).translated (0.0f, down ? 1.5f : 0.0f);
    juce::ColourGradient cg (juce::Colour (down ? 0xffb63721 : 0xffe5512f), 0.0f, cap.getY(),
                             juce::Colour (0xff7d1a0c), 0.0f, cap.getBottom(), false);
    g.setGradientFill (cg);
    g.fillRoundedRectangle (cap, 4.0f);
    g.setColour (juce::Colours::white.withAlpha (down ? 0.1f : 0.28f));
    g.fillRoundedRectangle (cap.withHeight (cap.getHeight() * 0.35f).reduced (3.0f, 2.0f), 3.0f);
}

float dbToNeedle (float vuDb)
{
    const float lin = std::pow (10.0f, juce::jlimit (-30.0f, 6.0f, vuDb) / 20.0f);
    return (lin - 0.1f) / (std::pow (10.0f, 3.0f / 20.0f) - 0.1f);
}

//==============================================================================
void setSignature (juce::Image signatureInk) { signatureImage = signatureInk; }

//==============================================================================
// Per-pixel textures: walnut cheeks, brushed-aluminium nameplate, powder-coated faceplate.
void paintTextures (juce::Image& img, float scale)
{
    juce::Image::BitmapData data (img, juce::Image::BitmapData::readWrite);
    const float inv = 1.0f / scale;

    const juce::Colour walnutDark (0xff2a150a), walnutMid (0xff5c3119), walnutLight (0xff8c5532);

    for (int py = 0; py < data.height; ++py)
    {
        const float y = (float) py * inv;
        for (int px = 0; px < data.width; ++px)
        {
            const float x = (float) px * inv;
            juce::Colour c;

            if (x < 34.0f || x > W - 34.0f)
            {
                // --- walnut: long vertical grain with flowing figure, pores and a varnish sheen
                const float u = x < 34.0f ? x : W - x;                       // 0 at the outer edge
                const float seed = x < 34.0f ? 0.0f : 57.0f;
                const float flow = fbm ((x + seed) * 0.045f, y * 0.0035f, 4) * 7.0f + 0.8f * std::sin (y * 0.009f + seed);
                const float grain = 0.5f + 0.5f * std::sin (((x + seed) * 0.55f + flow) * 2.4f);
                const float figure = fbm ((x + seed) * 0.02f, y * 0.012f, 3);
                float t = 0.25f + 0.45f * figure + 0.3f * std::pow (grain, 3.0f);
                c = t < 0.5f ? blendColour (walnutDark, walnutMid, t * 2.0f) : blendColour (walnutMid, walnutLight, (t - 0.5f) * 2.0f);
                if (hash2 ((int) ((x + seed) * 3.0f), (int) (y * 0.6f)) > 0.975f) c = c.darker (0.35f);   // pores
                const float sheen = 0.13f * std::exp (-std::pow ((u - 12.0f) / 5.0f, 2.0f));             // varnish highlight
                c = c.brighter (sheen);
                const float edge = juce::jmin (u, 34.0f - u);                                            // rounded edges
                if (edge < 4.0f) c = c.darker ((4.0f - edge) * 0.18f);
                c = c.darker (0.1f * std::abs (y / H - 0.5f));
            }
            else if (y < 70.0f && headerStyle == 2)
            {
                // --- a walnut header board: grain running along it, a varnish sheen, rounded edges
                const float flow = fbm (x * 0.0035f, y * 0.05f, 4) * 7.0f + 0.8f * std::sin (x * 0.007f);
                const float grain = 0.5f + 0.5f * std::sin ((y * 0.6f + flow) * 2.4f);
                const float figure = fbm (x * 0.012f, y * 0.03f, 3);
                const float t = 0.25f + 0.45f * figure + 0.3f * std::pow (grain, 3.0f);
                c = t < 0.5f ? blendColour (walnutDark, walnutMid, t * 2.0f) : blendColour (walnutMid, walnutLight, (t - 0.5f) * 2.0f);
                if (hash2 ((int) (x * 0.6f), (int) (y * 3.0f)) > 0.975f) c = c.darker (0.35f);
                c = c.brighter (0.12f * std::exp (-std::pow ((y - 22.0f) / 9.0f, 2.0f)));
                const float edge = juce::jmin (y, 70.0f - y);
                if (edge < 4.0f) c = c.darker ((4.0f - edge) * 0.18f);
            }
            else if (y < 70.0f && headerStyle == 0)
            {
                // --- brushed aluminium: horizontal streaks, a soft anisotropic highlight band
                float lum = 0.93f - 0.15f * (y / 70.0f);
                lum += (valueNoise (x * 0.012f, y * 2.6f) - 0.5f) * 0.07f;
                lum += (valueNoise (x * 0.08f, y * 9.0f) - 0.5f) * 0.05f;
                lum += 0.09f * std::exp (-std::pow ((y - 24.0f) / 10.0f, 2.0f)) * (0.75f + 0.25f * valueNoise (x * 0.004f, 3.0f));
                lum += (hash2 (px, py) - 0.5f) * 0.025f;
                if (y > 66.0f) lum -= (y - 66.0f) * 0.06f;                                               // bevel
                if (y < 2.0f)  lum += (2.0f - y) * 0.05f;
                lum = juce::jlimit (0.0f, 1.0f, lum);
                // old faded brass: warm but muted, with a dull patina blooming here and there
                c = juce::Colour::fromFloatRGBA (juce::jmin (1.0f, lum * 1.0f), lum * 0.86f, lum * 0.69f, 1.0f);
                const float patina = juce::jlimit (0.0f, 1.0f, (fbm (x * 0.012f, y * 0.05f, 3) - 0.45f) * 2.2f);
                c = c.interpolatedWith (juce::Colour::fromFloatRGBA (lum * 0.64f, lum * 0.55f, lum * 0.47f, 1.0f), patina * 0.35f);
            }
            else
            {
                // --- aged cream aluminium, like the pin board's plate: satin grain along x, soft mottling,
                //     a little darker toward the bottom and the edges
                const float t = headerStyle == 1 ? y / H : juce::jmax (0.0f, (y - 70.0f) / (H - 70.0f));   // one surface top to bottom
                juce::Colour base = blendColour (juce::Colour (faceTop), juce::Colour (faceBottom), t);
                const float grain = (valueNoise (x * 0.004f, y * 2.7f) - 0.5f) * 0.07f + (valueNoise (x * 0.03f, y * 7.0f) - 0.5f) * 0.03f;
                const float mott = (fbm (x * 0.008f, y * 0.008f, 3) - 0.5f) * 0.08f;
                const float tooth = (hash2 (px, py) - 0.5f) * 0.03f;
                const float vx = (x - W * 0.5f) / (W * 0.5f), vy = (y - H * 0.55f) / (H * 0.6f);
                const float vig = 1.0f - 0.10f * juce::jmin (1.0f, vx * vx * 0.6f + vy * vy);
                c = base.withMultipliedBrightness (juce::jmax (0.2f, (1.0f + grain + mott + tooth) * vig));
            }
            data.setPixelColour (px, py, c);
        }
    }
}

// brass, from shadow to polished highlight: brightness in, colour out
juce::Colour brassAt (float l)
{
    struct Stop { float at; juce::uint32 c; };
    // old, faded brass: muted and a little grey, soft shadows, a dull glow rather than a shine
    static const Stop stops[] { { 0.0f, 0xff2e2016 }, { 0.28f, 0xff6f5236 }, { 0.52f, 0xffad885e }, { 0.76f, 0xffd3b389 }, { 1.0f, 0xffefdec1 } };
    l = juce::jlimit (0.0f, 1.0f, l);
    for (int i = 1; i < 5; ++i)
        if (l <= stops[i].at)
        {
            const float t = (l - stops[i - 1].at) / (stops[i].at - stops[i - 1].at);
            return juce::Colour (stops[i - 1].c).interpolatedWith (juce::Colour (stops[i].c), t);
        }
    return juce::Colour (stops[4].c);
}

// turn a photographed nickel part into brass: keep every bit of its light and shade, change the metal
juce::Image brassify (const juce::Image& src)
{
    if (! src.isValid()) return src;
    auto img = src.convertedToFormat (juce::Image::ARGB).createCopy();
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < img.getHeight(); ++y)
        for (int x = 0; x < img.getWidth(); ++x)
        {
            const auto c = bd.getPixelColour (x, y);
            if (c.getAlpha() == 0) continue;
            const float l = 0.3f * c.getFloatRed() + 0.59f * c.getFloatGreen() + 0.11f * c.getFloatBlue();
            bd.setPixelColour (x, y, brassAt (0.08f + 0.86f * std::pow (l, 0.9f)).withAlpha (c.getAlpha()));
        }
    return img;
}

//==============================================================================
void drawKnobBase (juce::Graphics& g, juce::Rectangle<float> sq)
{
    const float S = sq.getWidth();
    const auto c = sq.getCentre();
    const float rs = S * 0.34f, rc = rs * 0.62f;

    // soft contact shadow + cast shadow (light from top left)
    for (int i = 6; i >= 1; --i)
    {
        const float k = (float) i / 6.0f;
        g.setColour (juce::Colours::black.withAlpha (0.10f * (1.0f - k) + 0.02f));
        g.fillEllipse (juce::Rectangle<float> (rs * (2.0f + 0.55f * k), rs * (2.0f + 0.55f * k)).withCentre (c.translated (S * 0.025f * k, S * 0.05f * k)));
    }

    // knurled skirt: each ridge catches the light differently around the circle
    g.setColour (juce::Colour (0xff121110));
    g.fillEllipse (juce::Rectangle<float> (rs * 2.0f, rs * 2.0f).withCentre (c));
    constexpr int ridges = 96;
    for (int i = 0; i < ridges; ++i)
    {
        const float a = (float) i / (float) ridges * juce::MathConstants<float>::twoPi;
        const float L = 0.5f + 0.5f * std::cos (a - lightAngle);
        const auto ridge = blendColour (juce::Colour (0xff141312), juce::Colour (0xff6e6a63), L * L);
        g.setColour (ridge);
        g.drawLine ({ polar (c, rs * 0.80f, a), polar (c, rs * 0.985f, a) }, juce::jmax (0.8f, S * 0.011f));
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        const float a2 = a + juce::MathConstants<float>::pi / (float) ridges;
        g.drawLine ({ polar (c, rs * 0.80f, a2), polar (c, rs * 0.985f, a2) }, juce::jmax (0.5f, S * 0.006f));
    }
    // skirt shoulder: dark anodised ring with a top-left highlight
    juce::ColourGradient shoulder (juce::Colour (0xff3a3733), c.x - rs, c.y - rs, juce::Colour (0xff070706), c.x + rs * 0.7f, c.y + rs * 0.7f, false);
    g.setGradientFill (shoulder);
    g.fillEllipse (juce::Rectangle<float> (rs * 1.6f, rs * 1.6f).withCentre (c));
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    juce::Path rim;
    rim.addCentredArc (c.x, c.y, rs * 0.8f, rs * 0.8f, 0.0f, lightAngle - 1.2f, lightAngle + 1.2f, true);
    g.strokePath (rim, juce::PathStrokeType (juce::jmax (0.8f, S * 0.012f)));

    // machined brass cap: spun finish (conic highlights) + fine rings + chamfer
    constexpr int wedges = 144;
    for (int i = 0; i < wedges; ++i)
    {
        const float a0 = (float) i / (float) wedges * juce::MathConstants<float>::twoPi;
        const float a1 = (float) (i + 1) / (float) wedges * juce::MathConstants<float>::twoPi + 0.01f;
        const float mid = 0.5f * (a0 + a1);
        float lum = 0.60f + 0.20f * std::cos (2.0f * (mid - lightAngle)) + 0.08f * std::cos (mid - lightAngle);
        lum += (hash2 (i, 7) - 0.5f) * 0.05f;
        juce::Path wedge;
        wedge.addPieSegment (juce::Rectangle<float> (rc * 2.0f, rc * 2.0f).withCentre (c), a0, a1, 0.0f);
        g.setColour (brassAt (lum));
        g.fillPath (wedge);
    }
    for (int k = 1; k <= 16; ++k)
    {
        const float rr = rc * (float) k / 16.5f;
        g.setColour ((k % 2 == 0 ? juce::Colours::white : juce::Colours::black).withAlpha (0.035f));
        g.drawEllipse (juce::Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (c), 0.6f);
    }
    juce::ColourGradient chamfer (juce::Colour (0xfff4ead0).withAlpha (0.55f), c.x - rc, c.y - rc,
                                  juce::Colour (0xff1a1008).withAlpha (0.65f), c.x + rc, c.y + rc, false);
    g.setGradientFill (chamfer);
    juce::Path edge;
    edge.addEllipse (juce::Rectangle<float> (rc * 2.0f, rc * 2.0f).withCentre (c));
    g.strokePath (edge, juce::PathStrokeType (juce::jmax (1.0f, S * 0.016f)));
    juce::ColourGradient spec (juce::Colour (0xfffff6dc).withAlpha (0.28f), c.x - rc * 0.4f, c.y - rc * 0.5f,
                               juce::Colour (0xfffff6dc).withAlpha (0.0f), c.x - rc * 0.4f + rc * 0.45f, c.y - rc * 0.5f, true);
    g.setGradientFill (spec);
    g.fillEllipse (juce::Rectangle<float> (rc * 0.9f, rc * 0.9f).withCentre (c.translated (-rc * 0.4f, -rc * 0.5f)));
}

void drawKnobPointer (juce::Graphics& g, juce::Rectangle<float> sq, float pos)
{
    const float S = sq.getWidth();
    const auto c = sq.getCentre();
    const float rs = S * 0.34f, rc = rs * 0.62f;
    const float a = startAngle + juce::jlimit (0.0f, 1.0f, pos) * (endAngle - startAngle);

    // cream index line on the skirt
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawLine ({ polar (c, rc * 1.12f, a).translated (0.0f, 0.8f), polar (c, rs * 0.95f, a).translated (0.0f, 0.8f) }, juce::jmax (2.0f, S * 0.03f));
    g.setColour (Col::legend);
    g.drawLine ({ polar (c, rc * 1.12f, a), polar (c, rs * 0.95f, a) }, juce::jmax (2.0f, S * 0.03f));
    // engraved groove on the cap (dark cut with a lit lower lip)
    g.setColour (juce::Colours::white.withAlpha (0.5f));
    g.drawLine ({ polar (c, rc * 0.2f, a).translated (0.5f, 0.7f), polar (c, rc * 0.88f, a).translated (0.5f, 0.7f) }, 1.0f);
    g.setColour (juce::Colour (0xff1c1b19));
    g.drawLine ({ polar (c, rc * 0.2f, a), polar (c, rc * 0.88f, a) }, juce::jmax (1.4f, S * 0.02f));
}

namespace
{
const juce::Colour lcdInk (0xff1e261c);

// seven-segment digit: bit 0..6 = a b c d e f g
int segmentsFor (juce::juce_wchar c)
{
    switch (c)
    {
        case '0': return 0x3f; case '1': return 0x06; case '2': return 0x5b; case '3': return 0x4f;
        case '4': return 0x66; case '5': return 0x6d; case '6': return 0x7d; case '7': return 0x07;
        case '8': return 0x7f; case '9': return 0x6f; case '-': return 0x40;
        default: return 0;
    }
}

void drawDigit (juce::Graphics& g, juce::Rectangle<float> cell, int segs, bool dot, bool plus)
{
    const float w = cell.getWidth(), h = cell.getHeight(), t = juce::jmax (1.2f, w * 0.19f), gap = t * 0.18f;
    const float x0 = cell.getX(), y0 = cell.getY(), ym = y0 + h * 0.5f;
    auto hSeg = [&] (float y)
    {
        juce::Path p;
        p.startNewSubPath (x0 + gap + t * 0.5f, y);
        p.lineTo (x0 + gap + t, y - t * 0.5f); p.lineTo (x0 + w - gap - t, y - t * 0.5f);
        p.lineTo (x0 + w - gap - t * 0.5f, y); p.lineTo (x0 + w - gap - t, y + t * 0.5f);
        p.lineTo (x0 + gap + t, y + t * 0.5f); p.closeSubPath();
        return p;
    };
    auto vSeg = [&] (float x, float ya, float yb)
    {
        juce::Path p;
        p.startNewSubPath (x, ya + gap + t * 0.5f);
        p.lineTo (x + t * 0.5f, ya + gap + t); p.lineTo (x + t * 0.5f, yb - gap - t);
        p.lineTo (x, yb - gap - t * 0.5f); p.lineTo (x - t * 0.5f, yb - gap - t);
        p.lineTo (x - t * 0.5f, ya + gap + t); p.closeSubPath();
        return p;
    };
    const juce::Path seg[7] {
        hSeg (y0 + t * 0.5f), vSeg (x0 + w - t * 0.5f, y0, ym), vSeg (x0 + w - t * 0.5f, ym, y0 + h),
        hSeg (y0 + h - t * 0.5f), vSeg (x0 + t * 0.5f, ym, y0 + h), vSeg (x0 + t * 0.5f, y0, ym), hSeg (ym) };
    const auto slant = juce::AffineTransform::shear (-0.1f, 0.0f).translated (0.1f * ym, 0.0f);   // the classic lean
    for (int k = 0; k < 7; ++k)
    {
        g.setColour (lcdInk.withAlpha ((segs >> k) & 1 ? 0.88f : 0.055f));   // unlit segments still faintly show
        g.fillPath (seg[k], slant);
    }
    if (plus)
    {
        g.setColour (lcdInk.withAlpha (0.88f));
        g.fillPath (vSeg (x0 + w * 0.5f, y0 + h * 0.22f, y0 + h * 0.78f), slant);
    }
    g.setColour (lcdInk.withAlpha (dot ? 0.88f : 0.055f));
    g.fillRect (x0 + w + t * 0.15f, y0 + h - t, t, t);
}

// right-aligned in 'cells' character cells; '.' rides on the previous digit
void drawSegText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, int cells, float digitH)
{
    struct Ch { int segs; bool dot; bool plus; };
    std::vector<Ch> chars;
    for (auto c : text)
    {
        if (c == '.' && ! chars.empty()) { chars.back().dot = true; continue; }
        chars.push_back ({ segmentsFor (c), false, c == '+' });
        if (c == '+') chars.back().segs = 0x40;
    }
    while ((int) chars.size() < cells) chars.insert (chars.begin(), { 0, false, false });
    const float dw = digitH * 0.52f, pitch = dw + digitH * 0.2f;
    float x = area.getRight() - pitch * (float) cells;
    const float y = area.getCentreY() - digitH * 0.5f;
    for (int i = (int) chars.size() - cells; i < (int) chars.size(); ++i, x += pitch)
        drawDigit (g, { x, y, dw, digitH }, chars[(size_t) i].segs, chars[(size_t) i].dot, chars[(size_t) i].plus);
}

void printed (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, float size, juce::Colour c, juce::Justification j = juce::Justification::centredLeft)
{
    g.setFont (heavyFont (size).withExtraKerningFactor (0.18f));
    g.setColour (c);
    g.drawText (t, r, j, false);
}

} // namespace

void drawRubberButton (juce::Graphics& g, juce::Rectangle<float> r, bool down, const juce::String& text)
{
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.expanded (1.5f).translated (0.0f, 1.0f), 5.0f);
    const auto cap = r.translated (0.0f, down ? 1.0f : 0.0f);
    // old white plastic, gone a little ivory with age; a pressed key sits lower and catches less light
    juce::ColourGradient cg (juce::Colour (down ? 0xffd9d2c1 : 0xffece6d6), 0.0f, cap.getY(),
                             juce::Colour (down ? 0xffb3aa95 : 0xffc6bda8), 0.0f, cap.getBottom(), false);
    g.setGradientFill (cg);
    g.fillRoundedRectangle (cap, 4.5f);
    {
        // years of fingers: grime worked into the edges, a warmer yellowing towards one end, and fine specks
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path clip; clip.addRoundedRectangle (cap, 4.5f);
        g.reduceClipRegion (clip);
        const auto seed = (juce::uint32) (cap.getX() * 7.0f + cap.getY() * 131.0f);
        const auto rnd = [seed] (int i) { juce::uint32 h = seed * 2654435761u + (juce::uint32) i * 40503u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; return (float) (h & 0xffff) / 65535.0f; };
        juce::ColourGradient yellow (juce::Colour (0xffb89a5a).withAlpha (0.10f + 0.08f * rnd (1)), rnd (2) > 0.5f ? cap.getRight() : cap.getX(), cap.getY(),
                                     juce::Colour (0xffb89a5a).withAlpha (0.0f), cap.getCentreX(), cap.getCentreY(), true);
        g.setGradientFill (yellow);
        g.fillRect (cap);
        g.setColour (juce::Colour (0xff4a4134).withAlpha (0.22f));
        g.drawRoundedRectangle (cap.reduced (0.8f), 4.0f, 1.6f);
        for (int i = 0; i < 9; ++i)
        {
            g.setColour (juce::Colour (0xff3b342a).withAlpha (0.10f + 0.18f * rnd (10 + i)));
            g.fillEllipse (cap.getX() + 3.0f + rnd (30 + i) * (cap.getWidth() - 6.0f), cap.getY() + 2.0f + rnd (50 + i) * (cap.getHeight() - 4.0f), 0.9f, 0.9f);
        }
    }
    // soft moulded sheen fading down the cap, and a fine bright top edge
    juce::ColourGradient sheen (juce::Colours::white.withAlpha (down ? 0.12f : 0.35f), 0.0f, cap.getY(),
                                juce::Colours::white.withAlpha (0.0f), 0.0f, cap.getY() + cap.getHeight() * 0.55f, false);
    g.setGradientFill (sheen);
    g.fillRoundedRectangle (cap.reduced (1.0f), 4.0f);
    g.setColour (juce::Colours::white.withAlpha (down ? 0.3f : 0.65f));
    g.drawLine (cap.getX() + 5.0f, cap.getY() + 0.8f, cap.getRight() - 5.0f, cap.getY() + 0.8f, 0.7f);
    g.setColour (juce::Colour (0xff2a241c).withAlpha (0.55f));
    g.drawRoundedRectangle (cap, 4.5f, 0.7f);
    // the legend moulded into the key: tight lettering, truly centred, with a dark lip under it
    const auto f = heavyFont (9.0f).withExtraKerningFactor (0.06f);
    g.setFont (f);
    const auto tr = cap.translated (0.0f, -0.5f);
    g.setColour (juce::Colours::white.withAlpha (0.5f));
    g.drawText (text, tr.translated (0.0f, 0.8f), juce::Justification::centred, false);
    g.setColour (juce::Colour (0xff2b2620));
    g.drawText (text, tr, juce::Justification::centred, false);
}

void drawSectionFrame (juce::Graphics& g, const SectionLayout& s)
{
    const auto tf = heavyFont (11.0f).withExtraKerningFactor (0.18f);
    const float tw = textWidth (tf, s.title);
    const juce::Rectangle<float> tr (s.box.getX() + 12.0f, s.box.getY() - 7.0f, tw + 12.0f, 14.0f);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.excludeClipRegion (tr.toNearestInt());
        g.setColour (Col::ink.withAlpha (0.55f));
        g.drawRoundedRectangle (s.box, 7.0f, 1.2f);
    }
    engraveText (g, s.title, tr, tf, Col::ink);

    for (const auto& ctl : s.controls)
    {
        engraveText (g, ctl.label, ctl.labelArea, labelFont (9.5f).withExtraKerningFactor (0.14f), Col::ink);
        if (ctl.kind == Kind::Knob)
            drawKnobScale (g, ctl.widget, centredMarks (ctl.param));
        else if (ctl.kind == Kind::Stepped)
        {
            // click-stop positions with their names round the knob
            if (const auto* names = stepNames (ctl.param))
            {
                const int n = names->size();
                const auto c = ctl.widget.getCentre();
                const float S = ctl.widget.getWidth();
                g.setFont (heavyFont (7.5f).withExtraKerningFactor (0.12f));
                for (int k = 0; k < n; ++k)
                {
                    const float a = startAngle + (endAngle - startAngle) * (float) k / (float) (n - 1);
                    g.setColour (Col::ink.withAlpha (0.8f));
                    g.drawLine ({ polar (c, S * 0.40f, a), polar (c, S * 0.47f, a) }, 1.3f);
                    // names sit outside the knob; on the sides they hang outwards so they never cover it
                    const auto p = polar (c, S * 0.47f + 9.0f, a);
                    const float sx = std::sin (a);
                    juce::Rectangle<float> r (60.0f, 10.0f);
                    auto just = juce::Justification::centred;
                    if (sx < -0.3f)      { r = r.withPosition (p.x - 62.0f, p.y - 5.0f); just = juce::Justification::centredRight; }
                    else if (sx > 0.3f)  { r = r.withPosition (p.x + 2.0f, p.y - 5.0f);  just = juce::Justification::centredLeft; }
                    else                 { r = r.withCentre (p.translated (0.0f, std::cos (a) > 0.0f ? -4.0f : 4.0f)); }
                    g.setColour (Col::inkDim);
                    g.drawText ((*names)[k], r, just, false);
                }
            }
        }
        else if (ctl.kind == Kind::Toggle)
        {
            const float side = juce::jmin (ctl.widget.getWidth(), ctl.widget.getHeight());
            const auto cc = ctl.widget.getCentre();
            g.setFont (heavyFont (7.5f).withExtraKerningFactor (0.2f));
            g.setColour (Col::inkDim);
            // a two-way switch names its positions (up = the second), otherwise ON / OFF
            const auto* names = stepNames (ctl.param);
            const juce::String up = names != nullptr ? (*names)[1] : juce::String ("ON");
            const juce::String down = names != nullptr ? (*names)[0] : juce::String ("OFF");
            g.drawText (up, juce::Rectangle<float> (70.0f, 10.0f).withCentre (cc.translated (0.0f, -side * 0.5f - 3.0f)), juce::Justification::centred, false);
            g.drawText (down, juce::Rectangle<float> (70.0f, 10.0f).withCentre (cc.translated (0.0f, side * 0.5f + 3.0f)), juce::Justification::centred, false);
        }
    }
}


//==============================================================================
namespace
{
const juce::Colour brassInk (0xff23170c);

// the header's lettering colour: dark into brass, printed ink on the grey panel, a pale inlay in walnut
juce::Colour headerInk() { return headerStyle == 1 ? juce::Colour (0xff25221e) : headerStyle == 2 ? juce::Colour (0xffe4cfa4) : brassInk; }

void engravedOnBrass (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, const juce::Font& f, float alpha,
                      juce::Justification j = juce::Justification::centredLeft)
{
    g.setFont (f);
    if (headerStyle == 2)
    {
        // inlaid: a dark cut above, the pale fill
        g.setColour (juce::Colours::black.withAlpha (0.5f * alpha));
        g.drawText (t, r.translated (0.0f, -0.8f), j, false);
        g.setColour (headerInk().withAlpha (alpha * 0.92f));
        g.drawText (t, r, j, false);
        return;
    }
    g.setColour ((headerStyle == 1 ? juce::Colours::white : juce::Colour (0xfffff1d2)).withAlpha (headerStyle == 1 ? 0.4f : 0.55f));
    g.drawText (t, r.translated (0.0f, 1.0f), j, false);
    g.setColour (headerInk().withAlpha (alpha));
    g.drawText (t, r, j, false);
}
}

void drawLcdGlass (juce::Graphics& g, juce::Rectangle<float> d, bool lit)
{
    g.setColour (juce::Colour (0xff141210));
    g.fillRoundedRectangle (d.expanded (4.0f), 5.0f);
    g.setColour (juce::Colours::white.withAlpha (0.18f));
    g.drawRoundedRectangle (d.expanded (4.5f).translated (0.0f, 0.8f), 5.0f, 0.8f);
    juce::ColourGradient lcd (lit ? juce::Colour (0xffc6cdb4) : juce::Colour (0xff8f977f), d.getX(), d.getY(),
                              lit ? juce::Colour (0xffa9b396) : juce::Colour (0xff7a826a), d.getRight(), d.getBottom(), false);
    g.setGradientFill (lcd);
    g.fillRoundedRectangle (d, 2.0f);
    juce::ColourGradient inner (juce::Colours::black.withAlpha (0.25f), 0.0f, d.getY(), juce::Colours::transparentBlack, 0.0f, d.getY() + 7.0f, false);
    g.setGradientFill (inner);
    g.fillRect (d.withHeight (7.0f));
}

void drawLcdNumber (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& digits, int cells, float digitH, float alpha)
{
    if (alpha < 0.99f) g.beginTransparencyLayer (alpha);
    drawSegText (g, digits, area, cells, digitH);
    if (alpha < 0.99f) g.endTransparencyLayer();
}

void drawLcdText (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, float size, juce::Justification j, float alpha)
{
    printed (g, t, r, size, lcdInk.withAlpha (alpha), j);
}

namespace
{
const juce::Colour printInk (0xff25221e);              // old black screen-print ink, slightly brown
const juce::Colour plateTone (0xffc6c0ae);             // the aged aluminium, for rubbed-through print
const juce::Colour keyColour[3] { juce::Colour (0xff3a3631), juce::Colour (0xffa9301f), juce::Colour (0xffe2d3ae) };   // OFF charcoal, ACCENT faded red, BEAT nicotine ivory




//==============================================================================
// The Putney's printed pin board: aged aluminium round a glossy black-navy board
const juce::Colour lineWhite (0xffe4dac2);             // yellowed white lines on the board
const juce::Colour pinColour[4] { juce::Colour (0), juce::Colour (0xffe2d3ae), juce::Colour (0xffa9301f), juce::Colour (0xff2f7d66) };   // -, ivory, red, green





// a lifetime of wear over the whole cream face: oxidation, scratches, dust, grime at the edges
void drawFaceWear (juce::Graphics& g, juce::Rectangle<float> p)
{
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (p.toNearestInt());
    const float area = p.getWidth() * p.getHeight() / (554.0f * 538.0f);
    const int blots = (int) (70 * area), scratches = (int) (220 * area), dust = (int) (500 * area);
    for (int i = 0; i < blots; ++i)
    {
        const juce::Point<float> c { p.getX() + hash2 (i, 1301) * p.getWidth(), p.getY() + hash2 (i, 1303) * p.getHeight() };
        const float rr = 10.0f + 60.0f * hash2 (i, 1305) * hash2 (i, 1306);
        const bool dark = hash2 (i, 1307) > 0.35f;
        const juce::Colour tone = dark ? juce::Colour (0xff6b5f44) : juce::Colour (0xffe8e2d0);
        juce::ColourGradient blot (tone.withAlpha ((dark ? 0.09f : 0.11f) + 0.07f * hash2 (i, 1309)), c.x, c.y, tone.withAlpha (0.0f), c.x + rr, c.y, true);
        g.setGradientFill (blot);
        g.fillEllipse (juce::Rectangle<float> (rr * 2.0f, rr * (1.0f + hash2 (i, 1311))).withCentre (c));
    }
    for (int i = 0; i < scratches; ++i)
    {
        const float x = p.getX() + hash2 (i, 1401) * p.getWidth(), y = p.getY() + hash2 (i, 1403) * p.getHeight();
        const float ang = (hash2 (i, 1405) - 0.5f) * (hash2 (i, 1406) > 0.8f ? 3.0f : 0.35f);
        const float len = 4.0f + 46.0f * hash2 (i, 1407) * hash2 (i, 1408);
        g.setColour ((hash2 (i, 1409) > 0.45f ? juce::Colour (0xfff6f2e6) : juce::Colour (0xff4a4235)).withAlpha (0.10f + 0.14f * hash2 (i, 1411)));
        g.drawLine (x, y, x + std::cos (ang) * len, y + std::sin (ang) * len, 0.5f);
    }
    for (int i = 0; i < dust; ++i)
    {
        g.setColour (juce::Colour (0xff3d3427).withAlpha (0.08f + 0.18f * hash2 (i, 1501)));
        const float d = 0.5f + 1.1f * hash2 (i, 1503) * hash2 (i, 1504);
        g.fillEllipse (p.getX() + hash2 (i, 1505) * p.getWidth(), p.getY() + hash2 (i, 1507) * p.getHeight(), d, d);
    }
    const float e = 22.0f;
    juce::ColourGradient gt (juce::Colour (0x663a2f1d), 0.0f, p.getY(), juce::Colour (0x003a2f1d), 0.0f, p.getY() + e, false);
    g.setGradientFill (gt); g.fillRect (p.withHeight (e));
    juce::ColourGradient gb (juce::Colour (0x003a2f1d), 0.0f, p.getBottom() - e, juce::Colour (0x773a2f1d), 0.0f, p.getBottom(), false);
    g.setGradientFill (gb); g.fillRect (p.withTrimmedTop (p.getHeight() - e));
    juce::ColourGradient gl (juce::Colour (0x553a2f1d), p.getX(), 0.0f, juce::Colour (0x003a2f1d), p.getX() + e, 0.0f, false);
    g.setGradientFill (gl); g.fillRect (p.withWidth (e));
    juce::ColourGradient gr (juce::Colour (0x003a2f1d), p.getRight() - e, 0.0f, juce::Colour (0x553a2f1d), p.getRight(), 0.0f, false);
    g.setGradientFill (gr); g.fillRect (p.withTrimmedLeft (p.getWidth() - e));
}

} // namespace

//==============================================================================
// Wisp's layout
namespace
{
constexpr float stripY = 546.0f, stripH = 388.0f, stripGap = 10.0f;
constexpr float stripW = (W - 92.0f - stripGap * 3.0f) / 4.0f;
const juce::Colour phosphor = Col::phosphor;

std::vector<SectionLayout> buildSections()
{
    using namespace Params;
    using K = Kind;
    std::vector<SectionLayout> all;
    knobCap = 60.0f;
    for (int k = 0; k < numShadows; ++k)
    {
        const float x = 46.0f + (float) (k % 4) * (stripW + stripGap);   // four to a page
        const auto p = [k] (ShadowField f) { return shadowParam (k, f); };
        all.push_back (makeSectionIn ("", k, { x, stripY, stripW, stripH }, { x + 8.0f, stripY + 22.0f, stripW - 16.0f, stripH - 30.0f }, {
            { { p (sOn), "ON", K::Toggle }, { p (sWave), "WAVE", K::Selector }, { p (sTape), "PITCH", K::Toggle } },
            { { p (sCoarse), "COARSE", K::Knob }, { p (sFine), "FINE", K::Knob }, { p (sLevel), "LEVEL", K::Knob } },
            { { p (sDelay), "DELAY", K::Selector }, { p (sSpeed), "SPEED", K::Knob }, { p (sRepeats), "REPEATS", K::Selector } },
            { { p (sFollow), "FOLLOWS", K::Selector }, { p (sTone), "TONE", K::Knob }, { p (sPan), "PAN", K::Knob } } }));
        all.back().title = "OSCILLATOR " + juce::String (k + 1);
    }
    // beside the clock: two rows of the whole synth's controls
    knobCap = 72.0f;
    all.push_back (makeSection ("VOICE", -2, { 480.0f, 90.0f, 250.0f, 194.0f }, {
        { { voiceMode, "MODE", K::Selector }, { glide, "GLIDE", K::Knob } } }));
    all.push_back (makeSection ("SHAPE", -2, { 740.0f, 90.0f, 454.0f, 194.0f }, {
        { { attack, "ATTACK", K::Knob }, { decay, "DECAY", K::Knob }, { sustain, "SUSTAIN", K::Knob }, { release, "RELEASE", K::Knob } } }));
    all.push_back (makeSection ("FILTER", -2, { 480.0f, 294.0f, 354.0f, 194.0f }, {
        { { cutoff, "CUTOFF", K::Knob }, { resonance, "RESONANCE", K::Knob }, { drift, "DRIFT", K::Knob } } }));
    all.push_back (makeSection ("OUTPUT", -2, { 844.0f, 294.0f, 350.0f, 194.0f }, {
        { { spring, "SPRING", K::Knob }, { wow, "WOW", K::Knob }, { master, "MASTER", K::Knob } } }));
    knobCap = 92.0f;
    return all;
}

void drawScreenBezel (juce::Graphics& g)
{
    // an old instrument's CRT surround: black crinkle plate, a nickel ring, four thumbscrews
    const auto r = screenRect;
    const auto outer = r.expanded (17.0f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (outer.translated (0.0f, 3.0f), 14.0f);
    juce::ColourGradient bez (juce::Colour (0xff302d2a), outer.getX(), outer.getY(), juce::Colour (0xff0f0e0d), outer.getRight(), outer.getBottom(), false);
    g.setGradientFill (bez);
    g.fillRoundedRectangle (outer, 14.0f);
    for (int i = 0; i < 1400; ++i)   // crinkle finish
    {
        const float x = outer.getX() + hash2 (i, 31) * outer.getWidth(), y = outer.getY() + hash2 (i, 37) * outer.getHeight();
        if (r.expanded (8.0f).contains (x, y)) continue;
        g.setColour ((hash2 (i, 41) > 0.5f ? juce::Colours::white : juce::Colours::black).withAlpha (0.05f + 0.07f * hash2 (i, 43)));
        g.fillEllipse (x - 0.6f, y - 0.6f, 1.2f, 1.2f);
    }
    g.setColour (juce::Colours::white.withAlpha (0.1f));
    g.drawRoundedRectangle (outer.reduced (0.5f), 14.0f, 0.8f);

    // nickel ring, lit from above, a little tarnished
    const auto ring = r.expanded (7.5f);
    juce::ColourGradient nickel (juce::Colour (0xffa39d8e), 0.0f, ring.getY(), juce::Colour (0xff3f3b34), 0.0f, ring.getBottom(), false);
    nickel.addColour (0.4, juce::Colour (0xff767064));
    g.setGradientFill (nickel);
    g.drawRoundedRectangle (ring, screenRadius + 7.0f, 3.5f);
    {
        // dulled and tarnished with age: a brown film, worst towards the bottom
        juce::ColourGradient tarnish (juce::Colour (0xff4a3a22).withAlpha (0.15f), 0.0f, ring.getY(), juce::Colour (0xff4a3a22).withAlpha (0.45f), 0.0f, ring.getBottom(), false);
        g.setGradientFill (tarnish);
        g.drawRoundedRectangle (ring, screenRadius + 7.0f, 3.5f);
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.drawRoundedRectangle (ring.translated (0.0f, -1.2f).reduced (0.0f, 0.5f), screenRadius + 7.0f, 0.6f);
    }
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.drawRoundedRectangle (r.expanded (4.5f), screenRadius + 4.0f, 1.2f);
    g.setColour (juce::Colours::black);
    g.fillRoundedRectangle (r.expanded (3.5f), screenRadius + 3.0f);

    // knurled thumbscrews at the corners
    for (int i = 0; i < 4; ++i)
    {
        const juce::Point<float> c (i % 2 ? outer.getRight() - 9.0f : outer.getX() + 9.0f, i < 2 ? outer.getY() + 9.0f : outer.getBottom() - 9.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (juce::Rectangle<float> (13.0f, 13.0f).withCentre (c.translated (0.0f, 1.2f)));
        juce::ColourGradient s (juce::Colour (0xffcfcabe), c.x - 4.0f, c.y - 4.0f, juce::Colour (0xff4f4b44), c.x + 4.0f, c.y + 4.0f, false);
        g.setGradientFill (s);
        g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (c));
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        for (int k = 0; k < 16; ++k)
        {
            const float a = (float) k * juce::MathConstants<float>::twoPi / 16.0f;
            g.drawLine ({ polar (c, 4.2f, a), polar (c, 5.4f, a) }, 0.6f);
        }
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre (c.translated (-1.5f, -1.5f)));
    }

    // under the screen: the view keys' legend
    engraveText (g, "VIEW", { viewKeys[0].getX() - 64.0f, viewKeys[0].getY(), 54.0f, viewKeys[0].getHeight() },
                 heavyFont (9.0f).withExtraKerningFactor (0.3f), Col::ink, juce::Justification::centredRight);
}

// the face of the old tube: dim phosphor glow, an uneven burn, and the etched graticule
void screenUnder (juce::Graphics& g, int view, int lanes)
{
    const auto r = screenRect;
    juce::ColourGradient base (Col::tubeFace, r.getCentreX(), r.getCentreY() - 10.0f, Col::tubeEdge, r.getRight(), r.getBottom(), true);
    g.setGradientFill (base);
    g.fillRect (r);
    // years of the same trace have left a faint burn across the middle
    juce::ColourGradient burn (phosphor.withAlpha (0.045f), r.getCentreX(), r.getCentreY(), phosphor.withAlpha (0.0f), r.getCentreX() + r.getWidth() * 0.45f, r.getCentreY(), true);
    g.setGradientFill (burn);
    g.fillEllipse (r.withSizeKeepingCentre (r.getWidth() * 0.9f, r.getHeight() * 0.25f));

    if (view == 0)
    {
        // an etched graticule: 10 across, a row per oscillator that's on, fine ticks along the centre lines
        const auto inner = r.reduced (10.0f, 8.0f);
        const auto plot = inner.withTrimmedLeft (34.0f);
        lanes = juce::jlimit (1, 8, lanes);
        const float laneH = inner.getHeight() / (float) lanes;
        g.setColour (phosphor.withAlpha (0.11f));
        for (int i = 0; i <= 10; ++i)
            g.fillRect (plot.getX() + plot.getWidth() * (float) i / 10.0f - 0.4f, inner.getY(), 0.8f, inner.getHeight());
        for (int k = 0; k <= lanes; ++k)
            g.fillRect (inner.getX(), inner.getY() + laneH * (float) k - 0.4f, inner.getWidth(), 0.8f);
        g.setColour (phosphor.withAlpha (0.2f));
        const float cy = inner.getCentreY(), cx = plot.getCentreX();
        for (int i = 0; i <= 50; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / 50.0f;
            g.fillRect (x - 0.4f, cy - 2.5f, 0.8f, 5.0f);
        }
        for (int i = 0; i <= 40; ++i)
        {
            const float y = inner.getY() + inner.getHeight() * (float) i / 40.0f;
            g.fillRect (cx - 2.5f, y - 0.4f, 5.0f, 0.8f);
        }
        g.setColour (phosphor.withAlpha (0.07f));   // each lane's own baseline
        for (int k = 0; k < lanes; ++k)
            g.fillRect (plot.getX(), inner.getY() + laneH * ((float) k + 0.5f) - 0.3f, plot.getWidth(), 0.6f);
    }
}

// the old glass in front: scanlines, a yellowed filter, dust, scratches, reflections, dark curved corners
void screenOver (juce::Graphics& g)
{
    const auto r = screenRect;
    g.setColour (juce::Colours::black.withAlpha (0.16f));
    for (float y = r.getY(); y < r.getBottom(); y += 2.2f)
        g.fillRect (r.getX(), y, r.getWidth(), 0.8f);
    juce::ColourGradient aged (juce::Colour (0xff8a6a2a).withAlpha (0.05f), r.getCentreX(), r.getCentreY(), juce::Colour (0xff8a6a2a).withAlpha (0.24f), r.getX(), r.getY(), true);
    g.setGradientFill (aged);
    g.fillRect (r);
    // the tube bulges: dark falling away to the edges and right into the corners
    juce::ColourGradient vig (juce::Colours::transparentBlack, r.getCentreX(), r.getCentreY(), juce::Colours::black.withAlpha (0.8f), r.getX() - 10.0f, r.getY() - 10.0f, true);
    vig.addColour (0.55, juce::Colours::transparentBlack);
    vig.addColour (0.82, juce::Colours::black.withAlpha (0.35f));
    g.setGradientFill (vig);
    g.fillRect (r);
    for (int i = 0; i < 6; ++i)   // inner shadow round the rim
    {
        g.setColour (juce::Colours::black.withAlpha (0.12f));
        g.drawRoundedRectangle (r.reduced ((float) i * 1.5f), screenRadius + 8.0f - (float) i, 2.0f);
    }
    // dust and hairline scratches
    for (int i = 0; i < 220; ++i)
    {
        g.setColour ((hash2 (i, 61) > 0.3f ? juce::Colour (0xffd8d2c0) : juce::Colours::black).withAlpha (0.05f + 0.12f * hash2 (i, 62)));
        const float d = 0.5f + 1.3f * hash2 (i, 63) * hash2 (i, 64);
        g.fillEllipse (r.getX() + hash2 (i, 65) * r.getWidth(), r.getY() + hash2 (i, 66) * r.getHeight(), d, d);
    }
    for (int i = 0; i < 7; ++i)
    {
        const juce::Point<float> a (r.getX() + hash2 (i, 71) * r.getWidth(), r.getY() + hash2 (i, 72) * r.getHeight());
        const float ang = hash2 (i, 73) * 3.0f, len = 20.0f + 70.0f * hash2 (i, 74);
        g.setColour (juce::Colours::white.withAlpha (0.05f + 0.04f * hash2 (i, 75)));
        g.drawLine ({ a, a + juce::Point<float> (std::cos (ang), std::sin (ang)) * len }, 0.5f);
    }
    // curved glass: a broad soft reflection top left, a thin bright streak, a faint one bottom right
    juce::Path sheen;
    sheen.startNewSubPath (r.getX(), r.getY());
    sheen.lineTo (r.getX() + r.getWidth() * 0.62f, r.getY());
    sheen.quadraticTo (r.getX() + r.getWidth() * 0.3f, r.getY() + r.getHeight() * 0.18f, r.getX(), r.getY() + r.getHeight() * 0.55f);
    sheen.closeSubPath();
    juce::ColourGradient sh (juce::Colours::white.withAlpha (0.1f), r.getX(), r.getY(), juce::Colours::white.withAlpha (0.0f), r.getX() + r.getWidth() * 0.35f, r.getY() + r.getHeight() * 0.3f, false);
    g.setGradientFill (sh);
    g.fillPath (sheen);
    juce::Path streak;
    streak.addCentredArc (r.getX() + r.getWidth() * 0.62f, r.getY() + r.getHeight() * 0.7f, r.getWidth() * 0.55f, r.getHeight() * 0.62f, 0.0f, -1.25f, -0.55f, true);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.strokePath (streak, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::ColourGradient low (juce::Colours::white.withAlpha (0.0f), r.getRight() - r.getWidth() * 0.3f, r.getBottom() - r.getHeight() * 0.3f, juce::Colours::white.withAlpha (0.04f), r.getRight(), r.getBottom(), false);
    g.setGradientFill (low);
    g.fillRect (r);
    // the tube's rounded corners
    juce::Path corners;
    corners.addRectangle (r.expanded (1.0f));
    corners.addRoundedRectangle (r, screenRadius + 8.0f);
    corners.setUsingNonZeroWinding (false);
    g.setColour (juce::Colours::black);
    g.fillPath (corners);
}

} // namespace

const std::vector<SectionLayout>& sections()
{
    static const std::vector<SectionLayout> all = buildSections();
    return all;
}

int stripSection (int shadow) { return shadow; }

//==============================================================================
void drawBackground (juce::Graphics& g, int page)
{
    // the header's edge: a raised plate casts a shadow; the grey panel just has a fine scored line
    if (headerStyle != 1)
    {
        juce::ColourGradient hs (juce::Colours::black.withAlpha (0.5f), 0.0f, 70.0f, juce::Colours::transparentBlack, 0.0f, 82.0f, false);
        g.setGradientFill (hs);
        g.fillRect (34.0f, 70.0f, W - 68.0f, 12.0f);
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawHorizontalLine (70, 34.0f, W - 34.0f);
    }

    const float x0 = 64.0f;
    // the header block sits centred in the band above the sections (y 0..90)
    const auto nameFont = wideFont (36.0f);
    const float nameW = textWidth (nameFont, "WISP");
    // what it is, as briefly as an old maker's plate would put it, set to exactly the logo's width
    const juce::String subtitle ("8-OSCILLATOR ECHO SYNTHESISER");
    const float subSize = 7.6f;
    const float subPlain = textWidth (heavyFont (subSize), subtitle);
    const auto subFont = heavyFont (subSize).withExtraKerningFactor ((nameW - 3.0f - subPlain) / (subSize * (float) (subtitle.length() - 1)));
    const float subW = nameW;
    engravedOnBrass (g, "WISP", { x0, 13.0f, nameW + 20.0f, 42.0f }, nameFont, 1.0f);
    engravedOnBrass (g, subtitle, { x0 + 2.0f, 55.0f, subW + 20.0f, 12.0f }, subFont, 0.85f);
    const float divX = x0 + nameW + 16.0f;
    g.setColour ((headerStyle == 2 ? juce::Colours::black : juce::Colour (0xfffff1d2)).withAlpha (0.4f));
    g.fillRect (divX + 1.0f, 26.0f, 1.0f, 36.0f);
    g.setColour (headerInk().withAlpha (0.55f));
    g.fillRect (divX, 26.0f, 1.2f, 36.0f);
    if (signatureImage.isValid())
    {
        const float sh = 32.0f, sw = sh * (float) signatureImage.getWidth() / (float) signatureImage.getHeight();
        g.setColour (headerInk().withAlpha (0.78f));
        g.drawImage (signatureImage, juce::Rectangle<float> (divX + 14.0f, 44.0f - sh * 0.5f, sw, sh), juce::RectanglePlacement::stretchToFit, true);
    }
    engravedOnBrass (g, "POWER", { powerLamp.x - 25.0f, powerLamp.y + 16.0f, 50.0f, 12.0f }, heavyFont (8.0f).withExtraKerningFactor (0.25f), 0.8f, juce::Justification::centred);
    drawScrew (g, { 48.0f, 44.0f }, 5.0f, 0.6f);
    drawScrew (g, { W - 48.0f, 44.0f }, 5.0f, 2.1f);

    drawFaceWear (g, headerStyle == 1 ? juce::Rectangle<float> { 34.0f, 0.0f, W - 68.0f, H } : juce::Rectangle<float> { 34.0f, 71.0f, W - 68.0f, H - 71.0f });   // one surface: the wear runs right to the top
    const auto& all = sections();
    for (size_t i = 0; i < all.size(); ++i)
        if (i >= (size_t) Params::numShadows || pageOf ((int) i) == page)
            drawSectionFrame (g, all[i]);
    drawSectionFrame (g, { "DISPLAY", -2, clockBox, {} });

    // the page keys' legends
    engraveText (g, "OSCILLATORS", { 46.0f, 506.0f, 300.0f, 26.0f }, heavyFont (11.0f).withExtraKerningFactor (0.4f), Col::ink, juce::Justification::centredLeft);
    g.setColour (Col::ink.withAlpha (0.35f));
    g.fillRect (210.0f, pageKeys[0].getCentreY(), pageKeys[0].getX() - 76.0f - 210.0f, 1.0f);
    engraveText (g, "VIEW", { pageKeys[0].getX() - 64.0f, pageKeys[0].getY(), 54.0f, pageKeys[0].getHeight() },
                 heavyFont (9.0f).withExtraKerningFactor (0.3f), Col::ink, juce::Justification::centredRight);
    drawScreenBezel (g);
}

void drawClock (juce::Graphics& g, const ClockView& v)
{
    const auto c = clockCentre;
    const float R = clockRadius;
    const auto disc = juce::Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c);
    juce::Graphics::ScopedSaveState ss (g);
    juce::Path clip; clip.addRoundedRectangle (screenRect, screenRadius + 8.0f);
    g.reduceClipRegion (clip);

    g.setColour (phosphor.withAlpha (0.12f));
    g.drawEllipse (disc, 1.0f);
    g.setFont (heavyFont (7.5f).withExtraKerningFactor (0.3f));
    g.setColour (phosphor.withAlpha (0.55f));
    g.drawText ("PHASE CLOCK", screenRect.reduced (12.0f, 8.0f).withHeight (12.0f), juce::Justification::centredLeft, false);
    g.setColour (phosphor.withAlpha (0.35f));
    g.drawText ("SLOWER SLIPS CLOCKWISE", screenRect.reduced (12.0f, 8.0f).withTrimmedTop (screenRect.getHeight() - 28.0f), juce::Justification::centredRight, false);

    const float lift = 0.6f * v.stitchFlash;
    // graticule: hour ticks and a faint cross
    for (int i = 0; i < 12; ++i)
    {
        const float a = (float) i * juce::MathConstants<float>::twoPi / 12.0f;
        g.setColour (phosphor.withAlpha ((i == 0 ? 0.55f : 0.22f) + lift * 0.3f));
        g.drawLine ({ polar (c, R - 3.0f, a), polar (c, R - (i % 3 == 0 ? 12.0f : 7.0f), a) }, i == 0 ? 2.0f : 1.0f);
    }
    g.setColour (phosphor.withAlpha (0.07f));
    g.drawLine (c.x, c.y - R, c.x, c.y + R, 0.8f);
    g.drawLine (c.x - R, c.y, c.x + R, c.y, 0.8f);
    g.setFont (heavyFont (7.0f).withExtraKerningFactor (0.25f));
    g.setColour (phosphor.withAlpha (0.4f));
    g.drawText ("LATE", juce::Rectangle<float> (40.0f, 10.0f).withCentre (polar (c, R - 22.0f, 0.42f)), juce::Justification::centred, false);
    g.drawText ("EARLY", juce::Rectangle<float> (40.0f, 10.0f).withCentre (polar (c, R - 22.0f, -0.42f)), juce::Justification::centred, false);
    g.setColour (phosphor.withAlpha (0.6f));
    g.drawText ("IN STEP", juce::Rectangle<float> (50.0f, 10.0f).withCentre (polar (c, R - 22.0f, 0.0f)), juce::Justification::centred, false);

    // each shadow's orbit
    for (int k = 0; k < Params::numShadows; ++k)
    {
        const float r = 42.0f + 14.0f * (float) k;
        g.setColour (phosphor.withAlpha ((v.on[k] ? 0.13f : 0.04f) + lift * 0.25f));
        g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c), 0.8f);
        if (! v.on[k]) continue;

        const float twoPi = juce::MathConstants<float>::twoPi;
        const float a = v.drift[k] * twoPi;
        // the trail back to 12 o'clock shows which way, and how far, it has slipped
        if (std::abs (v.speed[k] - 1.0f) > 0.0005f && v.drift[k] > 0.0005f && v.drift[k] < 0.9995f)
        {
            juce::Path trail;
            if (v.speed[k] < 1.0f) trail.addCentredArc (c.x, c.y, r, r, 0.0f, 0.0f, a, true);
            else                   trail.addCentredArc (c.x, c.y, r, r, 0.0f, 0.0f, a - twoPi, true);
            g.setColour (phosphor.withAlpha (0.32f));
            g.strokePath (trail, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        const auto p = polar (c, r, a);
        const float f = juce::jlimit (0.0f, 1.0f, v.flash[k]);
        juce::ColourGradient glow (phosphor.withAlpha (0.25f + 0.5f * f), p.x, p.y, phosphor.withAlpha (0.0f), p.x + 9.0f + 10.0f * f, p.y, true);
        g.setGradientFill (glow);
        g.fillEllipse (juce::Rectangle<float> (40.0f, 40.0f).withCentre (p));
        const float dr = 5.6f + 1.2f * f;
        g.setColour (phosphor.interpolatedWith (juce::Colours::white, 0.25f + 0.5f * f));
        g.fillEllipse (juce::Rectangle<float> (dr * 2.0f, dr * 2.0f).withCentre (p));
        g.setColour (Col::tubeEdge);
        g.setFont (heavyFont (8.0f));
        g.drawText (juce::String (k + 1), juce::Rectangle<float> (12.0f, 12.0f).withCentre (p.translated (0.0f, 0.5f)), juce::Justification::centred, false);
    }

    // you, in the middle
    {
        const float f = juce::jlimit (0.0f, 1.0f, v.youFlash);
        juce::ColourGradient glow (phosphor.withAlpha (0.2f + 0.5f * f), c.x, c.y, phosphor.withAlpha (0.0f), c.x + 30.0f, c.y, true);
        g.setGradientFill (glow);
        g.fillEllipse (juce::Rectangle<float> (60.0f, 60.0f).withCentre (c));
        g.setColour (phosphor.withAlpha (0.6f + 0.4f * f));
        g.drawEllipse (juce::Rectangle<float> (34.0f, 34.0f).withCentre (c), 1.2f);
        g.setFont (heavyFont (8.5f).withExtraKerningFactor (0.15f));
        g.drawText ("KEYS", juce::Rectangle<float> (40.0f, 12.0f).withCentre (c), juce::Justification::centred, false);
    }

    if (v.stitchFlash > 0.01f)
    {
        g.setColour (phosphor.withAlpha (0.14f * v.stitchFlash));
        g.fillRect (screenRect);
    }
}

void drawScope (juce::Graphics& g, const ScopeView& v)
{
    const auto r = screenRect;
    juce::Graphics::ScopedSaveState ss (g);
    juce::Path clip; clip.addRoundedRectangle (r, screenRadius + 8.0f);
    g.reduceClipRegion (clip);
    const auto inner = r.reduced (10.0f, 8.0f);
    const float labelW = 34.0f;
    int shown[Params::numShadows], lanes = 0;
    for (int k = 0; k < Params::numShadows; ++k)
        if (v.on[k]) shown[lanes++] = k;
    if (lanes == 0)
    {
        g.setFont (heavyFont (9.0f).withExtraKerningFactor (0.3f));
        g.setColour (phosphor.withAlpha (0.5f));
        g.drawText ("NO OSCILLATORS ON", inner, juce::Justification::centred, false);
        return;
    }
    const float laneH = inner.getHeight() / (float) lanes;
    const auto plot = inner.withTrimmedLeft (labelW);


    static const char* waveShort[] { "SIN", "TRI", "SAW", "SQR", "PLS" };
    for (int lane = 0; lane < lanes; ++lane)
    {
        const int k = shown[lane];
        const float top = inner.getY() + laneH * (float) lane;
        const float mid = top + laneH * 0.5f;

        // the oscillator's number, glowing as it plays, and its wave
        const float f = v.on[k] ? juce::jlimit (0.0f, 1.0f, v.flash[k]) : 0.0f;
        const auto num = juce::Rectangle<float> (16.0f, 14.0f).withCentre ({ inner.getX() + 9.0f, mid - 4.0f });
        if (f > 0.02f) { g.setColour (phosphor.withAlpha (0.15f + 0.6f * f)); g.fillRoundedRectangle (num, 2.5f); }
        g.setColour (phosphor.withAlpha (v.on[k] ? 0.5f : 0.15f));
        g.drawRoundedRectangle (num, 2.5f, 0.8f);
        g.setFont (heavyFont (8.5f));
        g.setColour ((f > 0.5f ? Col::tubeEdge : phosphor).withAlpha (v.on[k] ? 1.0f : 0.3f));
        g.drawText (juce::String (k + 1), num, juce::Justification::centred, false);
        g.setFont (heavyFont (6.0f).withExtraKerningFactor (0.15f));
        g.setColour (phosphor.withAlpha (v.on[k] ? 0.45f : 0.15f));
        g.drawText (v.on[k] ? waveShort[juce::jlimit (0, 4, v.wave[k])] : "OFF",
                    juce::Rectangle<float> (inner.getX(), mid + 4.0f, labelW, 8.0f), juce::Justification::centredLeft, false);
        if (! v.on[k]) continue;

        // the trace: a soft halo, then the bright line
        juce::Path p;
        const float amp = laneH * 0.42f;
        for (int i = 0; i < ScopeView::points; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / (float) (ScopeView::points - 1);
            const float y = mid - v.trace[k][i] * amp;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        // phosphor bloom: a wide faint glow, a softer halo, then the bright line
        g.setColour (phosphor.withAlpha (0.06f));
        g.strokePath (p, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (phosphor.withAlpha (0.16f));
        g.strokePath (p, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (phosphor.interpolatedWith (juce::Colours::white, 0.12f));
        g.strokePath (p, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setFont (heavyFont (6.5f).withExtraKerningFactor (0.3f));
    g.setColour (phosphor.withAlpha (0.35f));
    g.drawText ("2.5 MS / DIV", juce::Rectangle<float> (plot.getRight() - 90.0f, r.getBottom() - 13.0f, 82.0f, 9.0f), juce::Justification::centredRight, false);
}

void drawScreen (juce::Graphics& g, int view, bool layerUnder, int lanes)
{
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (screenRect.toNearestInt());
    if (layerUnder) screenUnder (g, view, lanes);
    else            screenOver (g);
}

// a key with its own lamp set into it, lit when chosen
void drawLitKey (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, bool lit)
{
    drawRubberButton (g, r, lit, {});
    const auto cap = r.translated (0.0f, lit ? 1.0f : 0.0f);
    const juce::Point<float> lamp (cap.getX() + 12.0f, cap.getCentreY());
    drawLamp (g, lamp, 3.2f, lit, Col::lampAmber);
    const auto f = heavyFont (9.0f).withExtraKerningFactor (0.08f);
    g.setFont (f);
    const auto tr = cap.withTrimmedLeft (18.0f).translated (0.0f, -0.5f);
    // printed legend on the white plastic: dark ink, a touch blacker on the chosen key
    g.setColour (juce::Colours::white.withAlpha (0.5f));
    g.drawText (text, tr.translated (0.0f, 0.8f), juce::Justification::centred, false);
    g.setColour (lit ? juce::Colour (0xff1c1915) : juce::Colour (0xff3d372f));
    g.drawText (text, tr, juce::Justification::centred, false);
}

} // namespace Skin
