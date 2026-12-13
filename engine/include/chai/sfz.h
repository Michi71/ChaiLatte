// SPDX-License-Identifier: AGPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Michi71
//
// A parser for the subset of SFZ that describes a multisound: <control>,
// <global>, <master>, <group> and <region> headers with inheritance, and the
// opcodes below. Text only; reading the audio files is the caller's job.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace chai::sfz {

struct Region {
    std::string sample;      // path relative to the .sfz (default_path applied)
    int loKey = 0, hiKey = 127;
    int loVel = 1, hiVel = 127;
    int keyCenter = 60;
    float tuneCents = 0.0f;  // tune + 100 * transpose
    float volumeDb = 0.0f;
    float pan = 0.0f;        // -100..100 in the file, -1..1 here
    enum class LoopMode { Default, NoLoop, OneShot, Continuous, Sustain } loopMode = LoopMode::Default;
    std::optional<int> loopStart, loopEnd;  // as in the file (end inclusive)
};

struct Result {
    std::vector<Region> regions;
    std::vector<std::string> warnings;  // unknown opcodes and bad values
};

// "c4" = 60, "c#4" / "db4" = 61, plain numbers as they are; -1 if invalid.
inline int parseKey(std::string_view v) {
    if (v.empty()) return -1;
    if (std::isdigit(static_cast<unsigned char>(v[0])) || v[0] == '-') {
        const long n = std::strtol(std::string(v).c_str(), nullptr, 10);
        return n >= 0 && n <= 127 ? static_cast<int>(n) : -1;
    }
    static const int base[7] = {9, 11, 0, 2, 4, 5, 7};  // a b c d e f g
    const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(v[0])));
    if (c < 'a' || c > 'g') return -1;
    int n = base[c - 'a'];
    std::size_t i = 1;
    if (i < v.size() && v[i] == '#') { ++n; ++i; }
    else if (i < v.size() && (v[i] == 'b' || v[i] == 'B') && i + 1 < v.size()) { --n; ++i; }
    if (i >= v.size()) return -1;
    char* end = nullptr;
    const std::string oct(v.substr(i));
    const long o = std::strtol(oct.c_str(), &end, 10);
    if (end == oct.c_str() || *end != '\0') return -1;
    n += static_cast<int>((o + 1) * 12);
    return n >= 0 && n <= 127 ? n : -1;
}

namespace detail {

using Opcodes = std::map<std::string, std::string>;

// A number from a file: limited to [lo, hi]; false when it is not a finite
// number ("nan", "inf", text), which the caller reports and ignores.
inline bool number(const char* c, double lo, double hi, float& out) {
    char* end = nullptr;
    const double d = std::strtod(c, &end);
    if (end == c || !std::isfinite(d)) return false;
    out = static_cast<float>(std::clamp(d, lo, hi));
    return true;
}

// An integer from a file, limited so that later arithmetic cannot overflow.
inline int integer(const char* c) {
    constexpr long kLimit = 1L << 30;
    return static_cast<int>(std::clamp(std::strtol(c, nullptr, 10), -kLimit, kLimit));
}

inline std::string stripComments(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n') ++i;
            out += '\n';
        } else if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            i += 2;
            while (i + 1 < text.size() && !(text[i] == '*' && text[i + 1] == '/')) ++i;
            ++i;
            out += ' ';
        } else {
            out += text[i];
        }
    }
    return out;
}

// Splits "key=value key2=a value with spaces" into opcodes. A value runs
// until the next " word=" (so sample paths may contain spaces).
inline void parseOpcodes(std::string_view s, Opcodes& into) {
    std::size_t i = 0;
    auto isKeyChar = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
    while (i < s.size()) {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        const std::size_t ks = i;
        while (i < s.size() && isKeyChar(s[i])) ++i;
        if (i >= s.size() || s[i] != '=' || i == ks) {
            while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i]))) ++i;
            continue;
        }
        const std::string key(s.substr(ks, i - ks));
        ++i;
        std::size_t ve = i;
        std::size_t j = i;
        while (j < s.size()) {
            if (std::isspace(static_cast<unsigned char>(s[j]))) {
                std::size_t k = j;
                while (k < s.size() && std::isspace(static_cast<unsigned char>(s[k]))) ++k;
                std::size_t m = k;
                while (m < s.size() && isKeyChar(s[m])) ++m;
                if (m > k && m < s.size() && s[m] == '=') break;
                if (s[j] == '\n') break;  // values end at a line end
            }
            ++j;
            ve = j;
        }
        std::string v(s.substr(i, ve - i));
        while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back()))) v.pop_back();
        into[key] = v;
        i = ve;
    }
}

}  // namespace detail

