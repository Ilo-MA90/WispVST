#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Skin.h"

//==============================================================================
class WispLookAndFeel : public juce::LookAndFeel_V4
{
public:
    WispLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    juce::Font getSliderPopupFont (juce::Slider&) override { return Skin::heavyFont (12.0f); }
    juce::Font getPopupMenuFont() override { return Skin::heavyFont (13.0f); }

private:
    std::map<int, juce::Image> knobCache;
};

// A selector knob with a backlit window. Drag to change, or click the window for a menu.
class SelectorSlider : public juce::Slider
{
public:
    SelectorSlider();
    void mouseDown (const juce::MouseEvent&) override;
    std::function<bool (int)> allowed;   // greys out choices in the menu (FOLLOWS: ones that would make a circle)
};

// the green screen: OSC (an oscilloscope lane per oscillator) or the phase clock
class DisplayPanel : public juce::Component
{
public:
    explicit DisplayPanel (WispProcessor&);
    void paint (juce::Graphics&) override;
    void tick();

private:
    WispProcessor& processor;
    Skin::ClockView clock;
    Skin::ScopeView scope;
    void readScope();
    juce::Image under[2], over;   // the tube's fixed layers, drawn once at the screen's resolution
    float layerScale = 0.0f;
    int layerLanes = 8;   // the scope's graticule has a row per oscillator that's on
    juce::uint32 lastFired[Params::numShadows] {}, lastYou = 0, lastStitch = 0;
};

// a key with a lamp beside it, lit when it's the one chosen (the page and view keys)
class LitKey : public juce::Component
{
public:
    LitKey (juce::Rectangle<float> key, juce::String label, std::function<void()> press);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { if (onPress) onPress(); }
    void setLit (bool s) { if (s != lit) { lit = s; repaint(); } }

private:
    juce::Rectangle<float> key;
    juce::String label;
    bool lit = false;
    std::function<void()> onPress;
};

// the little lamp on each oscillator's strip, lit as it plays
class StripLamps : public juce::Component
{
public:
    explicit StripLamps (WispProcessor&);
    void paint (juce::Graphics&) override;
    void tick();

private:
    WispProcessor& processor;
    float glow[Params::numShadows] {};
    bool on[Params::numShadows] {};
    juce::uint32 lastFired[Params::numShadows] {};
};

//==============================================================================
// The 1240 x 1124 front panel; the editor scales it to the window.
class FrontPanel : public juce::Component
{
public:
    explicit FrontPanel (WispProcessor&);
    ~FrontPanel() override;
    void paint (juce::Graphics&) override;
    void tick();

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    void showPage (int page);
    WispProcessor& processor;
    WispLookAndFeel lnf;
    std::vector<std::unique_ptr<juce::Component>> widgets;
    std::vector<int> widgetSection;   // which section each widget sits in
    std::vector<std::unique_ptr<APVTS::SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<APVTS::ButtonAttachment>> buttonAttachments;
    DisplayPanel display;
    LitKey page1, page2, viewAll, viewClock;
    void showView (int view);
    int page = 0;
    StripLamps lamps;
    juce::TooltipWindow tooltips { this, 400 };

    juce::Image background[2];
    float backgroundScale[2] {};
};

//==============================================================================
class WispEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit WispEditor (WispProcessor&);
    ~WispEditor() override;
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }

private:
    void timerCallback() override { panel.tick(); }
    FrontPanel panel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WispEditor)
};
