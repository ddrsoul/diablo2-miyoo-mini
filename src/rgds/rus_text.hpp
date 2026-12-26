// SPDX-License-Identifier: GPL-3.0-or-later
// Russian for the Miyoo port's engine (D2D_LANG=RUS). Its strings are 8-bit
// Latin-1 inside; in Russian they are cp1251 instead: the string tables
// (UTF-8 in LNG\RUS) and the CYR fonts (Unicode codes) are both brought to
// cp1251 as they load. The port's own hard-coded English text is translated
// where it is drawn or measured (tr, called by font.hpp).
#pragma once
#define D2D_RUS_TEXT 1
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace d2d::rus {
inline const bool on = [] { const char* lang = std::getenv("D2D_LANG"); return lang && std::strcmp(lang, "RUS") == 0; }();

// The cp1251 byte of a Unicode code from 0x80 up; 0: it has none.
inline std::uint8_t cp1251(char32_t code) {
    if (code >= 0x410 && code <= 0x44F) return std::uint8_t(code - 0x350);
    switch (code) {
        case 0x401: return 0xA8;  case 0x451: return 0xB8;
        case 0xA0: case 0xA4: case 0xA6: case 0xA7: case 0xA9: case 0xAB: case 0xAC: case 0xAD: case 0xAE:
        case 0xB0: case 0xB1: case 0xB5: case 0xB6: case 0xB7: case 0xBB: return std::uint8_t(code);
        case 0x2013: return 0x96; case 0x2014: return 0x97; case 0x2018: return 0x91; case 0x2019: return 0x92;
        case 0x201C: return 0x93; case 0x201D: return 0x94; case 0x201E: return 0x84; case 0x2026: return 0x85;
        case 0x2116: return 0xB9; case 0x2122: return 0x99; case 0x2022: return 0x95;
    }
    return 0;
}

inline std::u16string from_utf8(std::string_view text) {
    std::u16string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = std::uint8_t(text[i]);
        const int extra = lead < 0x80 ? 0 : (lead & 0xE0) == 0xC0 ? 1 : (lead & 0xF0) == 0xE0 ? 2 : -1;
        if (extra < 0 || i + std::size_t(extra) >= text.size()) { ++i; continue; }
        char32_t code = extra == 0 ? lead : extra == 1 ? lead & 0x1F : lead & 0x0F;
        for (int k = 1; k <= extra; ++k) code = code << 6 | (std::uint8_t(text[i + std::size_t(k)]) & 0x3F);
        out.push_back(char16_t(code));
        i += std::size_t(extra) + 1;
    }
    return out;
}

inline std::string to_cp1251(std::u16string_view text) {
    // The name formats' grammar part, "a0n1a2:%0 %1 %2" (agree() below needs none).
    std::size_t part = 0;
    while (part + 1 < text.size() && (text[part] == 'a' || text[part] == 'n') && text[part + 1] >= '0' && text[part + 1] <= '9') part += 2;
    if (part && part < text.size() && text[part] == ':') text.remove_prefix(part + 1);
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char16_t code = text[i];
        if (code == 0xFF && i + 1 < text.size() && text[i + 1] == 'c') out.push_back(char(0xFF));   // D2's colour codes
        else if (code == '\n' || (code >= 0x20 && code < 0x7F)) out.push_back(char(code));
        else if (const auto byte = cp1251(code)) out.push_back(char(byte));
    }
    return out;
}

inline char upper(char letter) {
    const auto byte = std::uint8_t(letter);
    if (!on || byte < 0x80) return char(std::toupper(byte));
    if (byte >= 0xE0) return char(byte - 0x20);
    return byte == 0xB8 ? char(0xA8) : letter;
}

// The Russian counterpart of an English file (data\local\{LNG\ENG, FONT\LATIN, UI\ENG}).
inline std::optional<std::string> path(std::string_view name) {
    if (!on) return std::nullopt;
    constexpr std::string_view root = R"(data\local\)";
    const auto starts = [](std::string_view text, std::string_view with) {
        if (text.size() < with.size()) return false;
        for (std::size_t i = 0; i < with.size(); ++i)
            if (std::tolower(std::uint8_t(text[i] == '/' ? '\\' : text[i])) != std::tolower(std::uint8_t(with[i]))) return false;
        return true;
    };
    if (!starts(name, root)) return std::nullopt;
    const auto rest = name.substr(root.size());
    struct Swap { std::string_view from, to; };
    constexpr Swap kSwaps[]{ { R"(LNG\ENG\)", R"(LNG\RUS\)" }, { R"(FONT\LATIN\)", R"(FONT\CYR\)" }, { R"(UI\ENG\)", R"(UI\RUS\)" },
                             { R"(video\ENG\)", R"(video\RUS\)" } };
    for (const auto& swap : kSwaps)
        if (starts(rest, swap.from)) return std::string(root) + std::string(swap.to) + std::string(rest.substr(swap.from.size()));
    return std::nullopt;
}

