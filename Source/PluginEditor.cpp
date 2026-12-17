#include "PluginEditor.h"
#include "BinaryData.h"

namespace
{
juce::Typeface::Ptr tf (const char* data, int size) { return juce::Typeface::createSystemTypefaceFor (data, (size_t) size); }

void loadArtOnce()
{
    static bool done = false;
    if (done) return;
    done = true;
    Skin::setTypefaces (tf (BinaryData::bitter_italic_ttf, BinaryData::bitter_italic_ttfSize),
                        tf (BinaryData::anton_ttf, BinaryData::anton_ttfSize),
                        tf (BinaryData::montserrat_semibold_ttf, BinaryData::montserrat_semibold_ttfSize),
                        tf (BinaryData::montserrat_extrabold_ttf, BinaryData::montserrat_extrabold_ttfSize));
    Skin::setExtraTypefaces (tf (BinaryData::archivo_black_ttf, BinaryData::archivo_black_ttfSize), nullptr);
    Skin::setToggleArt (juce::ImageCache::getFromMemory (BinaryData::art_toggle_off_png, BinaryData::art_toggle_off_pngSize),
                        juce::ImageCache::getFromMemory (BinaryData::art_toggle_on_png, BinaryData::art_toggle_on_pngSize));
}

float physicalScale (juce::Graphics& g)
{
    return juce::jlimit (0.5f, 6.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
}
} // namespace

//==============================================================================
WispLookAndFeel::WispLookAndFeel()
{
    // pop-up readings glow green, like the screens
    const auto phosphor = Skin::Col::phosphor;
    setColour (juce::BubbleComponent::backgroundColourId, Skin::Col::tubeFace);
    setColour (juce::BubbleComponent::outlineColourId, phosphor.withAlpha (0.45f));
    setColour (juce::TooltipWindow::backgroundColourId, Skin::Col::tubeFace);
    setColour (juce::TooltipWindow::outlineColourId, phosphor.withAlpha (0.45f));
    setColour (juce::TooltipWindow::textColourId, phosphor);
    setColour (juce::Slider::textBoxTextColourId, phosphor);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1b1916));
    setColour (juce::PopupMenu::textColourId, Skin::Col::legend);
    setColour (juce::PopupMenu::headerTextColourId, Skin::Col::legendDim);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Skin::Col::amber);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (0xff1b1916));
}

void WispLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider& slider)
{
    const juce::Rectangle<float> r ((float) x, (float) y, (float) w, (float) h);
    if (slider.getProperties()["selector"])
    {
        const auto value = slider.getValue();
        const int steps = (int) std::round (slider.getMaximum() - slider.getMinimum()) + 1;
        Skin::drawSelector (g, r, (int) std::round (value - slider.getMinimum()), steps, slider.getTextFromValue (value).toUpperCase());
        return;
    }
    const float side = juce::jmin (r.getWidth(), r.getHeight());
    const auto sq = r.withSizeKeepingCentre (side, side);
    const float scale = physicalScale (g);
    const int px = juce::roundToInt (side * scale);
    auto& img = knobCache[px];
    if (img.isNull())
    {
        img = juce::Image (juce::Image::ARGB, px, px, true);
        juce::Graphics kg (img);
        kg.addTransform (juce::AffineTransform::scale ((float) px / side));
        Skin::drawKnobBase (kg, { 0.0f, 0.0f, side, side });
    }
    g.setOpacity (1.0f);
    g.drawImage (img, sq);
    Skin::drawKnobPointer (g, sq, pos);
}

void WispLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool)
{
    Skin::drawToggle (g, b.getLocalBounds().toFloat(), b.getToggleState());
}

//==============================================================================
SelectorSlider::SelectorSlider()
    : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox)
{
    getProperties().set ("selector", true);
    setMouseDragSensitivity (160);
}

