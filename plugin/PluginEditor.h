// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// The panel: a header (LCD with the preset browser, page keys, volume),
// five pages (Texture, Lines, Section, FX, Arp) laid out from the parameter
// table, the envelope graph or the sequencer's steps, wheels and an
// on-screen keyboard.
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <chai/keymap.h>

#include "PanelComponents.h"
#include "PluginProcessor.h"

// The on-screen keyboard; keys that play nothing with the program (outside
// every part's key range, or where the Section's samples end) are greyed.
class RangeKeyboard final : public juce::MidiKeyboardComponent {
public:
    using juce::MidiKeyboardComponent::MidiKeyboardComponent;
    void setPlayable(const chai::KeyMap& keys) {
        if (keys == playable_) return;
        playable_ = keys;
        repaint();
    }
    bool playable(int note) const { return note >= 0 && note < 128 && playable_[static_cast<std::size_t>(note)]; }

protected:
    void drawWhiteNote(int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour lineColour, juce::Colour textColour) override;
    void drawBlackNote(int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour noteFillColour) override;

private:
    chai::KeyMap playable_ = [] {
        chai::KeyMap k;
        k.fill(true);
        return k;
    }();
};

class ChaiLook final : public juce::LookAndFeel_V4 {
public:
    ChaiLook();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end,
                          juce::Slider&) override;
    // buttons with the "led" property: a hardware key with an LED
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    juce::Font getLabelFont(juce::Label&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    // Menus open inside the editor, not as windows of their own: a host that
    // runs the plugin in another process shows such windows late or not at all.
    juce::Component* getParentComponentForMenuOptions(const juce::PopupMenu::Options&) override;
    // A long list is laid out in columns instead of scrolling: a scrolling menu
    // takes a click near its ends as a scroll, and a click right after it
    // scrolled can choose the item that was highlighted before.
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox&, juce::Label&) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    void drawCallOutBoxBackground(juce::CallOutBox&, juce::Graphics&, const juce::Path&, juce::Image&) override;
    static const juce::Colour kBack, kPanel, kAccent, kText, kDim;
};

class ChaiLatteEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit ChaiLatteEditor(ChaiLatteProcessor&);
    ~ChaiLatteEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    enum class Page { Texture, Lines, Section, Fx, Arp };
    static constexpr int kPages = 5;
    void showPage(Page p);  // public for the tests
    Page page() const noexcept { return page_; }
    // greys out the keys the program does not play (the timer calls it; public for the tests)
    void updateKeyboard();
    const RangeKeyboard* keyboard() const noexcept { return &keyboard_; }
    // Whether the control of this parameter is on the page shown now.
    bool showsParameter(const juce::String& id) const;
    // Where it is in the editor, empty when the page does not show it; besides
    // parameter IDs: "graph:Envelope", "graph:Steps" and "graph:Keyboard" (for the video)
    juce::Rectangle<int> parameterBounds(const juce::String& id);
    // what the timer does, at once: graphs, LCD, keys (for the video)
    void refreshNow() { timerCallback(); }
    // The rows of a page: each row one or more parameter groups.
    static std::vector<juce::StringArray> rowsOf(Page p);

    void showAbout();
    void showMidiMenu(const juce::String& id, juce::Component& target);

private:
    struct Control {
        juce::String id, group;
        bool wide = false;
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> cAtt;
    };

    void timerCallback() override;
    void paintPlate(juce::Graphics&);
    void layout();
    void updateLcd();
    void updateGraphs();
    void updateLabels();  // knob captions that depend on a type
    void showPresetMenu();
    void stepPreset(int delta);
    void askSave();
    Control* control(const juce::String& id);

    ChaiLatteProcessor& proc_;
    ChaiLook look_;
    chaiplug::Faceplate plate_;
    Page page_ = Page::Texture;

    std::array<juce::TextButton, kPages> pageButtons_;
    juce::TextButton prev_{"<"}, next_{">"}, init_{"Init"}, save_{"Save"};
    chaiplug::ClickArea about_;
    juce::Component::SafePointer<juce::CallOutBox> aboutBox_;
    chaiplug::Knob volume_;
    juce::AudioProcessorValueTreeState::SliderAttachment volumeAttachment_;

    std::vector<Control> controls_;
    RangeKeyboard keyboard_;
    chaiplug::Lcd lcd_;
    chaiplug::EnvGraph envGraph_;
    chaiplug::StepGrid steps_;
    chaiplug::Wheel pitchWheel_{true}, modWheel_{false};
    chaiplug::ProgramReader reader_;
    std::vector<float> lastValues_;
    juce::String lastTouched_;

    // the design grid everything is laid out on
    static constexpr int kHeader = 112, kRow = 84, kCell = 72, kGroupLabel = 96, kGap = 14, kKeys = 78,
                         kGraph = 250, kRows = 5, kWheels = 76;
    static constexpr int kDesignWidth = kGroupLabel + 10 * kCell + 2 * kGap + 16 + kGraph + 16,
                         kDesignHeight = kHeader + kRows * kRow + kKeys + 18, kMinWidth = 820, kMaxWidth = 2200;
    bool sized_ = false;
    juce::TooltipWindow tooltips_{this, 700};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChaiLatteEditor)
};
