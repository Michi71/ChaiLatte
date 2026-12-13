// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
#include "PanelComponents.h"

#include "Theme.h"

#include <FontData.h>

namespace chaiplug {

namespace {
const juce::Colour kLcdBack{theme::lcdBack}, kLcdInk{theme::lcdInk}, kLcdGlow{theme::lcdGlow};
const juce::Colour kGraphBack{0xff120e0c}, kGrid{0xff33281f};
const juce::Colour kTrace{theme::accent}, kTrace2{theme::accent2};
const juce::Colour kText{theme::text}, kDim{theme::dim};

// Function-local statics: built at first use, not in static-initialisation order.
juce::Typeface::Ptr embedded(const char* data, int size) {
    return juce::Typeface::createSystemTypefaceFor(data, static_cast<size_t>(size));
}
juce::Typeface::Ptr narrowFace(bool bold) {
    static const juce::Typeface::Ptr regular =
        embedded(FontData::RobotoCondensedRegular_ttf, FontData::RobotoCondensedRegular_ttfSize);
    static const juce::Typeface::Ptr heavy =
        embedded(FontData::RobotoCondensedBold_ttf, FontData::RobotoCondensedBold_ttfSize);
    return bold ? heavy : regular;
}
juce::Typeface::Ptr monoFace() {
    static const juce::Typeface::Ptr face =
        embedded(FontData::RobotoMonoRegular_ttf, FontData::RobotoMonoRegular_ttfSize);
    return face;
}

void graphFrame(juce::Graphics& g, juce::Rectangle<float> r) {
    g.setColour(kGraphBack);
    g.fillRoundedRectangle(r, 4.0f);
    g.setColour(kGrid);
    for (int i = 1; i < 4; ++i) {
        const float x = r.getX() + r.getWidth() * static_cast<float>(i) / 4.0f;
        g.drawVerticalLine(static_cast<int>(x), r.getY() + 2, r.getBottom() - 2);
    }
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(r, 4.0f, 1.0f);
}

void graphTitle(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title) {
    if (title.isEmpty()) return;
    g.setColour(kDim);
    g.setFont(uiFont(10.0f, true));
    g.drawText(title.toUpperCase(), r.reduced(8.0f, 4.0f).removeFromTop(12.0f), juce::Justification::left);
}
}  // namespace

juce::Font uiFont(float height, bool bold) {
    // Roboto Condensed is narrow: a little larger than the system sans it replaces
    return juce::Font(juce::FontOptions(narrowFace(bold)).withHeight(height * 1.12f));
}

juce::Font monoFont(float height) { return juce::Font(juce::FontOptions(monoFace()).withHeight(height)); }

void drawPanel(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour base) {
    g.setGradientFill(juce::ColourGradient(base.brighter(0.08f), r.getX(), r.getY(), base.darker(0.15f), r.getX(),
                                           r.getBottom(), false));
    g.fillRoundedRectangle(r, 6.0f);
    g.setColour(juce::Colours::white.withAlpha(0.06f));  // top highlight
    g.drawLine(r.getX() + 6, r.getY() + 1, r.getRight() - 6, r.getY() + 1, 1.0f);
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.drawRoundedRectangle(r, 6.0f, 1.0f);
}

// ---- LCD

void Lcd::setLines(const juce::String& top, const juce::String& main, const juce::String& bottom) {
    if (top == top_ && main == main_ && bottom == bottom_) return;
    top_ = top;
    main_ = main;
    bottom_ = bottom;
    repaint();
}

void Lcd::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff0e0a08));  // bezel
    g.fillRoundedRectangle(r, 6.0f);
    auto glass = r.reduced(5.0f);
    g.setGradientFill(juce::ColourGradient(kLcdGlow, glass.getCentreX(), glass.getY(), kLcdBack, glass.getCentreX(),
                                           glass.getBottom(), false));
    g.fillRoundedRectangle(glass, 3.0f);
    g.setColour(kLcdInk.withAlpha(0.05f));  // dot-matrix texture
    for (float y = glass.getY() + 1; y < glass.getBottom(); y += 3.0f)
        g.drawHorizontalLine(static_cast<int>(y), glass.getX() + 2, glass.getRight() - 2);
    auto t = glass.reduced(10.0f, 4.0f);
    g.setColour(kLcdInk);
    g.setFont(monoFont(12.0f));
    g.drawText(top_, t.removeFromTop(16), juce::Justification::centredLeft);
    g.setFont(monoFont(24.0f));
    g.drawFittedText(main_, t.removeFromTop(28).toNearestInt(), juce::Justification::centredLeft, 1);
    g.setFont(monoFont(12.0f));
    g.drawText(bottom_, t, juce::Justification::centredLeft);
}

