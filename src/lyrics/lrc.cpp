#include "lyrics/lrc.h"

#include <algorithm>

#include "core/text.h"

namespace ly {

static bool match_stamp(std::string_view s, size_t i, size_t& end, int& ms) {
    if (s[i] != '[') return false;
    size_t p = i + 1;
    auto digits = [&](size_t lo, size_t hi, int& v) {
        size_t st = p;
        v = 0;
        while (p < s.size() && p - st < hi && s[p] >= '0' && s[p] <= '9') v = v * 10 + (s[p++] - '0');
        return p - st >= lo;
    };
    int mm, ss, frac = 0;
    if (!digits(1, 3, mm)) return false;
    if (p >= s.size() || s[p] != ':') return false;
    ++p;
    size_t ss_start = p;
    if (!digits(2, 2, ss)) return false;
    (void)ss_start;
    int extra = 0;
    if (p < s.size() && (s[p] == '.' || s[p] == ':')) {
        size_t save = p;
        ++p;
        size_t st = p;
        if (digits(1, 3, frac)) {
            size_t nd = p - st;
            extra = frac * (nd == 1 ? 100 : nd == 2 ? 10 : 1);
        } else {
            p = save;
        }
    }
    if (p >= s.size() || s[p] != ']') return false;
    end = p + 1;
    ms = (mm * 60 + ss) * 1000 + extra;
    return true;
}

Lines parse_lrc(std::string_view text) {
    Lines out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find_first_of("\r\n", start);
        std::string_view raw = text.substr(start, nl == std::string_view::npos ? std::string_view::npos : nl - start);
        std::vector<int> stamps;
        size_t last_end = 0;
        for (size_t i = 0; i < raw.size();) {
            size_t e;
            int ms;
            if (raw[i] == '[' && match_stamp(raw, i, e, ms)) {
                stamps.push_back(ms);
                last_end = e;
                i = e;
            } else {
                ++i;
            }
        }
        if (!stamps.empty()) {
            std::string lyric = trim(raw.substr(last_end));
            for (int ms : stamps) out.push_back({ms, lyric});
        }
        if (nl == std::string_view::npos) break;
        start = nl + 1;
        if (text[nl] == '\r' && start < text.size() && text[start] == '\n') ++start;
    }
    std::stable_sort(out.begin(), out.end(), [](const LyricLine& a, const LyricLine& b) { return a.ms < b.ms; });
    return out;
}

namespace {

struct PairRule {
    std::u32string open, excl, close;
    size_t min_inner;
};

const std::vector<PairRule>& bracket_rules() {
    static const std::vector<PairRule> r = {
        {U"(", U"()", U")", 0},
        {U"[", U"[]", U"]", 0},
        {U"{", U"{}", U"}", 0},
        {U"<", U"<>", U">", 1},
    };
    return r;
}

const std::vector<PairRule>& quote_rules() {
    static const std::vector<PairRule> r = {
        {U"\"", U"\"", U"\"", 0},
        {U"“", U"“”", U"”", 0},
        {U"„", U"“”", U"“”", 0},
        {U"«", U"«»", U"»", 0},
        {U"‹", U"‹›", U"›", 0},
        {U"”", U"”", U"”", 0},
    };
    return r;
}

bool in(const std::u32string& set, char32_t c) { return set.find(c) != std::u32string::npos; }

bool sub_pair(std::u32string& s, const PairRule& r) {
    std::u32string out;
    bool changed = false;
    size_t i = 0;
    while (i < s.size()) {
        if (in(r.open, s[i])) {
            size_t j = i + 1;
            while (j < s.size() && !in(r.excl, s[j])) ++j;
            if (j < s.size() && in(r.close, s[j]) && j - i - 1 >= r.min_inner) {
                out.push_back(U' ');
                i = j + 1;
                changed = true;
                continue;
            }
        }
        out.push_back(s[i++]);
    }
    if (changed) s = std::move(out);
    return changed;
}

bool sub_stars(std::u32string& s) {
    std::u32string out;
    bool changed = false;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == U'*' && (i == 0 || !is_word(s[i - 1]))) {
            size_t j = i + 1;
            while (j < s.size() && s[j] != U'*') ++j;
            if (j < s.size() && j > i + 1 && (j + 1 >= s.size() || !is_word(s[j + 1]))) {
                out.push_back(U' ');
                i = j + 1;
                changed = true;
                continue;
            }
        }
        out.push_back(s[i++]);
    }
    if (changed) s = std::move(out);
    return changed;
}

