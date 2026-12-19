#include "core/text.h"

#include <windows.h>

namespace ly {

std::wstring widen(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string narrow(std::wstring_view s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

void append_utf8(std::string& out, char32_t cp) {
    if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

static char32_t next_cp(std::string_view s, size_t& i) {
    unsigned char c = static_cast<unsigned char>(s[i++]);
    if (c < 0x80) return c;
    int extra = 0;
    char32_t cp = 0;
    if ((c & 0xE0) == 0xC0) {
        extra = 1;
        cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        extra = 2;
        cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        extra = 3;
        cp = c & 0x07;
    } else {
        return 0xFFFD;
    }
    for (int k = 0; k < extra; ++k) {
        if (i >= s.size() || (static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (static_cast<unsigned char>(s[i++]) & 0x3F);
    }
    return cp;
}

std::u32string to_u32(std::string_view s) {
    std::u32string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) out.push_back(next_cp(s, i));
    return out;
}

std::string from_u32(std::u32string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char32_t c : s) append_utf8(out, c);
    return out;
}

size_t u8len(std::string_view s) {
    size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}

static size_t byte_index(std::string_view s, size_t n) {
    size_t i = 0, cps = 0;
    while (i < s.size()) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            if (cps == n) return i;
            ++cps;
        }
        ++i;
    }
    return s.size();
}

std::string u8_head(std::string_view s, size_t n) { return std::string(s.substr(0, byte_index(s, n))); }

bool is_space(char32_t c) {
    switch (c) {
        case ' ': case '\t': case '\n': case '\r': case '\v': case '\f':
        case 0x1C: case 0x1D: case 0x1E: case 0x1F: case 0x85: case 0xA0:
        case 0x1680: case 0x2028: case 0x2029: case 0x202F: case 0x205F: case 0x3000:
            return true;
        default:
            return c >= 0x2000 && c <= 0x200A;
    }
}

static WORD ctype1(char32_t c) {
    WORD t = 0;
    if (c <= 0xFFFF) {
        wchar_t w = static_cast<wchar_t>(c);
        GetStringTypeW(CT_CTYPE1, &w, 1, &t);
    } else {
        wchar_t w[2] = {static_cast<wchar_t>(0xD800 + ((c - 0x10000) >> 10)),
                        static_cast<wchar_t>(0xDC00 + ((c - 0x10000) & 0x3FF))};
        WORD tt[2] = {0, 0};
        GetStringTypeW(CT_CTYPE1, w, 2, tt);
        t = tt[0];
    }
    return t;
}

bool is_alpha(char32_t c) {
    if (c < 0x80) return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (c >= 0x1F000) return false;
    return (ctype1(c) & C1_ALPHA) != 0;
}

bool is_digit(char32_t c) {
    if (c < 0x80) return c >= '0' && c <= '9';
    if (c >= 0x1F000) return false;
    return (ctype1(c) & C1_DIGIT) != 0;
}

bool is_word(char32_t c) { return c == '_' || is_alpha(c) || is_digit(c); }

static std::wstring map_case(std::wstring_view w, DWORD flag) {
    if (w.empty()) return {};
    int n = LCMapStringEx(LOCALE_NAME_INVARIANT, flag, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr,
                          nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    LCMapStringEx(LOCALE_NAME_INVARIANT, flag, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr,
                  0);
    return out;
}

std::string lower(std::string_view s) {
    if (is_ascii(s)) {
        std::string out(s);
        for (char& c : out)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return out;
    }
    return narrow(map_case(widen(s), LCMAP_LOWERCASE));
}

std::string upper(std::string_view s) { return narrow(map_case(widen(s), LCMAP_UPPERCASE)); }

std::u32string lower32(std::u32string_view s) { return to_u32(lower(from_u32(s))); }

std::u32string trim32(std::u32string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && is_space(s[a])) ++a;
    while (b > a && is_space(s[b - 1])) --b;
    return std::u32string(s.substr(a, b - a));
}

std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b) {
        size_t i = a;
        char32_t c = next_cp(s, i);
        if (!is_space(c)) break;
        a = i;
    }
    while (b > a) {
        size_t start = b - 1;
        while (start > a && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80) --start;
        size_t i = start;
        char32_t c = next_cp(s, i);
        if (!is_space(c)) break;
        b = start;
    }
    return std::string(s.substr(a, b - a));
}

