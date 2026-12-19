#include "wrapped/textscan.h"

#include <windows.h>

#include <unordered_set>

#include "core/text.h"
#include "discord/api.h"

namespace ly::wrapped {

static const char* const STOP_WORDS =
    "the and but for with from are was were been have has had just like what when where who why how all "
    "any can could would should will you your our their this that these those not yes did does done its "
    "it's dont don't i'm im lol lmao they them she her him his then than there here also some more very "
    "too much yeah yea yep nah okay well get got its into out about one two now see know think really "
    "want going gonna wanna thats that's what's też jak nie tak się jest ale czy być już jeszcze mnie cie "
    "ciebie jej ich tam tego tej temu tym ten tylko dla przez przy pod nad bez był była było były będzie "
    "bede będę jestem jesteś jestes jesteśmy jestesmy są mam masz mamy macie mają maja może moze można "
    "mozna teraz potem jakby jakiś jakis jakaś jakas coś cos nic wszystko wszyscy sobie siebie swoje moje "
    "twoje mój moj twój twoj jego nas was nam wam nimi który ktory która ktora które ktore kto gdzie "
    "kiedy dlaczego czemu więc wiec żeby zeby aby albo lub ani oraz tez juz sie jak okej dobra dobrze "
    "bardzo trochę troche chyba wiem wiesz bym byś bys bylo byla byl bedzie tutaj tamto nawet więcej "
    "wiecej mniej przed tak też jako jaki jaka jakie mną mna tobą toba nią nia nim tych tymi naszej "
    "waszej nasz wasz moja twoja moim twoim mojej twojej mego twego tobie mamy był sam sama samo dziś "
    "dzis jutro wczoraj kurwa nwm wgl xdd xddd ";

namespace {

constexpr char32_t VS16 = 0xFE0F, ZWJ = 0x200D, KEYCAP = 0x20E3;

bool skin(char32_t c) { return c >= 0x1F3FB && c <= 0x1F3FF; }
bool tag(char32_t c) { return c >= 0xE0020 && c <= 0xE007F; }
bool regional(char32_t c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }

bool pic(char32_t c) {
    return (c >= 0x1F000 && c <= 0x1F1E5) || (c >= 0x1F200 && c <= 0x1F3FA) || (c >= 0x1F400 && c <= 0x1FAFF);
}

bool bmp_emoji(char32_t c) {
    static const char32_t singles[] = {0x231A, 0x231B, 0x23F0, 0x23F3, 0x25FD, 0x25FE, 0x2614, 0x2615, 0x267F,
                                       0x2693, 0x26A1, 0x26AA, 0x26AB, 0x26BD, 0x26BE, 0x26C4, 0x26C5, 0x26CE,
                                       0x26D4, 0x26EA, 0x26F2, 0x26F3, 0x26F5, 0x26FA, 0x26FD, 0x2705, 0x270A,
                                       0x270B, 0x2728, 0x274C, 0x274E, 0x2757, 0x2764, 0x27B0, 0x27BF, 0x2B1B,
                                       0x2B1C, 0x2B50, 0x2B55};
    if ((c >= 0x23E9 && c <= 0x23EC) || (c >= 0x2648 && c <= 0x2653) || (c >= 0x2753 && c <= 0x2755) ||
        (c >= 0x2795 && c <= 0x2797))
        return true;
    for (char32_t s : singles)
        if (c == s) return true;
    return false;
}

bool txt_emoji(char32_t c) {
    static const char32_t singles[] = {0x00A9, 0x00AE, 0x203C, 0x2049, 0x2122, 0x2139, 0x21A9, 0x21AA, 0x2328,
                                       0x23CF, 0x23F1, 0x23F2, 0x24C2, 0x25AA, 0x25AB, 0x25B6, 0x25C0, 0x25FB,
                                       0x25FC, 0x2934, 0x2935, 0x3030, 0x303D, 0x3297, 0x3299};
    if ((c >= 0x2194 && c <= 0x2199) || (c >= 0x23ED && c <= 0x23EF) || (c >= 0x23F8 && c <= 0x23FA) ||
        (c >= 0x2600 && c <= 0x27BF) || (c >= 0x2B05 && c <= 0x2B07))
        return true;
    for (char32_t s : singles)
        if (c == s) return true;
    return false;
}

size_t mods(std::u32string_view s, size_t i) {
    while (i < s.size() && (s[i] == VS16 || skin(s[i]) || tag(s[i]))) ++i;
    return i;
}

size_t atom(std::u32string_view s, size_t i) {
    if (i >= s.size()) return i;
    char32_t c = s[i];
    if (pic(c) || bmp_emoji(c)) return mods(s, i + 1);
    if (txt_emoji(c) && i + 1 < s.size()) {
        if (s[i + 1] == VS16) return (i + 2 < s.size() && skin(s[i + 2])) ? i + 3 : i + 2;
        if (skin(s[i + 1])) return i + 2;
    }
    return i;
}

bool is_w(char32_t c) { return is_word(c); }

size_t custom_at(std::u32string_view s, size_t i) {
    if (s[i] != U'<') return i;
    size_t j = i + 1;
    if (j < s.size() && s[j] == U'a') ++j;
    if (j >= s.size() || s[j] != U':') {
        return i;
    }
    ++j;
    size_t n0 = j;
    while (j < s.size() && is_w(s[j])) ++j;
    size_t nlen = j - n0;
    if (nlen < 2 || nlen > 32 || j >= s.size() || s[j] != U':') return i;
    ++j;
    size_t d0 = j;
    while (j < s.size() && s[j] >= U'0' && s[j] <= U'9') ++j;
    size_t dlen = j - d0;
    if (dlen < 15 || dlen > 25 || j >= s.size() || s[j] != U'>') return i;
    return j + 1;
}

}

std::vector<std::string> find_emoji(std::string_view text) {
    std::vector<std::string> out;
    if (text.empty()) return out;
    std::u32string s = to_u32(text);
    size_t i = 0;
    while (i < s.size()) {
        size_t e = custom_at(s, i);
        if (e > i) {
            out.push_back(from_u32(std::u32string_view(s).substr(i, e - i)));
            i = e;
            continue;
        }
        char32_t c = s[i];
        if (regional(c) && i + 1 < s.size() && regional(s[i + 1])) {
            out.push_back(from_u32(std::u32string_view(s).substr(i, 2)));
            i += 2;
            continue;
        }
        if ((c >= U'0' && c <= U'9') || c == U'#' || c == U'*') {
            size_t j = i + 1;
            if (j < s.size() && s[j] == VS16) ++j;
            if (j < s.size() && s[j] == KEYCAP) {
                std::u32string k(1, c);
                k += KEYCAP;
                out.push_back(from_u32(k));
                i = j + 1;
                continue;
            }
        }
        e = atom(s, i);
        if (e > i) {
            while (e + 1 < s.size() && s[e] == ZWJ && (pic(s[e + 1]) || bmp_emoji(s[e + 1]) || txt_emoji(s[e + 1])))
                e = mods(s, e + 2);
            std::u32string k;
            for (size_t j = i; j < e; ++j)
                if (s[j] != VS16) k += s[j];
            out.push_back(from_u32(k));
            i = e;
            continue;
        }
        ++i;
    }
    return out;
}

std::string emoji_show(const std::string& e) {
    std::u32string s = to_u32(e);
    bool has_vs = s.find(VS16) != std::u32string::npos;
    size_t k = s.find(KEYCAP);
    if (k != std::u32string::npos && !has_vs) {
        s.insert(k, 1, VS16);
        return from_u32(s);
    }
    if (s.size() == 1 && s[0] < 0x10000) {
        s += VS16;
        return from_u32(s);
    }
    return e;
}

std::string emoji_label(const std::string& e) {
    std::string name;
    if (match_custom_emoji(e, &name)) return ":" + name + ":";
    std::u32string s = to_u32(e);
    if (s.find(KEYCAP) != std::u32string::npos && !s.empty()) return "[" + from_u32(s.substr(0, 1)) + "]";
    if (!s.empty()) {
        bool flags = true;
        for (char32_t c : s) flags = flags && regional(c);
        if (flags) {
            std::string out;
            for (char32_t c : s) out += static_cast<char>('A' + (c - 0x1F1E6));
            return out;
        }
    }
    return e;
}

std::string reaction_key(const Json& em) {
    std::string id = em["id"].is_null() ? "" : (em["id"].is_string() ? em["id"].as_str() : std::to_string(em["id"].as_int()));
    if (!id.empty()) {
        std::string name = em["name"].str();
        return std::string("<") + (em["animated"].truthy() ? "a" : "") + ":" + (name.empty() ? "emoji" : name) + ":" +
               id + ">";
    }
    std::u32string s = to_u32(em["name"].str());
    std::u32string k;
    for (char32_t c : s)
        if (c != VS16) k += c;
    return from_u32(k);
}

static bool letter(char32_t c) { return is_alpha(c); }

bool is_laugh_word(std::u32string_view w) {
    size_t n = w.size(), i = 0;
    if (n == 0) return false;
    auto eq = [&](std::u32string_view x) { return w == x; };
    if (eq(U"kek") || eq(U"rofl")) return true;
    if (w[0] == U'x') {
        while (i < n && w[i] == U'x') ++i;
        size_t d0 = i;
        while (i < n && w[i] == U'd') ++i;
        if (i == n && i > d0) return true;
    }
    if (n >= 4 && w[0] == U'h' && w[1] == U'a') {
        i = 2;
        int reps = 0;
        while (i + 1 < n + 1 && i + 2 <= n && w[i] == U'h' && w[i + 1] == U'a') {
            i += 2;
            ++reps;
        }
        if (reps >= 1 && (i == n || (i + 1 == n && w[i] == U'h'))) return true;
    }
    for (char32_t v : {U'e', U'i'}) {
        if (n >= 4 && w[0] == U'h' && w[1] == v && w[2] == U'h' && w[3] == v) {
            i = 4;
            while (i < n && w[i] == v) ++i;
            if (i == n) return true;
        }
    }
    if (n >= 3 && w[0] == U'l' && w[n - 1] == U'l') {
        bool ok = true;
        for (size_t j = 1; j + 1 < n; ++j) ok = ok && w[j] == U'o';
        if (ok) return true;
    }
    if (n >= 4 && w[0] == U'l' && w[1] == U'm') {
        i = 2;
        if (i < n && w[i] == U'f') ++i;
        if (i < n && w[i] == U'a') {
            ++i;
            size_t o0 = i;
            while (i < n && w[i] == U'o') ++i;
            if (i == n && i > o0) return true;
        }
    }
    return false;
}

bool has_laugh(std::string_view text) {
    std::u32string s = to_u32(text);
    size_t i = 0;
    while (i < s.size()) {
        char32_t c = s[i];
        if (c == 0x1F602 || c == 0x1F923 || c == 0x1F480) return true;
        if (letter(c)) {
            size_t j = i;
            while (j < s.size() && letter(s[j])) ++j;
            if (j - i <= 40 && is_laugh_word(lower32(std::u32string_view(s).substr(i, j - i)))) return true;
            i = j;
            continue;
        }
        ++i;
    }
    return false;
}

static bool starts_http(std::u32string_view s, size_t i, size_t& after) {
    auto lo = [](char32_t c) { return (c >= U'A' && c <= U'Z') ? c + 32 : c; };
    const char32_t* p = U"http";
    for (int k = 0; k < 4; ++k)
        if (i + k >= s.size() || lo(s[i + k]) != p[k]) return false;
    size_t j = i + 4;
    if (j < s.size() && lo(s[j]) == U's') ++j;
    if (j + 2 < s.size() + 0 && s[j] == U':' && s[j + 1] == U'/' && s[j + 2] == U'/') {
        after = j + 3;
        return true;
    }
    return false;
}

std::vector<std::string> url_hosts(std::string_view text) {
    std::vector<std::string> out;
    std::u32string s = to_u32(text);
    for (size_t i = 0; i < s.size(); ++i) {
        size_t a;
        if (!starts_http(s, i, a)) continue;
        size_t j = a;
        while (j < s.size() && !is_space(s[j]) && s[j] != U'/' && s[j] != U'<' && s[j] != U'>' && s[j] != U'?' &&
               s[j] != U'#')
            ++j;
        if (j > a) out.push_back(from_u32(std::u32string_view(s).substr(a, j - a)));
        i = j > i ? j - 1 : i;
    }
    return out;
}

std::string strip_tokens(std::string_view text) {
    std::u32string s = to_u32(text), out;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == U'<') {
            size_t j = i + 1;
            while (j < s.size() && s[j] != U'>' && !is_space(s[j])) ++j;
            if (j < s.size() && s[j] == U'>' && j > i + 1) {
                out += U' ';
                i = j + 1;
                continue;
            }
        }
        size_t a;
        if (starts_http(s, i, a) && a < s.size() && !is_space(s[a])) {
            size_t j = a;
            while (j < s.size() && !is_space(s[j])) ++j;
            out += U' ';
            i = j;
            continue;
        }
        out += s[i++];
    }
    return from_u32(out);
}