void strip_pairs(std::u32string& s, const std::vector<PairRule>& rules, bool stars) {
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto& r : rules) changed |= sub_pair(s, r);
        if (stars) changed |= sub_stars(s);
    }
}

bool is_opener(char32_t c) { return c == U'(' || c == U'[' || c == U'{'; }
bool is_closer(char32_t c) { return c == U')' || c == U']' || c == U'}'; }

}

std::string clean_line(std::string_view text, bool brackets, bool quotes) {
    std::u32string s = to_u32(text);
    if (brackets) {
        strip_pairs(s, bracket_rules(), true);
        size_t last_close = std::u32string::npos;
        for (size_t i = 0; i < s.size(); ++i)
            if (is_closer(s[i])) last_close = i;
        size_t from = last_close == std::u32string::npos ? 0 : last_close + 1;
        for (size_t i = from; i < s.size(); ++i) {
            if (is_opener(s[i])) {
                s.resize(i);
                break;
            }
        }
        size_t first_open = s.size();
        for (size_t i = 0; i < s.size(); ++i)
            if (is_opener(s[i])) {
                first_open = i;
                break;
            }
        size_t cut = std::u32string::npos;
        for (size_t i = 0; i < first_open; ++i)
            if (is_closer(s[i])) cut = i;
        if (cut != std::u32string::npos) s.erase(0, cut + 1);
    }
    if (quotes) {
        strip_pairs(s, quote_rules(), false);
        static const std::u32string stray = U"\"“”„«»‹›";
        std::u32string o;
        for (char32_t c : s)
            if (!in(stray, c)) o.push_back(c);
        s = std::move(o);
    }
    std::u32string o;
    bool ws = false;
    for (char32_t c : s) {
        if (is_space(c)) {
            if (!ws) o.push_back(U' ');
            ws = true;
        } else {
            o.push_back(c);
            ws = false;
        }
    }
    std::u32string p;
    for (size_t i = 0; i < o.size(); ++i) {
        if (o[i] == U' ' && i + 1 < o.size() && std::u32string_view(U",.;:!?").find(o[i + 1]) != std::u32string_view::npos)
            continue;
        p.push_back(o[i]);
    }
    size_t a = 0;
    while (a < p.size() && (is_space(p[a]) || std::u32string_view(U",;:-–—").find(p[a]) != std::u32string_view::npos))
        ++a;
    return from_u32(trim32(std::u32string_view(p).substr(a)));
}

Lines clean_lyrics(const Lines& lines, bool brackets, bool quotes) {
    if (!(brackets || quotes)) return lines;
    Lines out;
    for (auto& l : lines) {
        std::string st = trim(l.text);
        if (st.empty()) {
            out.push_back({l.ms, ""});
            continue;
        }
        std::string cleaned = clean_line(l.text, brackets, quotes);
        if (cleaned == st || has_word_char(cleaned)) out.push_back({l.ms, cleaned});
    }
    return out;
}

LyricsPtr prepare_lyrics(const Lines& raw, bool brackets, bool quotes) {
    if (raw.empty()) return nullptr;
    Lines lines = clean_lyrics(raw, brackets, quotes);
    auto p = std::make_shared<Prepared>();
    for (size_t i = 0; i < lines.size(); ++i) {
        p->starts.push_back(lines[i].ms);
        p->texts.push_back(lines[i].text);
        if (!trim(lines[i].text).empty()) p->ne.push_back(static_cast<int>(i));
    }
    if (p->ne.empty()) return nullptr;
    return p;
}