std::string trim_chars(std::string_view s, std::u32string_view chars) {
    std::u32string u = to_u32(s);
    size_t a = 0, b = u.size();
    while (a < b && chars.find(u[a]) != std::u32string_view::npos) ++a;
    while (b > a && chars.find(u[b - 1]) != std::u32string_view::npos) --b;
    return from_u32(std::u32string_view(u).substr(a, b - a));
}

std::string collapse_ws(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    size_t i = 0;
    bool in_ws = false;
    while (i < s.size()) {
        size_t st = i;
        char32_t c = next_cp(s, i);
        if (is_space(c)) {
            if (!in_ws) out.push_back(' ');
            in_ws = true;
        } else {
            out.append(s.substr(st, i - st));
            in_ws = false;
        }
    }
    return out;
}

std::vector<std::string> split_ws(std::string_view s) {
    std::vector<std::string> out;
    size_t i = 0;
    std::string cur;
    while (i < s.size()) {
        size_t st = i;
        char32_t c = next_cp(s, i);
        if (is_space(c)) {
            if (!cur.empty()) out.push_back(std::move(cur));
            cur.clear();
        } else {
            cur.append(s.substr(st, i - st));
        }
    }
    if (!cur.empty()) out.push_back(std::move(cur));
    return out;
}

std::vector<std::string> split(std::string_view s, std::string_view sep) {
    std::vector<std::string> out;
    if (sep.empty()) {
        out.emplace_back(s);
        return out;
    }
    size_t start = 0;
    while (true) {
        size_t f = s.find(sep, start);
        if (f == std::string_view::npos) {
            out.emplace_back(s.substr(start));
            break;
        }
        out.emplace_back(s.substr(start, f - start));
        start = f + sep.size();
    }
    return out;
}

std::string join(const std::vector<std::string>& parts, std::string_view sep) {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += sep;
        out += parts[i];
    }
    return out;
}

std::string replace_all(std::string s, std::string_view from, std::string_view to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

bool is_ascii(std::string_view s) {
    for (unsigned char c : s)
        if (c >= 0x80) return false;
    return true;
}

bool has_word_char(std::string_view s) {
    size_t i = 0;
    while (i < s.size())
        if (is_word(next_cp(s, i))) return true;
    return false;
}

bool contains(std::string_view hay, std::string_view needle) { return hay.find(needle) != std::string_view::npos; }

std::string ellipsize(std::string_view s, size_t max_cp) {
    if (u8len(s) <= max_cp) return std::string(s);
    if (max_cp == 0) return {};
    return u8_head(s, max_cp - 1) + "\xE2\x80\xA6";
}

std::string fix_surrogates(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        auto u = [&](size_t k) { return static_cast<unsigned char>(s[k]); };
        if (i + 5 < s.size() && u(i) == 0xED && (u(i + 1) & 0xF0) == 0xA0 && u(i + 3) == 0xED &&
            (u(i + 4) & 0xF0) == 0xB0) {
            char32_t hi = 0xD000 | ((u(i + 1) & 0x3F) << 6) | (u(i + 2) & 0x3F);
            char32_t lo = 0xD000 | ((u(i + 4) & 0x3F) << 6) | (u(i + 5) & 0x3F);
            append_utf8(out, 0x10000 + ((hi - 0xD800) << 10) + (lo - 0xDC00));
            i += 6;
        } else {
            out.push_back(s[i++]);
        }
    }
    return out;
}

}