struct Pair { std::string_view english, russian; };
inline constexpr Pair kText[]{
#include "rus_strings.inc"
};

inline std::unordered_map<std::string, std::string>& phrases() {
    static auto table = [] {
        std::unordered_map<std::string, std::string> map;
        for (const auto& pair : kText) map.emplace(pair.english, to_cp1251(from_utf8(pair.russian)));
        return map;
    }();
    return table;
}
inline const std::string* phrase(std::string_view text) {
    const auto found = phrases().find(std::string(text));
    return found == phrases().end() ? nullptr : &found->second;
}
// A name the engine draws straight from its English tables (Levels.txt), as the game's strings have it.
inline void learn(std::string_view english, std::string russian) {
    if (on && !russian.empty()) phrases().emplace(english, std::move(russian));
}
// The Russian for a word the engine builds a line from.
inline std::string word(std::string_view english) {
    const auto* found = on ? phrase(english) : nullptr;
    return found ? *found : std::string(english);
}

// The Russian names' grammar: a noun carries its gender ("[ms]Меч"), an
// adjective all four forms ("[fs]Острая[ms]Острый[ns]Острое[pl]Острые").
// Joined, the adjectives take the noun's form and the tags go.
inline std::size_t find_gender(std::string_view text, std::size_t from = 0) {
    for (auto at = text.find('[', from); at != text.npos && at + 3 < text.size(); at = text.find('[', at + 1)) {
        if (text[at + 3] != ']') continue;
        const char a = char(text[at + 1] | 0x20), b = char(text[at + 2] | 0x20);
        if ((b == 's' && (a == 'm' || a == 'f' || a == 'n')) || (a == 'p' && b == 'l')) return at;
    }
    return text.npos;
}
inline std::string agree(std::string_view text) {
    struct Piece { char tag; std::string_view body; };
    std::vector<Piece> pieces;
    const auto first = find_gender(text);
    for (auto at = first; at != text.npos;) {
        const auto next = find_gender(text, at + 4);
        pieces.push_back({ char(text[at + 1] | 0x20), text.substr(at + 4, next == text.npos ? next : next - at - 4) });
        at = next;
    }
    const auto adjective = [&](std::size_t i) {
        if (i + 4 > pieces.size()) return false;
        for (std::size_t a = i; a < i + 4; ++a) for (std::size_t b = a + 1; b < i + 4; ++b) if (pieces[a].tag == pieces[b].tag) return false;
        return true;
    };
    char gender = 'm';
    for (std::size_t i = 0; i < pieces.size();) {
        if (adjective(i)) { i += 4; continue; }
        gender = pieces[i].tag;
        break;
    }
    std::string out(text.substr(0, first));
    for (std::size_t i = 0; i < pieces.size();) {
        if (!adjective(i)) { out += pieces[i++].body; continue; }
        // The last form runs on into what follows the adjective: as many words as the first form has are its own.
        std::size_t spaces = 0, end = 0;
        for (char letter : pieces[i].body) spaces += letter == ' ';
        const auto last = pieces[i + 3].body;
        for (; end < last.size(); ++end) if ((last[end] == ' ' || last[end] == '\n') && spaces-- == 0) break;
        for (std::size_t k = i; k < i + 4; ++k) if (pieces[k].tag == gender) out += k == i + 3 ? last.substr(0, end) : pieces[k].body;
        out += last.substr(end);
        i += 4;
    }
    return out;
}

// Whole phrases first, then a legend's pieces: "KEY: text  KEY: text", "Label: value".
inline std::string translate(std::string_view text) {
    if (const auto* whole = phrase(text)) return *whole;
    for (std::string_view split : { std::string_view("  "), std::string_view(": ") })
        if (const auto at = text.find(split); at != text.npos)
            return translate(text.substr(0, at)) + std::string(split) + translate(text.substr(at + split.size()));
    return std::string(text);
}

// The Russian for one of the port's English strings; anything else comes back
// as it is. The view lives until the next few hundred new strings.
inline std::string_view tr(std::string_view text) {
    if (!on || text.size() < 2) return text;
    const bool tagged = find_gender(text) != text.npos;
    if (!tagged) {
        bool letters = false;
        for (char letter : text) {
            if (std::uint8_t(letter) >= 0x80) return text;
            letters |= std::isalpha(std::uint8_t(letter)) != 0;
        }
        if (!letters) return text;
        if (const auto* whole = phrase(text)) return *whole;
        if (text.find("  ") == text.npos && text.find(": ") == text.npos) return text;
    }
    // Two generations, so that a view handed out lately stays good.
    thread_local std::unordered_map<std::string, std::string> composed, older;
    if (const auto found = composed.find(std::string(text)); found != composed.end()) return found->second;
    if (composed.size() > 512) { older = std::move(composed); composed.clear(); }
    return composed.emplace(std::string(text), tagged ? agree(text) : translate(text)).first->second;
}
}  // namespace d2d::rus
