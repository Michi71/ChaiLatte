// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
#include "PluginEditor.h"

#include "FactorySamples.h"

#include "Theme.h"

#include <map>

#include <chai/dsp.h>
#include <chai/effects.h>
#include <chai/texture.h>

namespace {
const char* kPageNames[ChaiLatteEditor::kPages] = {"Texture", "Lines", "Section", "FX", "Arp / Seq"};

// A line of help on the free part of the graph column, per page.
const char* kPageHelp[ChaiLatteEditor::kPages] = {
    "TEXTURE is the string machine. Strings: Variation morphs Violin, Viola, Cello, Brass, Organ and Choir; "
    "Depth is the phaser. Wavetables: Variation is the wave, Depth the wave envelope (Mod Env). FM: Variation is "
    "the amount, Depth how much the Mod Env shapes it.",
    "LINES is a small analog-style synth to layer with the strings: Shape morphs four voicings, Select picks saw "
    "or pulse. Raise Lines Part Volume to hear it.",
    "SECTION plays sampled strings (VSCO 2 CE and MuseScore General) and a sampled choir (VocalSet). Expression lets the mod wheel swell the "
    "section; Ensemble sends it through the Texture's ensemble. Raise Section Part Volume to hear it.",
    "FX 1 is chorus, flanger, phaser, tremolo, drive or delay; FX 2 a reverb with shimmer. Each part's Send To "
    "picks FX 1 (then FX 2 in serial routing), FX 2 or Direct. MPE: each note has its own bend, pressure "
    "(level, and aftertouch for the Texture mods) and slide (CC 74, tone); kept across presets.",
    "",
};

juce::String wordmarkTail() { return "LATTE"; }
}  // namespace

// ---- look

const juce::Colour ChaiLook::kBack{chaiplug::theme::back};
const juce::Colour ChaiLook::kPanel{chaiplug::theme::panel};
const juce::Colour ChaiLook::kAccent{chaiplug::theme::accent};
const juce::Colour ChaiLook::kText{chaiplug::theme::text};
const juce::Colour ChaiLook::kDim{chaiplug::theme::dim};

ChaiLook::ChaiLook() {
    setColour(juce::Slider::textBoxTextColourId, kText);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, kBack);
    setColour(juce::Slider::trackColourId, kAccent);
    setColour(juce::Slider::backgroundColourId, kBack);
    setColour(juce::ComboBox::backgroundColourId, kBack);
    setColour(juce::ComboBox::textColourId, kText);
    setColour(juce::ComboBox::outlineColourId, kDim.withAlpha(0.4f));
    setColour(juce::ComboBox::arrowColourId, kAccent);
    setColour(juce::PopupMenu::backgroundColourId, kPanel);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, kAccent.withAlpha(0.35f));
    setColour(juce::TextButton::buttonColourId, kPanel);
    setColour(juce::TextButton::buttonOnColourId, kAccent);
    setColour(juce::TextButton::textColourOffId, kText);
    setColour(juce::TextButton::textColourOnId, kBack);
    setColour(juce::Label::textColourId, kText);
    setColour(juce::PopupMenu::textColourId, kText);
    setColour(juce::PopupMenu::headerTextColourId, kAccent);
    setColour(juce::TooltipWindow::backgroundColourId, kPanel);
    setColour(juce::TooltipWindow::textColourId, kText);
    setColour(juce::TooltipWindow::outlineColourId, kDim.withAlpha(0.6f));
    setColour(juce::AlertWindow::backgroundColourId, kPanel);
    setColour(juce::AlertWindow::textColourId, kText);
    setColour(juce::TextEditor::backgroundColourId, kBack);
    setColour(juce::TextEditor::textColourId, kText);
}

juce::Font ChaiLook::getLabelFont(juce::Label& l) {
    const auto f = l.getFont();
    return chaiplug::uiFont(f.getHeight(), f.isBold());
}
juce::Font ChaiLook::getComboBoxFont(juce::ComboBox& box) {
    return chaiplug::uiFont(juce::jmin(14.0f, static_cast<float>(box.getHeight()) * 0.8f));
}
juce::Font ChaiLook::getPopupMenuFont() { return chaiplug::uiFont(15.0f); }
juce::Component* ChaiLook::getParentComponentForMenuOptions(const juce::PopupMenu::Options& options) {
    if (auto* parent = options.getParentComponent()) return parent;
    auto* target = options.getTargetComponent();
    if (auto* editor = dynamic_cast<juce::AudioProcessorEditor*>(target)) return editor;
    return target != nullptr ? target->findParentComponentOfClass<juce::AudioProcessorEditor>() : nullptr;
}
juce::PopupMenu::Options ChaiLook::getOptionsForComboBoxPopupMenu(juce::ComboBox& box, juce::Label& label) {
    return juce::LookAndFeel_V4::getOptionsForComboBoxPopupMenu(box, label).withMaximumNumColumns(0);  // 0: up to 7
}
juce::Font ChaiLook::getTextButtonFont(juce::TextButton&, int buttonHeight) {
    return chaiplug::uiFont(juce::jmin(15.0f, static_cast<float>(buttonHeight) * 0.6f));
}