static const std::unordered_set<std::string>& stop_words() {
    static const std::unordered_set<std::string> set = [] {
        std::unordered_set<std::string> s;
        for (auto& w : split_ws(STOP_WORDS)) s.insert(w);
        return s;
    }();
    return set;
}

std::vector<std::string> words_of(std::string_view text) {
    std::vector<std::string> out;
    std::u32string s = lower32(to_u32(strip_tokens(text)));
    size_t i = 0;
    while (i < s.size()) {
        if (!letter(s[i])) {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < s.size() && letter(s[j])) ++j;
        if (j - i >= 3) {
            std::u32string_view w = std::u32string_view(s).substr(i, j - i);
            std::string w8 = from_u32(w);
            if (!stop_words().count(w8) && !is_laugh_word(w)) out.push_back(std::move(w8));
        }
        i = j;
    }
    return out;
}

static bool is_lower_char(char32_t c) {
    if (c >= 0x10000) return false;
    wchar_t w = static_cast<wchar_t>(c);
    wchar_t up = w;
    CharUpperBuffW(&up, 1);
    return up != w;
}

bool all_caps(std::string_view text) {
    std::u32string s = to_u32(text);
    int letters = 0;
    for (char32_t c : s) {
        if (!letter(c)) continue;
        ++letters;
        if (is_lower_char(c)) return false;
    }
    return letters >= 6;
}

}
