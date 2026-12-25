#pragma once

#include "Widgets.h"

namespace Gui
{
    class LinkText final : public Widget
    {
    public:
        LinkText(juce::String visibleText, const juce::String& address);
        void paint(juce::Graphics& g) override;
        void mouseEnter(const juce::MouseEvent&) override { repaint(); }
        void mouseExit(const juce::MouseEvent&) override { repaint(); }
        void mouseUp(const juce::MouseEvent& e) override;

    private:
        juce::String text;
        juce::URL url;
    };

    // Covers the editor. A click outside the links closes it.
    class AboutPage final : public Widget
    {
    public:
        AboutPage();
        void paint(juce::Graphics& g) override;
        void resized() override;
        void mouseDown(const juce::MouseEvent&) override { setVisible(false); }

    private:
        LinkText site{"wheatbread.dev", "https://wheatbread.dev/"};
        LinkText github{"github.com/wheatBread1306", "https://github.com/wheatBread1306"};
        LinkText license{"View license", "https://www.gnu.org/licenses/agpl-3.0.html"};
    };
}