void ChaiLook::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                                 juce::Slider& s) {
    const auto b = juce::Rectangle<int>(x, y, w, h).toFloat().reduced(4.0f);
    const float r = std::min(b.getWidth(), b.getHeight()) / 2.0f;
    const auto c = b.getCentre();
    const float angle = start + pos * (end - start);
    // a milky-brown cap on a dark ring
    juce::Path track;
    track.addCentredArc(c.x, c.y, r - 2, r - 2, 0.0f, start, end, true);
    g.setColour(kBack);
    g.strokePath(track, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const bool bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
    const float from = bipolar ? start + static_cast<float>(-s.getMinimum() / (s.getMaximum() - s.getMinimum())) * (end - start) : start;
    juce::Path value;
    value.addCentredArc(c.x, c.y, r - 2, r - 2, 0.0f, std::min(from, angle), std::max(from, angle), true);
    g.setColour(kAccent.withMultipliedAlpha(s.isEnabled() ? 1.0f : 0.4f));
    g.strokePath(value, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float cap = r - 7.0f;
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff5b493c), c.x, c.y - cap, juce::Colour(0xff2a201a), c.x, c.y + cap, false));
    g.fillEllipse(c.x - cap, c.y - cap, cap * 2, cap * 2);
    g.setColour(kText);
    const juce::Point<float> tip(c.x + (cap - 2) * std::sin(angle), c.y - (cap - 2) * std::cos(angle));
    g.drawLine(c.x + (cap * 0.3f) * std::sin(angle), c.y - (cap * 0.3f) * std::cos(angle), tip.x, tip.y, 2.0f);
}