void SelectorSlider::mouseDown (const juce::MouseEvent& e)
{
    juce::Rectangle<float> window, knob;
    Skin::selectorParts (getLocalBounds().toFloat(), window, knob);
    if (e.mods.isPopupMenu() || window.contains (e.position))
    {
        juce::PopupMenu menu;
        const int steps = (int) std::round (getMaximum() - getMinimum()) + 1;
        for (int i = 0; i < steps; ++i)
        {
            const double v = getMinimum() + i;
            menu.addItem (i + 1, getTextFromValue (v), ! allowed || allowed (i), std::abs (getValue() - v) < 0.5);
        }
        juce::Component::SafePointer<SelectorSlider> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int result)
        {
            if (safe != nullptr && result > 0) safe->setValue (safe->getMinimum() + result - 1, juce::sendNotificationSync);
        });
        return;
    }
    juce::Slider::mouseDown (e);
}

//==============================================================================
DisplayPanel::DisplayPanel (WispProcessor& p) : processor (p)
{
    setBounds (Skin::screenRect.toNearestInt());
    setInterceptsMouseClicks (false, false);
}

void DisplayPanel::readScope()
{
    // 25 ms of each oscillator, started on a rising zero crossing so the wave stands still
    auto& e = processor.engine;
    constexpr int size = Wisp::Engine::scopeSize, mask = size - 1;
    const int n = juce::jlimit (64, size / 2, (int) (e.sampleRate() * 0.025));
    const int end = e.scopePos.load (std::memory_order_acquire);
    float buf[size];
    for (int k = 0; k < Params::numShadows; ++k)
    {
        if (! scope.on[k]) continue;
        for (int i = 0; i < size; ++i) buf[i] = e.scope[k][(end + i) & mask].load (std::memory_order_relaxed);   // oldest first
        int start = size - n;
        for (int i = size - n; i > size - n - 1500 && i > 1; --i)
            if (buf[i - 1] <= 0.0f && buf[i] > 0.0f) { start = i; break; }
        for (int p = 0; p < Skin::ScopeView::points; ++p)
        {
            const float pos = (float) start + (float) n * (float) p / (float) (Skin::ScopeView::points - 1);
            const int i0 = juce::jlimit (0, size - 2, (int) pos);
            const float x = buf[i0] + (buf[i0 + 1] - buf[i0]) * (pos - (float) i0);
            scope.trace[k][p] = std::tanh (x * 6.0f);   // quiet echoes still show, loud notes don't clip the lane
        }
    }
}

void DisplayPanel::tick()
{
    using namespace Params;
    auto& e = processor.engine;
    for (int k = 0; k < numShadows; ++k)
    {
        const bool on = processor.raw (shadowParam (k, sOn)) > 0.5f;
        const auto f = e.firedCount[k].load();
        const float flash = f != lastFired[k] ? 1.0f : clock.flash[k] * 0.82f;
        lastFired[k] = f;
        const int delayIdx = juce::roundToInt (processor.raw (shadowParam (k, sDelay)));

        clock.on[k] = on && delayIdx > 0;
        clock.speed[k] = speedRatio (processor.raw (shadowParam (k, sSpeed)));
        clock.drift[k] = e.driftShown[k].load();
        clock.carrying[k] = e.carrying[k].load();
        clock.flash[k] = flash;

        scope.on[k] = on;
        scope.flash[k] = flash;
        scope.wave[k] = juce::jlimit (0, 4, juce::roundToInt (processor.raw (shadowParam (k, sWave))));
    }
    if (processor.display.load() == 0) readScope();
    const auto y = processor.youPlayed.load();
    clock.youFlash = y != lastYou ? 1.0f : clock.youFlash * 0.85f;
    lastYou = y;
    const auto s = e.stitchCount.load();
    clock.stitchFlash = s != lastStitch ? 1.0f : clock.stitchFlash * 0.88f;
    lastStitch = s;
    repaint();
}