int bisect_right(const std::vector<int>& v, double x) {
    return static_cast<int>(std::upper_bound(v.begin(), v.end(), x, [](double a, int b) { return a < b; }) - v.begin());
}
int bisect_left(const std::vector<int>& v, double x) {
    return static_cast<int>(std::lower_bound(v.begin(), v.end(), x, [](int a, double b) { return a < b; }) - v.begin());
}

Composed compose(const Prepared& p, double t_ms, int n, std::string_view mode, int limit) {
    const auto& texts = p.texts;
    const auto& ne = p.ne;
    Composed out;
    int i = bisect_right(p.starts, t_ms) - 1;
    if (i < 0) {
        out.next = ne.empty() ? "" : trim(texts[ne[0]]);
        return out;
    }
    if (trim(texts[i]).empty()) {
        int k = bisect_right(ne, i);
        out.text = std::string(NOTE);
        out.next = k < static_cast<int>(ne.size()) ? trim(texts[ne[k]]) : "";
        return out;
    }
    std::vector<std::string> items;
    if (mode == "blocks") {
        int pidx = bisect_left(ne, i);
        int g = pidx / n;
        for (int k = g * n; k < g * n + n && k < static_cast<int>(ne.size()); ++k) items.push_back(trim(texts[ne[k]]));
        int after = g * n + n;
        out.next = after < static_cast<int>(ne.size()) ? trim(texts[ne[after]]) : "";
    } else {
        int k = i;
        while (k < static_cast<int>(texts.size()) && !trim(texts[k]).empty() && static_cast<int>(items.size()) < n) {
            items.push_back(trim(texts[k]));
            ++k;
        }
        int j = bisect_left(ne, k);
        out.next = j < static_cast<int>(ne.size()) ? trim(texts[ne[j]]) : "";
    }
    std::string text = join(items, SEP);
    while (static_cast<int>(u8len(text)) > limit && items.size() > 1) {
        items.pop_back();
        text = join(items, SEP);
    }
    if (static_cast<int>(u8len(text)) > limit) text = u8_head(text, static_cast<size_t>(limit - 1)) + "\xE2\x80\xA6";
    out.text = text;
    return out;
}

std::string norm(std::string_view in) {
    std::u32string s = to_u32(lower(in));
    {
        std::u32string o;
        size_t i = 0;
        while (i < s.size()) {
            char32_t c = s[i];
            if (c == U'(' || c == U'[') {
                size_t j = s.find(c == U'(' ? U')' : U']', i + 1);
                if (j != std::u32string::npos) {
                    o.push_back(U' ');
                    i = j + 1;
                    continue;
                }
            }
            o.push_back(s[i++]);
        }
        s = std::move(o);
    }
    static const char32_t* words[] = {U"remaster", U"version", U"edit", U"mono", U"stereo", U"live", U"radio", U"mix"};
    for (size_t i = 0; i + 2 < s.size(); ++i) {
        if (is_space(s[i]) && (s[i + 1] == U'-' || s[i + 1] == U'–' || s[i + 1] == U'—') && is_space(s[i + 2])) {
            std::u32string_view rest = std::u32string_view(s).substr(i + 3);
            bool hit = false;
            for (auto w : words)
                if (rest.find(w) != std::u32string_view::npos) hit = true;
            if (hit) {
                s.resize(i);
                break;
            }
        }
    }
    for (char32_t& c : s)
        if (!is_word(c) && !is_space(c)) c = U' ';
    return trim(collapse_ws(from_u32(s)));
}

std::string first_artist(std::string_view artist) {
    size_t p = artist.find_first_of(",;&");
    return trim(artist.substr(0, p));
}

}