void ChaiLook::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down) {
    if (!b.getProperties().contains("led")) {
        LookAndFeel_V4::drawButtonBackground(g, b, base, over, down);
        return;
    }
    auto r = b.getLocalBounds().toFloat().reduced(1.0f);
    const auto key = juce::Colour(0xff3b2f27);
    g.setGradientFill(juce::ColourGradient(key.brighter(down ? 0.0f : 0.15f), r.getX(), r.getY(),
                                           key.darker(down ? 0.1f : 0.35f), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle(r, 4.0f);
    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.drawRoundedRectangle(r, 4.0f, 1.0f);
    if (over) {
        g.setColour(juce::Colours::white.withAlpha(0.05f));
        g.fillRoundedRectangle(r, 4.0f);
    }
    const bool on = b.getToggleState();
    const juce::Rectangle<float> led(r.getX() + 8.0f, r.getCentreY() - 3.5f, 7.0f, 7.0f);
    if (on) {
        g.setColour(kAccent.withAlpha(0.35f));
        g.fillEllipse(led.expanded(3.0f));
    }
    g.setColour(on ? kAccent : juce::Colour(chaiplug::theme::ledOff));
    g.fillEllipse(led);
}

void ChaiLook::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool over, bool down) {
    if (!b.getProperties().contains("led")) {
        LookAndFeel_V4::drawButtonText(g, b, over, down);
        return;
    }
    g.setColour(b.getToggleState() ? kText : kText.withAlpha(0.75f));
    g.setFont(chaiplug::uiFont(11.0f, true));
    g.drawText(b.getButtonText().toUpperCase(), b.getLocalBounds().withTrimmedLeft(20), juce::Justification::centred);
}

void ChaiLook::drawCallOutBoxBackground(juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&) {
    g.setColour(kPanel);
    g.fillPath(path);
    g.setColour(kDim.withAlpha(0.6f));
    g.strokePath(path, juce::PathStrokeType(1.0f));
}

// ---- about

namespace {
class AboutPanel final : public juce::Component {
public:
    AboutPanel() {
        const std::pair<const char*, const char*> links[] = {
            {"VSCO 2 CE", "https://versilian-studios.com/vsco-community/"},
            {"MuseScore General", "https://musescore.org/en/handbook/3/soundfonts-and-sfz-files"},
            {"epic-choir", "https://github.com/thepok/epic-choir"},
            {"VocalSet", "https://doi.org/10.5281/zenodo.1442513"},
            {"JUCE", "https://juce.com"},
        };
        for (const auto& [text, url] : links) {
            auto b = std::make_unique<juce::HyperlinkButton>(text, juce::URL(url));
            b->setFont(chaiplug::uiFont(12.0f), false);
            b->setColour(juce::HyperlinkButton::textColourId, ChaiLook::kAccent);
            addAndMakeVisible(*b);
            links_.push_back(std::move(b));
        }
        setSize(440, 430);
    }

    void paint(juce::Graphics& g) override {
        g.setColour(ChaiLook::kText);
        g.setFont(chaiplug::uiFont(26.0f, true));
        g.drawText("CHAI " + wordmarkTail(), 24, 16, 300, 32, juce::Justification::centredLeft);
        g.setColour(ChaiLook::kDim);
        g.setFont(chaiplug::uiFont(10.0f, true));
        g.drawText(juce::String(juce::CharPointer_UTF8("STRING MACHINE  \xc2\xb7  v")) + VERSION, 25, 48, 390, 14,
                   juce::Justification::centredLeft);
        paragraph(g, "A string machine with wavetables and FM, a small analog-style synth and sampled orchestral "
                     "strings, layered or split, with two effects and an arpeggiator / step sequencer.",
                  70, 34);
        heading(g, "LICENCE", 114);
        paragraph(g, juce::String(juce::CharPointer_UTF8(
                         "AGPL-3.0-or-later. \xc2\xa9 2026 Michi71. An independent project, not affiliated with or "
                         "endorsed by Waldorf Music.")),
                  130, 34);
        heading(g, "CREDITS", 172);
        paragraph(g, "Strings: VSCO 2 Community Edition by Versilian Studios / Sam Gossner (CC0 1.0). GM strings: "
                     "MuseScore_General.sf2 (MIT), FluidR3 by Frank Wen, adaptation by S. Christian Collins.",
                  188, 50);
        paragraph(g, "Choir: samples derived from VocalSet (Wilkins, Seetharaman, Wahl, Pardo 2018), CC BY 4.0, via "
                     "epic-choir by thepok (CC BY 4.0); mixed, looped and levelled for Chai Latte.",
                  238, 50);
        paragraph(g, "Built with JUCE (AGPLv3), clap-juce-extensions and the CLAP SDK (MIT), the VST3 SDK (MIT) and "
                     "the Pamplejuce CMake helpers (MIT). Fonts: Roboto Condensed (Apache 2.0), Roboto Mono (OFL 1.1).",
                  290, 50);
        heading(g, "MIDI LEARN", 346);
        paragraph(g, "Right click a knob or a choice box, choose MIDI learn and move a controller.", 362, 18);
    }

    void resized() override {
        int x = 24;
        for (auto& b : links_) {
            b->setSize(10, 22);
            b->changeWidthToFitText();
            b->setTopLeftPosition(x, getHeight() - 32);
            x += b->getWidth() + 16;
        }
    }

private:
    void heading(juce::Graphics& g, const juce::String& t, int y) {
        g.setColour(ChaiLook::kAccent);
        g.setFont(chaiplug::uiFont(10.0f, true));
        g.drawText(t, 24, y, 200, 12, juce::Justification::centredLeft);
    }
    void paragraph(juce::Graphics& g, const juce::String& t, int y, int h) {
        g.setColour(ChaiLook::kText);
        g.setFont(chaiplug::uiFont(12.0f));
        g.drawFittedText(t, juce::Rectangle<int>(24, y, getWidth() - 48, h), juce::Justification::topLeft, 4, 1.0f);
    }

    std::vector<std::unique_ptr<juce::HyperlinkButton>> links_;
};
}  // namespace

// ---- editor

std::vector<juce::StringArray> ChaiLatteEditor::rowsOf(Page p) {
    switch (p) {
        case Page::Texture:
            return {{"Texture", "Ensemble"}, {"Texture Mods"}, {"Texture Filter"}, {"Texture Env", "Mod Env"}, {"Texture Part"}};
        case Page::Lines: return {{"Lines"}, {"Lines Env", "Lines Voice"}, {"Lines Part"}};
        case Page::Section: return {{"Section"}, {"Section Play"}, {"Section Part"}};
        case Page::Fx: return {{"FX 1"}, {"FX 2"}, {"MPE"}};
        case Page::Arp: return {{"Arp"}};
    }
    return {};
}

void RangeKeyboard::drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                  juce::Colour lineColour, juce::Colour textColour) {
    if (!playable(note)) {
        // a key that plays nothing: grey, its outline and name kept
        g.setColour(juce::Colour(0xff8f877c));
        g.fillRect(area);
        MidiKeyboardComponent::drawWhiteNote(note, g, area, isDown, isOver, lineColour, textColour.withAlpha(0.6f));
        return;
    }
    MidiKeyboardComponent::drawWhiteNote(note, g, area, isDown, isOver, lineColour, textColour);
}

void RangeKeyboard::drawBlackNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                  juce::Colour noteFillColour) {
    MidiKeyboardComponent::drawBlackNote(note, g, area, isDown, isOver,
                                         playable(note) ? noteFillColour : juce::Colour(0xff4a4540));
}