void DisplayPanel::paint (juce::Graphics& g)
{
    const int view = processor.display.load() == 1 ? 1 : 0;
    const float ps = juce::jlimit (0.5f, 6.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (std::abs (ps - layerScale) > 0.01f) { layerScale = ps; under[0] = under[1] = over = {}; }
    int lanes = 0;
    for (bool o : scope.on) lanes += o ? 1 : 0;
    lanes = juce::jmax (1, lanes);
    if (lanes != layerLanes) { layerLanes = lanes; under[0] = {}; }
    const auto area = Skin::screenRect;
    const auto layer = [&] (juce::Image& img, int v, bool isUnder)
    {
        if (img.isNull())
        {
            img = juce::Image (juce::Image::ARGB, juce::roundToInt (area.getWidth() * ps), juce::roundToInt (area.getHeight() * ps), true);
            juce::Graphics lg (img);
            lg.addTransform (juce::AffineTransform::translation (-area.getX(), -area.getY()).scaled (ps));
            Skin::drawScreen (lg, v, isUnder, layerLanes);
        }
        g.drawImage (img, juce::Rectangle<float> (0.0f, 0.0f, area.getWidth(), area.getHeight()));
    };
    g.setOpacity (1.0f);
    layer (under[view], view, true);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::translation ((float) -getX(), (float) -getY()));
        if (view == 1) Skin::drawClock (g, clock);
        else           Skin::drawScope (g, scope);
    }
    g.setOpacity (1.0f);
    layer (over, 0, false);
}