// ---- envelopes

void EnvGraph::set(const juce::String& title, const Env& a, const juce::String& aName, const Env& b,
                   const juce::String& bName) {
    const auto same = [](const Env& x, const Env& y) {
        return x.on == y.on && juce::exactlyEqual(x.attack, y.attack) && juce::exactlyEqual(x.decay, y.decay) &&
               juce::exactlyEqual(x.sustain, y.sustain) && juce::exactlyEqual(x.release, y.release);
    };
    if (title == title_ && aName == aName_ && bName == bName_ && same(a, a_) && same(b, b_)) return;
    title_ = title;
    a_ = a;
    b_ = b;
    aName_ = aName;
    bName_ = bName;
    repaint();
}

// Times on a square-root axis, so that milliseconds and seconds both show;
// the sustain plateau has a fixed share.
std::array<juce::Point<float>, 5> EnvGraph::points(const Env& e, juce::Rectangle<float> a, double span) {
    const auto w = [&](double s) { return static_cast<float>(std::sqrt(std::max(0.0, s) / span)) * a.getWidth() * 0.3f; };
    const bool trigger = e.sustain < 0.0;
    const float sus = trigger ? 0.0f : static_cast<float>(std::clamp(e.sustain, 0.0, 1.0));
    const auto y = [&](float level) { return a.getBottom() - level * a.getHeight(); };
    juce::Point<float> p0{a.getX(), y(0.0f)};
    juce::Point<float> p1{p0.x + w(e.attack), y(1.0f)};
    juce::Point<float> p2{p1.x + w(e.decay), y(sus)};
    juce::Point<float> p3{trigger ? p2.x : p2.x + a.getWidth() * 0.12f, y(sus)};
    juce::Point<float> p4{trigger ? p3.x : p3.x + w(e.release), y(0.0f)};
    return {p0, p1, p2, p3, p4};
}

void EnvGraph::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat().reduced(1.0f);
    graphFrame(g, r);
    graphTitle(g, r, title_);
    const auto a = r.reduced(8.0f, 8.0f).withTrimmedTop(14.0f);
    const auto spanOf = [](const Env& e) { return e.attack + e.decay + (e.sustain < 0 ? 0.0 : e.release); };
    const double span = std::max({0.5, a_.on ? spanOf(a_) : 0.0, b_.on ? spanOf(b_) : 0.0});
    const auto draw = [&](const Env& e, juce::Colour c, const juce::String& name, int row) {
        if (!e.on) return;
        const auto p = points(e, a, span);
        juce::Path path;
        path.startNewSubPath(p[0]);
        for (std::size_t i = 1; i < p.size(); ++i) path.lineTo(p[i]);
        juce::Path fill(path);
        fill.lineTo(p[4].x, a.getBottom());
        fill.closeSubPath();
        g.setColour(c.withAlpha(0.12f));
        g.fillPath(fill);
        g.setColour(c);
        g.strokePath(path, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setFont(uiFont(10.0f));
        g.drawText(name, r.reduced(8.0f, 4.0f).withTrimmedTop(static_cast<float>(row) * 12.0f).removeFromTop(12.0f),
                   juce::Justification::right);
    };
    draw(b_, kTrace2, bName_, 1);
    draw(a_, kTrace, aName_, 0);
}