ChaiLatteEditor::ChaiLatteEditor(ChaiLatteProcessor& p)
    : AudioProcessorEditor(p),
      proc_(p),
      volumeAttachment_(p.parameters(), "volume", volume_),
      keyboard_(p.keyboardState(), juce::MidiKeyboardComponent::horizontalKeyboard),
      reader_(p.parameters()) {
    setLookAndFeel(&look_);
    plate_.onPaint = [this](juce::Graphics& g) { paintPlate(g); };
    addAndMakeVisible(plate_);

    lcd_.setTooltip("Choose a preset from the list");
    lcd_.onClick = [this] { showPresetMenu(); };
    plate_.addAndMakeVisible(lcd_);
    prev_.setTooltip("Previous preset");
    next_.setTooltip("Next preset");
    init_.setTooltip("All parameters back to their defaults");
    save_.setTooltip("Save the current sound as a user preset");
    prev_.onClick = [this] { stepPreset(-1); };
    next_.onClick = [this] { stepPreset(1); };
    init_.onClick = [this] { proc_.resetToInit(); };
    save_.onClick = [this] { askSave(); };
    for (auto* b : {&prev_, &next_, &init_, &save_}) plate_.addAndMakeVisible(b);
    for (auto* b : {&init_, &save_}) b->getProperties().set("led", true);

    for (int i = 0; i < kPages; ++i) {
        auto& b = pageButtons_[static_cast<std::size_t>(i)];
        b.setButtonText(kPageNames[i]);
        b.getProperties().set("led", true);
        b.setRadioGroupId(1);
        b.setClickingTogglesState(false);
        b.onClick = [this, i] { showPage(static_cast<Page>(i)); };
        plate_.addAndMakeVisible(b);
    }

    about_.setTooltip(juce::String(juce::CharPointer_UTF8("About Chai Latte")));
    about_.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    about_.onClick = [this] { showAbout(); };
    plate_.addAndMakeVisible(about_);

    volume_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    volume_.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 44, 15);
    volume_.setTooltip("Volume: double click to reset, right click for MIDI learn");
    volume_.onContext = [this] { showMidiMenu("volume", volume_); };
    plate_.addAndMakeVisible(volume_);

    for (const auto& s : chaiplug::paramSpecs()) {
        if (s.group == "Steps" || s.group == "Master") continue;  // the step grid and the volume knob
        Control c;
        c.id = s.id;
        c.group = s.group;
        c.wide = s.wide;
        c.label = std::make_unique<juce::Label>(juce::String(), s.name);
        c.label->setJustificationType(juce::Justification::centred);
        c.label->setFont(chaiplug::uiFont(11.0f));
        c.label->setColour(juce::Label::textColourId, ChaiLook::kDim);
        plate_.addChildComponent(*c.label);
        if (s.kind == chaiplug::ParamSpec::Kind::Choice) {
            auto choice = std::make_unique<chaiplug::Choice>();
            choice->onContext = [this, id = s.id, target = choice.get()] { showMidiMenu(id, *target); };
            choice->setTooltip(s.group + " " + s.name + ": right click for MIDI learn");
            choice->addItemList(s.choices, 1);
            c.combo = std::move(choice);
            plate_.addChildComponent(*c.combo);
            c.cAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.parameters(), s.id, *c.combo);
        } else {
            auto knob = std::make_unique<chaiplug::Knob>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
            knob->onContext = [this, id = s.id, target = knob.get()] { showMidiMenu(id, *target); };
            knob->setTooltip(s.group + " " + s.name + ": double click to reset, right click for MIDI learn");
            c.slider = std::move(knob);
            c.slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 44, 15);
            plate_.addChildComponent(*c.slider);
            c.sAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.parameters(), s.id, *c.slider);
        }
        controls_.push_back(std::move(c));
    }

    envGraph_.setInterceptsMouseClicks(false, false);
    plate_.addChildComponent(envGraph_);
    plate_.addChildComponent(steps_);
    // the steps write to their parameters, as knobs do
    const auto stepParam = [this](int step, chaiplug::StepGrid::Param which) -> juce::RangedAudioParameter* {
        if (step < 0 || step >= chai::ArpParams::kSteps) return nullptr;
        static constexpr const char* kSuffix[] = {"_on", "_tr", "_tie", "_vel"};
        return proc_.parameters().getParameter("seq" + juce::String(step + 1) + kSuffix[static_cast<int>(which)]);
    };
    steps_.onEdit = [stepParam](int step, chaiplug::StepGrid::Param which, float value) {
        if (auto* par = stepParam(step, which)) {
            const float to = par->convertTo0to1(value);
            if (!juce::exactlyEqual(par->getValue(), to)) par->setValueNotifyingHost(to);
        }
    };
    steps_.onGesture = [stepParam](int step, chaiplug::StepGrid::Param which, bool begin) {
        if (auto* par = stepParam(step, which)) begin ? par->beginChangeGesture() : par->endChangeGesture();
    };

    pitchWheel_.onChange = [this](double v) {
        proc_.addUiMidi(juce::MidiMessage::pitchWheel(1, juce::jlimit(0, 16383, juce::roundToInt(v * 16383.0))));
    };
    modWheel_.onChange = [this](double v) {
        proc_.addUiMidi(juce::MidiMessage::controllerEvent(1, 1, juce::roundToInt(v * 127.0)));
    };
    plate_.addAndMakeVisible(pitchWheel_);
    plate_.addAndMakeVisible(modWheel_);
    keyboard_.setOctaveForMiddleC(4);  // MIDI 60 is C4 (scientific pitch)
    keyboard_.setAvailableRange(24, 108);
    keyboard_.setLowestVisibleKey(36);
    keyboard_.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, ChaiLook::kAccent.withAlpha(0.7f));
    keyboard_.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, ChaiLook::kAccent.withAlpha(0.25f));
    keyboard_.setColour(juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour(0xfff3ead9));
    plate_.addAndMakeVisible(keyboard_);

    showPage(Page::Texture);
    setResizable(true, true);
    getConstrainer()->setFixedAspectRatio(static_cast<double>(kDesignWidth) / kDesignHeight);
    setResizeLimits(kMinWidth, kMinWidth * kDesignHeight / kDesignWidth, kMaxWidth, kMaxWidth * kDesignHeight / kDesignWidth);
    const int w = p.editorWidth() > 0 ? juce::jlimit(kMinWidth, kMaxWidth, p.editorWidth()) : kDesignWidth;
    setSize(w, w * kDesignHeight / kDesignWidth);
    sized_ = true;
    startTimerHz(30);
}