//==============================================================================
LitKey::LitKey (juce::Rectangle<float> k, juce::String text, std::function<void()> press)
    : key (k), label (std::move (text)), onPress (std::move (press))
{
    setBounds (key.expanded (4.0f).toNearestInt());
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void LitKey::paint (juce::Graphics& g)
{
    g.addTransform (juce::AffineTransform::translation ((float) -getX(), (float) -getY()));
    Skin::drawLitKey (g, key, label, lit);
}

//==============================================================================
StripLamps::StripLamps (WispProcessor& p) : processor (p)
{
    setBounds (0, 0, (int) Skin::W, (int) Skin::H);
    setInterceptsMouseClicks (false, false);
}

void StripLamps::tick()
{
    for (int k = 0; k < Params::numShadows; ++k)
    {
        const auto f = processor.engine.firedCount[k].load();
        const bool o = processor.raw (Params::shadowParam (k, Params::sOn)) > 0.5f && Skin::pageOf (k) == processor.page.load();
        const float before = glow[k];
        glow[k] = f != lastFired[k] ? 1.0f : glow[k] * 0.8f;
        lastFired[k] = f;
        if (std::abs (glow[k] - before) > 0.02f || o != on[k])
        {
            on[k] = o;
            const auto c = Skin::sections()[(size_t) Skin::stripSection (k)].lampCentre();
            repaint (juce::Rectangle<float> (22.0f, 22.0f).withCentre (c).toNearestInt());
        }
    }
}

void StripLamps::paint (juce::Graphics& g)
{
    for (int k = 0; k < Params::numShadows; ++k)
    {
        const auto c = Skin::sections()[(size_t) Skin::stripSection (k)].lampCentre();
        if (! g.clipRegionIntersects (juce::Rectangle<float> (22.0f, 22.0f).withCentre (c).toNearestInt())) continue;
        Skin::drawLamp (g, c, 4.0f, on[k] && glow[k] > 0.15f, Skin::Col::lampAmber);
    }
}

//==============================================================================
FrontPanel::FrontPanel (WispProcessor& p)
    : processor (p), display (p),
      page1 (Skin::pageKeys[0], "OSC 1-4", [this] { showPage (0); }),
      page2 (Skin::pageKeys[1], "OSC 5-8", [this] { showPage (1); }),
      viewAll (Skin::viewKeys[0], "OSC", [this] { showView (0); }),
      viewClock (Skin::viewKeys[1], "CLOCK", [this] { showView (1); }),
      lamps (p)
{
    loadArtOnce();
    Skin::setSignature (juce::ImageCache::getFromMemory (BinaryData::signature_png, BinaryData::signature_pngSize));
    setLookAndFeel (&lnf);
    setSize ((int) Skin::W, (int) Skin::H);
    setOpaque (true);

    const auto& all = Skin::sections();
    for (size_t si = 0; si < all.size(); ++si)
        for (const auto& ctl : all[si].controls)
        {
            const auto id = Params::id (ctl.param);
            widgetSection.push_back ((int) si);
            if (ctl.kind == Skin::Kind::Toggle)
            {
                auto t = std::make_unique<juce::ToggleButton>();
                buttonAttachments.push_back (std::make_unique<APVTS::ButtonAttachment> (processor.apvts, id, *t));
                t->setBounds (ctl.widget.toNearestInt());
                addAndMakeVisible (*t);
                widgets.push_back (std::move (t));
                continue;
            }
            std::unique_ptr<juce::Slider> s;
            if (ctl.kind == Skin::Kind::Selector)
            {
                auto sel = std::make_unique<SelectorSlider>();
                if (ctl.param >= Params::shadowBase && (ctl.param - Params::shadowBase) % Params::perShadow == Params::sFollow)
                {
                    const int k = (ctl.param - Params::shadowBase) / Params::perShadow;
                    sel->allowed = [this, k] (int choice) { return ! processor.wouldLoop (k, Params::followSource (k, choice)); };
                }
                s = std::move (sel);
            }
            else
            {
                s = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
                s->setPopupDisplayEnabled (true, true, this);
            }
            sliderAttachments.push_back (std::make_unique<APVTS::SliderAttachment> (processor.apvts, id, *s));
            if (auto* prm = processor.apvts.getParameter (id))
                s->setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
            s->setBounds (ctl.widget.toNearestInt());
            addAndMakeVisible (*s);
            widgets.push_back (std::move (s));
        }

    addAndMakeVisible (display);
    addAndMakeVisible (page1);
    addAndMakeVisible (page2);
    addAndMakeVisible (viewAll);
    addAndMakeVisible (viewClock);
    addAndMakeVisible (lamps);
    showPage (processor.page.load());
    showView (processor.display.load());
}

void FrontPanel::showView (int view)
{
    processor.display.store (juce::jlimit (0, 1, view));
    viewAll.setLit (view == 0);
    viewClock.setLit (view == 1);
    display.repaint();
}

void FrontPanel::showPage (int pg)
{
    page = juce::jlimit (0, 1, pg);
    processor.page.store (page);
    for (size_t i = 0; i < widgets.size(); ++i)
    {
        const int si = widgetSection[i];
        widgets[i]->setVisible (si >= Params::numShadows || Skin::pageOf (si) == page);
    }
    page1.setLit (page == 0);
    page2.setLit (page == 1);
    repaint();
}

FrontPanel::~FrontPanel()
{
    Skin::setSignature ({});
    setLookAndFeel (nullptr);
}

void FrontPanel::paint (juce::Graphics& g)
{
    // each page's panel is drawn once and kept
    const float ps = physicalScale (g);
    auto& img = background[page];
    auto& scale = backgroundScale[page];
    if (img.isNull() || ps > scale * 1.02f || ps < scale * 0.7f)
    {
        scale = juce::jlimit (0.5f, 4.0f, ps);
        img = juce::Image (juce::Image::ARGB, (int) (Skin::W * scale), (int) (Skin::H * scale), true);
        Skin::paintTextures (img, scale);
        juce::Graphics bg (img);
        bg.addTransform (juce::AffineTransform::scale (scale));
        Skin::drawBackground (bg, page);
    }
    g.setOpacity (1.0f);
    g.drawImage (img, juce::Rectangle<float> (0.0f, 0.0f, Skin::W, Skin::H));
    Skin::drawLamp (g, Skin::powerLamp, 6.0f, true, Skin::Col::lampRed);
}

void FrontPanel::tick()
{
    display.tick();
    lamps.tick();
}

//==============================================================================
WispEditor::WispEditor (WispProcessor& p)
    : AudioProcessorEditor (&p), panel (p)
{
    addAndMakeVisible (panel);
    setResizable (true, true);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) Skin::W / (double) Skin::H);
    setResizeLimits ((int) (Skin::W * 0.45f), (int) (Skin::H * 0.45f), (int) (Skin::W * 1.6f), (int) (Skin::H * 1.6f));
    setSize ((int) (Skin::W * 0.72f), (int) (Skin::H * 0.72f));
    startTimerHz (30);
}

WispEditor::~WispEditor()
{
    stopTimer();
}

void WispEditor::resized()
{
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / Skin::W));
}