// ---- sequencer steps

StepGrid::StepGrid() {
    setTooltip("Click: step on/off. Drag: velocity. Shift-drag: transpose. Alt-click: tie to the next step.");
}

int StepGrid::stepAt(juce::Rectangle<float> a, float x) {
    if (x < a.getX() || x >= a.getRight()) return -1;
    return std::clamp(static_cast<int>((x - a.getX()) / a.getWidth() * chai::ArpParams::kSteps), 0, chai::ArpParams::kSteps - 1);
}

void StepGrid::set(const chai::ArpParams& a) {
    bool same = a.length == p_.length && a.mode == p_.mode;
    for (std::size_t i = 0; same && i < a.steps.size(); ++i) {
        const auto &x = a.steps[i], &y = p_.steps[i];
        same = x.on == y.on && x.tie == y.tie && x.transpose == y.transpose && juce::exactlyEqual(x.velocity, y.velocity);
    }
    if (same) return;
    p_ = a;
    repaint();
}

void StepGrid::follow(int step) {
    if (step == playing_) return;
    playing_ = step;
    repaint();
}

void StepGrid::mouseDown(const juce::MouseEvent& e) {
    held_ = stepAt(area(), e.position.x);
    dragged_ = false;
    if (held_ < 0) return;
    const auto& s = p_.steps[static_cast<std::size_t>(held_)];
    downVel_ = s.velocity;
    downTr_ = s.transpose;
    heldParam_ = e.mods.isShiftDown() ? Param::Transpose : Param::Velocity;
    if (e.mods.isAltDown()) {
        if (onGesture) onGesture(held_, Param::Tie, true);
        if (onEdit) onEdit(held_, Param::Tie, s.tie ? 0.0f : 1.0f);
        if (onGesture) onGesture(held_, Param::Tie, false);
        held_ = -1;
        return;
    }
    if (onGesture) onGesture(held_, heldParam_, true);
}

void StepGrid::mouseDrag(const juce::MouseEvent& e) {
    if (held_ < 0) return;
    const float dy = -static_cast<float>(e.getDistanceFromDragStartY());
    if (std::abs(dy) > 2.0f) dragged_ = true;
    if (!dragged_ || !onEdit) return;
    if (heldParam_ == Param::Transpose)
        onEdit(held_, Param::Transpose, static_cast<float>(std::clamp(downTr_ + juce::roundToInt(dy / 6.0f), -24, 24)));
    else
        onEdit(held_, Param::Velocity, std::clamp(downVel_ + dy / area().getHeight(), 0.0f, 1.0f));
}

void StepGrid::mouseUp(const juce::MouseEvent&) {
    if (held_ < 0) return;
    if (onGesture) onGesture(held_, heldParam_, false);
    if (!dragged_) {
        const bool on = p_.steps[static_cast<std::size_t>(held_)].on;
        if (onGesture) onGesture(held_, Param::On, true);
        if (onEdit) onEdit(held_, Param::On, on ? 0.0f : 1.0f);
        if (onGesture) onGesture(held_, Param::On, false);
    }
    held_ = -1;
}