ChaiLatteEditor::~ChaiLatteEditor() {
    stopTimer();
    if (aboutBox_ != nullptr) aboutBox_->dismiss();
    setLookAndFeel(nullptr);
}

ChaiLatteEditor::Control* ChaiLatteEditor::control(const juce::String& id) {
    for (auto& c : controls_)
        if (c.id == id) return &c;
    return nullptr;
}

void ChaiLatteEditor::showAbout() {
    if (aboutBox_ != nullptr) return;
    aboutBox_ = &juce::CallOutBox::launchAsynchronously(std::make_unique<AboutPanel>(),
                                                        getLocalArea(&about_, about_.getLocalBounds()), this);
}

void ChaiLatteEditor::showMidiMenu(const juce::String& id, juce::Component& target) {
    auto* param = proc_.parameters().getParameter(id);
    if (param == nullptr) return;
    auto& learn = proc_.midiLearn();
    const int cc = learn.controllerOf(id);
    const bool armed = learn.learning() == id;
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look_);
    menu.addSectionHeader(param->getName(64) + (cc >= 0 ? "  (CC " + juce::String(cc) + ")" : juce::String()));
    menu.addItem(1, armed ? "Cancel MIDI learn" : "MIDI learn");
    menu.addItem(2, cc >= 0 ? "Remove CC " + juce::String(cc) : juce::String("Remove controller"), cc >= 0);
    menu.addSeparator();
    menu.addItem(3, "Remove all controllers", learn.any());
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target),
                       [safe = juce::Component::SafePointer<ChaiLatteEditor>(this), id, armed](int result) {
                           if (safe == nullptr) return;
                           auto& l = safe->proc_.midiLearn();
                           if (result == 1) l.learn(armed ? juce::String() : id);
                           else if (result == 2) l.clear(id);
                           else if (result == 3) l.clearAll();
                           safe->updateLcd();
                       });
}

bool ChaiLatteEditor::showsParameter(const juce::String& id) const {
    for (const auto& c : controls_)
        if (c.id == id)
            for (const auto& row : rowsOf(page_))
                if (row.contains(c.group)) return true;
    return false;
}

juce::Rectangle<int> ChaiLatteEditor::parameterBounds(const juce::String& id) {
    const auto area = [this](juce::Component& c) { return getLocalArea(&c, c.getLocalBounds()); };
    if (id == "graph:Envelope") return envGraph_.isVisible() ? area(envGraph_) : juce::Rectangle<int>{};
    if (id == "graph:Steps") return steps_.isVisible() ? area(steps_) : juce::Rectangle<int>{};
    if (id == "graph:Keyboard") return area(keyboard_);
    auto* c = control(id);
    if (c == nullptr || !showsParameter(id)) return {};
    auto r = area(*c->label);
    if (c->slider) r = r.getUnion(area(*c->slider));
    if (c->combo) r = r.getUnion(area(*c->combo));
    return r;
}

void ChaiLatteEditor::showPage(Page p) {
    page_ = p;
    pageButtons_[static_cast<std::size_t>(p)].setToggleState(true, juce::dontSendNotification);
    const auto rows = rowsOf(p);
    for (auto& c : controls_) {
        bool vis = false;
        for (const auto& row : rows) vis = vis || row.contains(c.group);
        c.label->setVisible(vis);
        if (c.slider) c.slider->setVisible(vis);
        if (c.combo) c.combo->setVisible(vis);
    }
    envGraph_.setVisible(p == Page::Texture || p == Page::Lines || p == Page::Section);
    steps_.setVisible(p == Page::Arp);
    updateGraphs();
    layout();
    repaint();
}

void ChaiLatteEditor::paint(juce::Graphics& g) { g.fillAll(ChaiLook::kBack); }

void ChaiLatteEditor::resized() {
    if (sized_) proc_.setEditorWidth(getWidth());
    const float scale = juce::jmin(static_cast<float>(getWidth()) / static_cast<float>(kDesignWidth),
                                   static_cast<float>(getHeight()) / static_cast<float>(kDesignHeight));
    plate_.setTransform(juce::AffineTransform::scale(scale).translated(
        (static_cast<float>(getWidth()) - static_cast<float>(kDesignWidth) * scale) * 0.5f,
        (static_cast<float>(getHeight()) - static_cast<float>(kDesignHeight) * scale) * 0.5f));
    plate_.setBounds(0, 0, kDesignWidth, kDesignHeight);
    layout();
}

namespace {
constexpr int kRowsLeft = 8;
}

