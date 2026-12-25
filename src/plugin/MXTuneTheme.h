#pragma once

#include <JuceHeader.h>

namespace mxtune_ui
{
namespace colours
{
inline const juce::Colour background { 0xff1a1f2e };
inline const juce::Colour surface { 0xff212736 };
inline const juce::Colour accidental { 0xff1e2333 };
inline const juce::Colour control { 0xff2a3147 };
inline const juce::Colour accent { 0xff00d4ff };
inline const juce::Colour accentDim { 0xff0099bb };
inline const juce::Colour note { 0xfff0a020 };
inline const juce::Colour input { 0xff5c7a9e };
inline const juce::Colour output { 0xff00e676 };
inline const juce::Colour text { 0xffe2e8f0 };
inline const juce::Colour muted { 0xff94a3b8 };
inline const juce::Colour border { 0x24ffffff };
}

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        setColour(juce::TextButton::buttonColourId, colours::control);
        setColour(juce::TextButton::buttonOnColourId, colours::accentDim);
        setColour(juce::TextButton::textColourOffId, colours::text);
        setColour(juce::TextButton::textColourOnId, colours::text);
        setColour(juce::ToggleButton::textColourId, colours::text);
        setColour(juce::Slider::trackColourId, colours::accentDim);
        setColour(juce::Slider::thumbColourId, colours::accent);
        setColour(juce::Slider::backgroundColourId, colours::control);
        setColour(juce::Slider::textBoxTextColourId, colours::text);
        setColour(juce::Slider::textBoxBackgroundColourId, colours::surface);
        setColour(juce::Slider::textBoxOutlineColourId, colours::border);
        setColour(juce::ComboBox::backgroundColourId, colours::control);
        setColour(juce::ComboBox::textColourId, colours::text);
        setColour(juce::ComboBox::outlineColourId, colours::border);
        setColour(juce::ComboBox::arrowColourId, colours::muted);
        setColour(juce::Label::textColourId, colours::text);
        setColour(juce::PopupMenu::backgroundColourId, colours::surface);
        setColour(juce::PopupMenu::textColourId, colours::text);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, colours::accentDim);
        setColour(juce::PopupMenu::highlightedTextColourId, colours::text);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& background, bool hover, bool down) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        auto fill = background.getAlpha() == 0 ? colours::control : background;
        if (button.getToggleState()) fill = colours::accentDim;
        if (hover || down) fill = fill.brighter(down ? 0.25f : 0.12f);
        if (!button.isEnabled()) fill = fill.withMultipliedAlpha(0.5f);
        g.setColour(fill);
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(colours::border);
        g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                          bool hover, bool down) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced(1.0f, 2.0f);
        auto fill = button.getToggleState() ? colours::accentDim : colours::control;
        if (hover || down) fill = fill.brighter(down ? 0.25f : 0.12f);
        if (!button.isEnabled()) fill = fill.withMultipliedAlpha(0.5f);
        g.setColour(fill);
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(colours::border);
        g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
        g.setColour(colours::text);
        g.setFont(juce::FontOptions(12.0f));
        g.drawFittedText(button.getButtonText(), button.getLocalBounds(),
                         juce::Justification::centred, 1);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float pos, float minPos, float maxPos,
                          juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearBar)
        {
            juce::LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, pos,
                                                  minPos, maxPos, style, slider);
            return;
        }
        auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                             static_cast<float>(width), static_cast<float>(height)).reduced(1.0f);
        g.setColour(colours::control);
        g.fillRoundedRectangle(bounds, 5.0f);
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(bounds.toNearestInt());
        auto fill = bounds;
        fill.setRight(juce::jlimit(bounds.getX(), bounds.getRight(), pos));
        g.setColour(colours::accentDim);
        g.fillRoundedRectangle(fill, 5.0f);
    }

    void drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width,
                       int height, bool vertical, int thumbStart, int thumbSize,
                       bool hover, bool down) override
    {
        g.setColour(colours::background);
        g.fillRect(x, y, width, height);
        if (thumbSize <= 0) return;
        auto thumb = vertical ? juce::Rectangle<int>(x + 5, thumbStart, width - 10, thumbSize)
                              : juce::Rectangle<int>(thumbStart, y + 5, thumbSize, height - 10);
        g.setColour(hover || down ? colours::accentDim : colours::control.brighter(0.25f));
        g.fillRoundedRectangle(thumb.toFloat(), 3.0f);
    }

    void drawGroupComponentOutline(juce::Graphics& g, int width, int height,
                                    const juce::String& text, const juce::Justification&,
                                    juce::GroupComponent&) override
    {
        g.setColour(colours::border);
        g.drawRoundedRectangle(juce::Rectangle<float>(0.5f, 0.5f, width - 1.0f, height - 1.0f), 6.0f, 1.0f);
        if (text.isNotEmpty())
        {
            g.setColour(colours::muted);
            g.setFont(juce::FontOptions(11.0f));
            g.drawText(text.toUpperCase(), 8, 2, width - 16, 16, juce::Justification::centredLeft);
        }
    }
};
}