void StepGrid::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat().reduced(1.0f);
    graphFrame(g, r);
    graphTitle(g, r, p_.mode == chai::ArpMode::Seq ? "Sequencer steps" : "Sequencer steps (Mode: Seq to play them)");
    const auto a = area();
    const float w = a.getWidth() / static_cast<float>(chai::ArpParams::kSteps);
    for (int i = 0; i < chai::ArpParams::kSteps; ++i) {
        const auto& s = p_.steps[static_cast<std::size_t>(i)];
        const bool inLen = i < p_.length;
        auto cell = juce::Rectangle<float>(a.getX() + w * static_cast<float>(i), a.getY(), w, a.getHeight()).reduced(2.0f, 0.0f);
        if (i % 4 == 0) {
            g.setColour(kGrid);
            g.drawVerticalLine(static_cast<int>(cell.getX() - 2.0f), a.getY(), a.getBottom());
        }
        const auto bar = cell.withTrimmedTop(cell.getHeight() * (1.0f - s.velocity)).withTrimmedBottom(14.0f);
        const auto c = (i == playing_ ? juce::Colours::white : kTrace).withMultipliedAlpha(inLen ? 1.0f : 0.25f);
        if (s.on) {
            g.setColour(c.withMultipliedAlpha(0.85f));
            g.fillRoundedRectangle(bar, 2.0f);
        } else {
            g.setColour(c.withMultipliedAlpha(0.5f));
            g.drawRoundedRectangle(bar, 2.0f, 1.0f);
        }
        if (s.tie && s.on) {
            g.setColour(c);
            g.fillRect(cell.getRight() - 1.0f, bar.getY() + 4.0f, 6.0f, 3.0f);
        }
        g.setColour(kDim.withMultipliedAlpha(inLen ? 1.0f : 0.4f));
        g.setFont(uiFont(9.5f));
        const juce::String tr = s.transpose == 0 ? juce::String(i + 1) : (s.transpose > 0 ? "+" : "") + juce::String(s.transpose);
        if (s.transpose != 0) g.setColour(kText.withMultipliedAlpha(inLen ? 1.0f : 0.4f));
        g.drawText(tr, cell.removeFromBottom(12.0f), juce::Justification::centred);
    }
}

// ---- wheels

void Wheel::setValue(double v) {
    v = std::clamp(v, 0.0, 1.0);
    if (std::abs(v - value_) < 1e-9) return;
    value_ = v;
    repaint();
    if (onChange) onChange(value_);
}

void Wheel::setShown(double v) {
    if (dragging_ || std::abs(v - value_) < 1e-4) return;
    value_ = std::clamp(v, 0.0, 1.0);
    repaint();
}

void Wheel::mouseDown(const juce::MouseEvent&) {
    dragStart_ = value_;
    dragging_ = true;
}

void Wheel::mouseDrag(const juce::MouseEvent& e) {
    setValue(dragStart_ - e.getDistanceFromDragStartY() / static_cast<double>(getHeight() - 10));
}

void Wheel::mouseUp(const juce::MouseEvent&) {
    dragging_ = false;
    if (spring_) setValue(0.5);
}

void Wheel::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(2.0f);
    g.setColour(juce::Colour(0xff0e0a08));
    g.fillRoundedRectangle(r, 5.0f);
    auto w = r.reduced(5.0f, 4.0f);
    juce::ColourGradient cyl(juce::Colour(0xff17110d), w.getX(), w.getY(), juce::Colour(0xff17110d), w.getX(),
                             w.getBottom(), false);
    cyl.addColour(0.5, juce::Colour(0xff5a4a3e));
    g.setGradientFill(cyl);
    g.fillRoundedRectangle(w, 4.0f);
    const float off = static_cast<float>(value_) * 40.0f;
    for (float y = std::fmod(off, 8.0f); y < w.getHeight(); y += 8.0f) {
        const float yy = w.getY() + y;
        const float dist = std::abs(yy - w.getCentreY()) / (w.getHeight() / 2);
        g.setColour(juce::Colours::black.withAlpha(0.5f * (1.0f - dist * dist)));
        g.drawHorizontalLine(static_cast<int>(yy), w.getX() + 2, w.getRight() - 2);
    }
    const float my = w.getBottom() - static_cast<float>(value_) * w.getHeight();
    g.setColour(juce::Colour(theme::accent));
    g.fillRect(w.getX() + 2, my - 2, w.getWidth() - 4, 4.0f);
}

}  // namespace chaiplug