void ChaiLatteEditor::layout() {
    // header
    lcd_.setBounds(262, 12, 340, 90);
    prev_.setBounds(614, 14, 34, 26);
    next_.setBounds(652, 14, 34, 26);
    init_.setBounds(694, 14, 76, 26);
    save_.setBounds(774, 14, 76, 26);
    for (int i = 0; i < kPages; ++i)
        pageButtons_[static_cast<std::size_t>(i)].setBounds(614 + i * 84, 62, 80, 30);
    volume_.setBounds(kDesignWidth - 84, 8, 70, 80);
    about_.setBounds(12, 14, 240, 60);

    // the rows of controls
    const auto rows = rowsOf(page_);
    for (std::size_t ri = 0; ri < rows.size(); ++ri) {
        const int y = kHeader + 8 + static_cast<int>(ri) * kRow;
        int x = kRowsLeft + kGroupLabel;
        for (int gi = 0; gi < rows[ri].size(); ++gi) {
            if (gi > 0) x += kGap;
            for (auto& c : controls_) {
                if (c.group != rows[ri][gi]) continue;
                const int w = c.wide ? 2 * kCell : kCell;
                c.label->setBounds(x, y + 4, w, 14);
                if (c.slider) c.slider->setBounds(x + (w - kCell) / 2 + 4, y + 18, kCell - 8, 58);
                if (c.combo) c.combo->setBounds(x + 4, y + 32, w - 8, 24);
                x += w;
            }
        }
    }
    const int graphX = kRowsLeft + kGroupLabel + 10 * kCell + 2 * kGap + 16;
    envGraph_.setBounds(graphX, kHeader + 8, kGraph, 3 * kRow - 6);
    steps_.setBounds(kRowsLeft, kHeader + 8 + kRow, kDesignWidth - 2 * kRowsLeft, (kRows - 1) * kRow - 6);
    const int keysY = kHeader + kRows * kRow + 8;
    pitchWheel_.setBounds(kRowsLeft, keysY, kWheels / 2 - 2, kKeys);
    modWheel_.setBounds(kRowsLeft + kWheels / 2 + 2, keysY, kWheels / 2 - 2, kKeys);
    keyboard_.setBounds(kRowsLeft + kWheels + 8, keysY, kDesignWidth - 2 * kRowsLeft - kWheels - 8, kKeys);
    keyboard_.setKeyWidth(static_cast<float>(keyboard_.getWidth()) / 35.0f);  // five octaves of white keys
}

void ChaiLatteEditor::paintPlate(juce::Graphics& g) {
    g.fillAll(ChaiLook::kBack);
    // header plate: dark roast wood-brown with a fine grain
    const auto plate = juce::Rectangle<float>(0, 0, static_cast<float>(kDesignWidth), kHeader - 4.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(chaiplug::theme::plateTop), 0, 0, juce::Colour(chaiplug::theme::plateBottom), 0,
                                           plate.getBottom(), false));
    g.fillRect(plate);
    juce::Random grain(71);
    for (int y = 0; y < static_cast<int>(plate.getBottom()); y += 2) {
        g.setColour(juce::Colours::white.withAlpha(0.01f + 0.015f * grain.nextFloat()));
        g.drawHorizontalLine(y, 0, plate.getRight());
    }
    g.setColour(ChaiLook::kAccent);
    g.fillRect(0.0f, plate.getBottom() - 3.0f, plate.getWidth(), 3.0f);
    // wordmark
    g.setFont(chaiplug::uiFont(30.0f, true));
    g.setColour(ChaiLook::kText);
    g.drawText("CHAI", 16, 14, 100, 34, juce::Justification::centredLeft);
    const int gap = juce::roundToInt(juce::GlyphArrangement::getStringWidth(chaiplug::uiFont(30.0f, true), "CHAI")) + 8;
    g.setColour(ChaiLook::kAccent);
    g.drawText(wordmarkTail(), 16 + gap, 14, 140, 34, juce::Justification::centredLeft);
    g.setFont(chaiplug::uiFont(9.5f, true));
    g.setColour(ChaiLook::kDim);
    g.drawText(juce::String(juce::CharPointer_UTF8("STRING MACHINE  \xc2\xb7  TEXTURE  LINES  SECTION")), 17, 46, 240, 14, juce::Justification::centredLeft);
    g.drawText("v" VERSION, 17, 60, 100, 12, juce::Justification::centredLeft);
    g.drawText("VOLUME", kDesignWidth - 84, 90, 70, 12, juce::Justification::centred);

    // row panels with their group names
    const auto rows = rowsOf(page_);
    const int rowsWidth = kGroupLabel + 10 * kCell + 2 * kGap + 8;
    for (std::size_t ri = 0; ri < rows.size(); ++ri) {
        const int y = kHeader + 8 + static_cast<int>(ri) * kRow;
        chaiplug::drawPanel(g, juce::Rectangle<float>(kRowsLeft, static_cast<float>(y), static_cast<float>(rowsWidth), kRow - 6.0f), ChaiLook::kPanel);
        g.setFont(chaiplug::uiFont(12.0f, true));
        for (int gi = 0; gi < rows[ri].size(); ++gi) {
            g.setColour(gi == 0 ? ChaiLook::kAccent : ChaiLook::kAccent.withAlpha(0.7f));
            g.drawText(rows[ri][gi].toUpperCase(), kRowsLeft + 12, y + 10 + gi * 18, kGroupLabel - 14, 16,
                       juce::Justification::centredLeft);
        }
        // dividers between the groups of a row
        int x = kRowsLeft + kGroupLabel;
        for (int gi = 0; gi < rows[ri].size(); ++gi) {
            if (gi > 0) {
                g.setColour(juce::Colours::black.withAlpha(0.35f));
                g.fillRect(static_cast<float>(x) + kGap / 2.0f - 1.0f, static_cast<float>(y) + 8.0f, 2.0f, kRow - 22.0f);
                x += kGap;
            }
            for (const auto& c : controls_)
                if (c.group == rows[ri][gi]) x += c.wide ? 2 * kCell : kCell;
        }
    }

    // the graph column: help text under the graph, the signal flow on the FX page
    const int graphX = kRowsLeft + kGroupLabel + 10 * kCell + 2 * kGap + 16;
    if (page_ != Page::Arp) {
        const int top = page_ == Page::Fx ? kHeader + 8 : kHeader + 8 + 3 * kRow;
        const int h = page_ == Page::Fx ? kRows * kRow - 6 : 2 * kRow - 6;
        const auto box = juce::Rectangle<float>(static_cast<float>(graphX), static_cast<float>(top), kGraph, static_cast<float>(h));
        chaiplug::drawPanel(g, box, ChaiLook::kPanel.darker(0.2f));
        auto t = box.reduced(12.0f, 10.0f);
        if (page_ == Page::Fx) {
            g.setColour(ChaiLook::kAccent);
            g.setFont(chaiplug::uiFont(11.0f, true));
            g.drawText("SIGNAL FLOW", t.removeFromTop(16.0f), juce::Justification::centredLeft);
            const bool parallel = proc_.value("fx_routing") > 0.5f;
            const char* lines[] = {"Texture  Lines  Section", "each part: Send To", parallel ? "FX 1 -> out,  FX 2 -> out" : "FX 1 -> FX 2 -> out",
                                   "Direct -> out", ""};
            g.setFont(chaiplug::monoFont(12.0f));
            g.setColour(ChaiLook::kText);
            for (const auto* l : lines) g.drawText(l, t.removeFromTop(20.0f), juce::Justification::centredLeft);
            t.removeFromTop(8.0f);
        }
        g.setColour(ChaiLook::kDim);
        g.setFont(chaiplug::uiFont(12.0f));
        g.drawFittedText(kPageHelp[static_cast<int>(page_)], t.toNearestInt(), juce::Justification::topLeft, 12, 1.0f);
    }
}

