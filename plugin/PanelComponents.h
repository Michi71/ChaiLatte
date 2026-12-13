// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// Hardware-style panel parts of the editor, drawn in code (no bitmaps):
//  - Lcd: a cream backlit display (preset, last touched value);
//  - EnvGraph: the envelopes of the page shown;
//  - StepGrid: the 32 steps of the sequencer, edited with the mouse;
//  - Wheel: pitch (springs back) and modulation wheels that send MIDI.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

#include <chai/program.h>

namespace chaiplug {

// The panel's fonts, compiled in (assets/fonts): Roboto Condensed for
// captions and values, Roboto Mono for the LCD.
juce::Font uiFont(float height, bool bold = false);
juce::Font monoFont(float height);

// Everything of the editor sits on this plate, which the editor scales to
// its window; the editor paints it through onPaint.
class Faceplate final : public juce::Component {
public:
    std::function<void(juce::Graphics&)> onPaint;
    void paint(juce::Graphics& g) override {
        if (onPaint) onPaint(g);
    }
};

class Lcd final : public juce::Component, public juce::SettableTooltipClient {
public:
    void setLines(const juce::String& top, const juce::String& main, const juce::String& bottom);
    std::function<void()> onClick;

    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override {
        if (onClick) onClick();
    }

private:
    juce::String top_, main_, bottom_;
};

// Up to two envelopes drawn over each other, times in seconds. A decay
// without sustain (sustain < 0) is drawn as a trigger envelope.
class EnvGraph final : public juce::Component {
public:
    struct Env {
        double attack, decay, sustain, release;
        bool on;
    };
    void set(const juce::String& title, const Env& a, const juce::String& aName, const Env& b = Env{0, 0, 0, 0, false},
             const juce::String& bName = {});
    void paint(juce::Graphics&) override;

    // The corner points of an envelope in `area` for a total time span
    // (public for the tests): start, attack peak, decay end, release start, end.
    static std::array<juce::Point<float>, 5> points(const Env& e, juce::Rectangle<float> area, double span);

private:
    juce::String title_, aName_, bName_;
    Env a_{0, 0, 0, 0, false}, b_{0, 0, 0, 0, false};
};

// The sequencer's steps: a column per step, as high as its velocity, with
// its transpose written in it; off steps are hollow, ties join their
// neighbour. Click toggles a step on or off, drag up and down sets its
// velocity, shift-drag its transpose, alt-click its tie. Steps beyond the
// length are dimmed.
class StepGrid final : public juce::Component, public juce::SettableTooltipClient {
public:
    enum class Param { On, Transpose, Tie, Velocity };
    StepGrid();
    void set(const chai::ArpParams& a);
    void follow(int step);  // -1: none
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    std::function<void(int step, Param, float value)> onEdit;
    std::function<void(int step, Param, bool begin)> onGesture;

    // The step under x in `area` (public for the tests), -1 outside.
    static int stepAt(juce::Rectangle<float> area, float x);

private:
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced(6.0f, 6.0f).withTrimmedTop(14.0f); }

    chai::ArpParams p_;
    int held_ = -1, playing_ = -1;
    Param heldParam_ = Param::Velocity;
    bool dragged_ = false;
    float downVel_ = 1.0f;
    int downTr_ = 0;
};

class Wheel final : public juce::Component {
public:
    // springBack: returns to the centre on release (pitch wheel)
    explicit Wheel(bool springBack) : spring_(springBack), value_(springBack ? 0.5 : 0.0) {}
    std::function<void(double)> onChange;  // 0..1
    double value() const noexcept { return value_; }
    void setShown(double v);  // follows the MIDI input without sending

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void setValue(double v);
    bool spring_, dragging_ = false;
    double value_, dragStart_ = 0;
};

// A knob whose right click asks for the context menu (MIDI learn) instead of
// moving it.
class Knob final : public juce::Slider {
public:
    using juce::Slider::Slider;
    std::function<void()> onContext;

    void mouseDown(const juce::MouseEvent& e) override {
        context_ = e.mods.isPopupMenu();
        if (!context_) Slider::mouseDown(e);
        else if (onContext) onContext();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!context_) Slider::mouseDrag(e);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!context_) Slider::mouseUp(e);
    }

private:
    bool context_ = false;
};

// The same for a choice box: a right click does not open its list.
class Choice final : public juce::ComboBox {
public:
    std::function<void()> onContext;

    void mouseDown(const juce::MouseEvent& e) override {
        context_ = e.mods.isPopupMenu();
        if (!context_) ComboBox::mouseDown(e);
        else if (onContext) onContext();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!context_) ComboBox::mouseDrag(e);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!context_) ComboBox::mouseUp(e);
    }

private:
    bool context_ = false;
};

// An invisible button over something drawn by its parent (the wordmark).
class ClickArea final : public juce::Button {
public:
    ClickArea() : Button({}) {}
    void paintButton(juce::Graphics&, bool, bool) override {}
};

// Draws a bevelled hardware panel (used by the editor for its sections).
void drawPanel(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour base);

}  // namespace chaiplug