inline Result parse(std::string_view text) {
    Result r;
    const std::string src = detail::stripComments(text);
    detail::Opcodes control, global, master, group, region;
    enum class H { None, Control, Global, Master, Group, Region } cur = H::None;
    std::string defaultPath;

    auto finishRegion = [&] {
        if (cur != H::Region) return;
        detail::Opcodes op = global;
        for (auto& [k, v] : master) op[k] = v;
        for (auto& [k, v] : group) op[k] = v;
        for (auto& [k, v] : region) op[k] = v;
        Region reg;
        float transpose = 0.0f;
        for (auto& kv : op) {
            // named references, not a structured binding: older Clang cannot
            // capture structured bindings in the lambda below
            const std::string& k = kv.first;
            const std::string& v = kv.second;
            const char* c = v.c_str();
            auto key = [&](int& out) {
                const int n = parseKey(v);
                if (n < 0) r.warnings.push_back("bad key: " + k + "=" + v);
                else out = n;
            };
            auto num = [&](float& out, double lo, double hi) {
                const bool ok = detail::number(c, lo, hi, out);
                if (!ok) r.warnings.push_back("bad number: " + k + "=" + v);
                return ok;
            };
            if (k == "sample") {
                std::string p = v;
                for (auto& ch : p) if (ch == '\\') ch = '/';
                reg.sample = defaultPath + p;
            } else if (k == "lokey") key(reg.loKey);
            else if (k == "hikey") key(reg.hiKey);
            else if (k == "key") { key(reg.loKey); key(reg.hiKey); key(reg.keyCenter); }
            else if (k == "pitch_keycenter") key(reg.keyCenter);
            else if (k == "lovel") reg.loVel = detail::integer(c);
            else if (k == "hivel") reg.hiVel = detail::integer(c);
            else if (k == "tune") num(reg.tuneCents, -9600.0, 9600.0);
            else if (k == "transpose") num(transpose, -127.0, 127.0);
            else if (k == "volume") num(reg.volumeDb, -144.0, 24.0);
            else if (k == "pan") { if (num(reg.pan, -100.0, 100.0)) reg.pan /= 100.0f; }
            else if (k == "loop_mode" || k == "loopmode") {
                if (v == "no_loop") reg.loopMode = Region::LoopMode::NoLoop;
                else if (v == "one_shot") reg.loopMode = Region::LoopMode::OneShot;
                else if (v == "loop_continuous") reg.loopMode = Region::LoopMode::Continuous;
                else if (v == "loop_sustain") reg.loopMode = Region::LoopMode::Sustain;
                else r.warnings.push_back("bad loop_mode: " + v);
            } else if (k == "loop_start" || k == "loopstart") reg.loopStart = detail::integer(c);
            else if (k == "loop_end" || k == "loopend") reg.loopEnd = detail::integer(c);
            else r.warnings.push_back("ignored opcode: " + k);
        }
        reg.tuneCents += 100.0f * transpose;
        if (reg.sample.empty()) r.warnings.push_back("region without sample");
        else r.regions.push_back(reg);
        region.clear();
    };

    std::size_t i = 0;
    while (i < src.size()) {
        const std::size_t lt = src.find('<', i);
        const std::string_view body(src.data() + i, (lt == std::string::npos ? src.size() : lt) - i);
        switch (cur) {
            case H::Control: detail::parseOpcodes(body, control); break;
            case H::Global: detail::parseOpcodes(body, global); break;
            case H::Master: detail::parseOpcodes(body, master); break;
            case H::Group: detail::parseOpcodes(body, group); break;
            case H::Region: detail::parseOpcodes(body, region); break;
            case H::None: break;
        }
        if (cur == H::Control) {
            if (auto it = control.find("default_path"); it != control.end()) {
                defaultPath = it->second;
                for (auto& ch : defaultPath) if (ch == '\\') ch = '/';
                if (!defaultPath.empty() && defaultPath.back() != '/') defaultPath += '/';
            }
        }
        if (lt == std::string::npos) break;
        const std::size_t gt = src.find('>', lt);
        if (gt == std::string::npos) break;
        const std::string h = src.substr(lt + 1, gt - lt - 1);
        finishRegion();
        if (h == "control") { cur = H::Control; }
        else if (h == "global") { cur = H::Global; global.clear(); master.clear(); group.clear(); }
        else if (h == "master") { cur = H::Master; master.clear(); group.clear(); }
        else if (h == "group") { cur = H::Group; group.clear(); }
        else if (h == "region") { cur = H::Region; region.clear(); }
        else { cur = H::None; r.warnings.push_back("ignored header: <" + h + ">"); }
        i = gt + 1;
    }
    finishRegion();
    return r;
}

}  // namespace chai::sfz