void ChaiLatteEditor::timerCallback() {
    updateKeyboard();
    updateGraphs();
    updateLabels();
    updateLcd();
    steps_.follow(proc_.arpStep());
    modWheel_.setShown(proc_.modWheel());
}

void ChaiLatteEditor::updateKeyboard() {
    const chai::Program prog = reader_.read();
    const chai::Library& lib = chaiplug::factorySamples();
    const chai::Instrument* inst = nullptr;
    if (!lib.empty())
        inst = lib[static_cast<std::size_t>(std::clamp(prog.section.instrument, 0, static_cast<int>(lib.size()) - 1))].get();
    keyboard_.setPlayable(chai::playableKeys(prog, inst));
}

void ChaiLatteEditor::updateLabels() {
    const int type = juce::roundToInt(proc_.value("tx_type"));
    const bool strings = chai::isStrings(type), wavetable = chai::isWavetable(type), fm = chai::isFm(type);
    const auto setLabel = [this](const juce::String& id, const juce::String& text) {
        if (auto* c = control(id); c && c->label->getText() != text) c->label->setText(text, juce::dontSendNotification);
    };
    setLabel("tx_variation", strings ? "Registration" : wavetable ? "Wave" : "FM Amount");
    setLabel("tx_depth", strings ? "Phaser" : wavetable ? "Wave Env" : "Mod Env");
    // what does not act on the type chosen is dimmed
    const auto dim = [this](const juce::String& id, bool active) {
        if (auto* c = control(id)) {
            const float a = active ? 1.0f : 0.4f;
            c->label->setAlpha(a);
            if (c->slider) c->slider->setAlpha(a);
            if (c->combo) c->combo->setAlpha(a);
        }
    };
    for (const auto* id : {"tx_cutoff", "tx_resonance", "tx_filter_env", "tx_cut_depth", "tx_cut_speed", "tx_cut_by", "tx_cut_wave"})
        dim(id, wavetable);
    for (const auto* id : {"tx_mod_attack", "tx_mod_decay", "tx_mod_sustain", "tx_mod_release"}) dim(id, !strings);
    dim("tx_feedback", fm);

    const auto fx = chai::fx1Labels(static_cast<chai::Fx1Type>(juce::jlimit(0, chai::kFx1Types - 1, juce::roundToInt(proc_.value("fx1_type")))));
    setLabel("fx1_amount", fx.amount);
    setLabel("fx1_control", fx.control);
    setLabel("fx1_amount2", fx.amount2);
    setLabel("fx1_control2", fx.control2);
}

void ChaiLatteEditor::updateGraphs() {
    const auto p = reader_.read();
    using Env = chaiplug::EnvGraph::Env;
    const auto secs = [](float k) { return chai::envSeconds(k); };
    switch (page_) {
        case Page::Texture: {
            const Env amp{secs(p.texture.attack), secs(p.texture.decay), p.texture.sustain, secs(p.texture.release), true};
            const Env mod{secs(p.texture.modAttack), secs(p.texture.modDecay), p.texture.modSustain, secs(p.texture.modRelease),
                          !chai::isStrings(p.texture.type)};
            envGraph_.set("Texture envelopes", amp, "Amp", mod, "Mod");
            break;
        }
        case Page::Lines: {
            const Env e{secs(p.lines.attack), secs(p.lines.decay), p.lines.sustain ? 1.0 : -1.0, secs(p.lines.decay), true};
            envGraph_.set("Lines envelope", e, p.lines.sustain ? "Sustain" : "Trigger");
            break;
        }
        case Page::Section: {
            const Env e{secs(p.section.attack), 0.0, 1.0, secs(p.section.release), true};
            envGraph_.set("Section envelope", e, "Amp");
            break;
        }
        case Page::Fx:
        case Page::Arp: break;
    }
    steps_.set(p.arp);
}

void ChaiLatteEditor::updateLcd() {
    // the parameter touched last, in the LCD's bottom line
    const auto& specs = chaiplug::paramSpecs();
    auto now = reader_.values();
    if (lastValues_.size() == now.size())
        for (std::size_t i = 0; i < now.size(); ++i)
            if (!juce::exactlyEqual(now[i], lastValues_[i])) {
                const auto& sp = specs[i];
                if (auto* par = proc_.parameters().getParameter(sp.id)) {
                    juce::String name = sp.name;
                    if (auto* c = control(sp.id)) name = c->label->getText();
                    lastTouched_ = sp.group.toUpperCase() + "  " + name + " = " + par->getCurrentValueAsText();
                }
            }
    const auto& bank = proc_.bank();
    const int i = proc_.presetIndex();
    juce::String top = "PRESET  ---", main = "Init";
    if (i >= 0) {
        const auto& pr = bank.presets()[static_cast<std::size_t>(i)];
        top = "PRESET  " + juce::String(i + 1).paddedLeft('0', 3) + "  " + pr.category.toUpperCase() + (pr.user ? "  (USER)" : "");
        main = pr.name;
        bool edited = false;
        const auto& all = chaiplug::paramSpecs();
        for (std::size_t k = 0; k < now.size() && k < pr.values.size() && !edited; ++k)
            edited = !all[k].global && std::abs(now[k] - pr.values[k]) > 1e-3f;
        if (edited) main += " *";
    }
    lastValues_ = std::move(now);
    juce::String bottom = lastTouched_.isEmpty() ? juce::String("Click here for the preset list") : lastTouched_;
    if (const auto id = proc_.midiLearn().learning(); id.isNotEmpty())
        if (auto* p = proc_.parameters().getParameter(id)) bottom = "MIDI LEARN: move a controller for " + p->getName(32);
    lcd_.setLines(top, main, bottom);
}

void ChaiLatteEditor::showPresetMenu() {
    const auto& bank = proc_.bank();
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look_);
    std::map<juce::String, juce::PopupMenu> cats;
    juce::StringArray order;
    const int current = proc_.presetIndex();
    for (int i = 0; i < static_cast<int>(bank.presets().size()); ++i) {
        const auto& pr = bank.presets()[static_cast<std::size_t>(i)];
        order.addIfNotAlreadyThere(pr.category);
        cats[pr.category].addItem(i + 1, juce::String(i + 1).paddedLeft('0', 3) + "  " + pr.name, true, i == current);
    }
    for (const auto& c : order) menu.addSubMenu(c, cats[c]);
    menu.addSeparator();
    menu.addItem(-2, "Open the user preset folder");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&lcd_), [this](int r) {
        if (r == -2) {
            proc_.userPresetFolder().createDirectory();
            proc_.userPresetFolder().startAsProcess();
        } else if (r > 0) {
            proc_.loadPreset(r - 1);
        }
    });
}

void ChaiLatteEditor::stepPreset(int delta) {
    const int n = static_cast<int>(proc_.bank().presets().size());
    if (n == 0) return;
    const int i = proc_.presetIndex();
    proc_.loadPreset(i < 0 ? (delta > 0 ? 0 : n - 1) : (i + delta + n) % n);
}

void ChaiLatteEditor::askSave() {
    auto* w = new juce::AlertWindow("Save Preset", "Saved to " + proc_.userPresetFolder().getFullPathName(),
                                    juce::MessageBoxIconType::NoIcon);
    const int i = proc_.presetIndex();
    w->addTextEditor("name", i >= 0 ? proc_.bank().presets()[static_cast<std::size_t>(i)].name : juce::String(), "Name:");
    w->addTextEditor("category", "User", "Category:");
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    // the dialog is its own window and can outlive the editor
    juce::Component::SafePointer<ChaiLatteEditor> self(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([self, w](int result) {
        if (self == nullptr || result != 1) return;
        auto cat = w->getTextEditorContents("category").trim();
        const auto err = self->proc_.savePreset(w->getTextEditorContents("name"), cat.isEmpty() ? juce::String("User") : cat);
        if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Save", err);
    }), true);
}
