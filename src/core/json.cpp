#include "core/json.h"

#include <charconv>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace ly {

struct JsonObject {
    std::vector<Json::Item> items;
    mutable std::unordered_map<std::string, size_t> idx;
    mutable bool idx_ok = false;

    const Json::Item* find(std::string_view key) const {
        if (items.size() < 24) {
            for (auto& it : items)
                if (it.first == key) return &it;
            return nullptr;
        }
        if (!idx_ok) {
            idx.clear();
            idx.reserve(items.size() * 2);
            for (size_t i = 0; i < items.size(); ++i) idx[items[i].first] = i;
            idx_ok = true;
        }
        auto f = idx.find(std::string(key));
        return f == idx.end() ? nullptr : &items[f->second];
    }
    Json::Item* find(std::string_view key) {
        return const_cast<Json::Item*>(static_cast<const JsonObject*>(this)->find(key));
    }
    Json& insert(std::string_view key) {
        items.emplace_back(std::string(key), Json());
        if (idx_ok) idx[items.back().first] = items.size() - 1;
        return items.back().second;
    }
    bool erase(std::string_view key) {
        for (size_t i = 0; i < items.size(); ++i) {
            if (items[i].first == key) {
                items.erase(items.begin() + static_cast<ptrdiff_t>(i));
                idx_ok = false;
                return true;
            }
        }
        return false;
    }
};

void JsonObjectDeleter::operator()(JsonObject* p) const noexcept { delete p; }

static const Json kNull;
static const std::string kEmpty;
static const std::vector<Json::Item> kNoItems;
static const Json::Array kNoArray;

Json::Json(Array v) : t_(Type::Array), a_(std::make_unique<Array>(std::move(v))) {}

Json::Json(const Json& o) : t_(o.t_), b_(o.b_), i_(o.i_), d_(o.d_), s_(o.s_) {
    if (o.a_) a_ = std::make_unique<Array>(*o.a_);
    if (o.o_) {
        o_.reset(new JsonObject());
        o_->items = o.o_->items;
    }
}
Json::Json(Json&& o) noexcept
    : t_(o.t_), b_(o.b_), i_(o.i_), d_(o.d_), s_(std::move(o.s_)), a_(std::move(o.a_)), o_(std::move(o.o_)) {
    o.t_ = Type::Null;
}
Json& Json::operator=(const Json& o) {
    if (this != &o) {
        Json tmp(o);
        *this = std::move(tmp);
    }
    return *this;
}
Json& Json::operator=(Json&& o) noexcept {
    if (this != &o) {
        t_ = o.t_;
        b_ = o.b_;
        i_ = o.i_;
        d_ = o.d_;
        s_ = std::move(o.s_);
        a_ = std::move(o.a_);
        o_ = std::move(o.o_);
        o.t_ = Type::Null;
    }
    return *this;
}
Json::~Json() = default;

Json Json::array() {
    Json j;
    j.t_ = Type::Array;
    j.a_ = std::make_unique<Array>();
    return j;
}
Json Json::object() {
    Json j;
    j.t_ = Type::Object;
    j.o_.reset(new JsonObject());
    return j;
}

bool Json::truthy() const {
    switch (t_) {
        case Type::Null: return false;
        case Type::Bool: return b_;
        case Type::Int: return i_ != 0;
        case Type::Double: return d_ != 0.0;
        case Type::String: return !s_.empty();
        case Type::Array: return a_ && !a_->empty();
        case Type::Object: return o_ && !o_->items.empty();
    }
    return false;
}

bool Json::as_bool(bool def) const {
    switch (t_) {
        case Type::Bool: return b_;
        case Type::Int: return i_ != 0;
        case Type::Double: return d_ != 0.0;
        case Type::Null: return def;
        default: return truthy();
    }
}
int64_t Json::as_int(int64_t def) const {
    switch (t_) {
        case Type::Int: return i_;
        case Type::Double: return std::isfinite(d_) ? static_cast<int64_t>(d_) : def;
        case Type::Bool: return b_ ? 1 : 0;
        case Type::String: {
            int64_t v = 0;
            auto r = std::from_chars(s_.data(), s_.data() + s_.size(), v);
            return r.ec == std::errc() ? v : def;
        }
        default: return def;
    }
}
double Json::as_num(double def) const {
    switch (t_) {
        case Type::Int: return static_cast<double>(i_);
        case Type::Double: return d_;
        case Type::Bool: return b_ ? 1.0 : 0.0;
        case Type::String: {
            try {
                size_t used = 0;
                double v = std::stod(s_, &used);
                return used ? v : def;
            } catch (...) {
                return def;
            }
        }
        default: return def;
    }
}
const std::string& Json::as_str() const { return t_ == Type::String ? s_ : kEmpty; }
std::string Json::str(std::string_view def) const { return t_ == Type::String ? s_ : std::string(def); }

Json& Json::operator[](std::string_view key) {
    if (t_ != Type::Object) *this = object();
    if (auto* it = o_->find(key)) return it->second;
    return o_->insert(key);
}
const Json& Json::operator[](std::string_view key) const {
    const Json* f = find(key);
    return f ? *f : kNull;
}
Json* Json::find(std::string_view key) {
    if (t_ != Type::Object) return nullptr;
    auto* it = o_->find(key);
    return it ? &it->second : nullptr;
}
const Json* Json::find(std::string_view key) const {
    if (t_ != Type::Object) return nullptr;
    auto* it = o_->find(key);
    return it ? &it->second : nullptr;
}
bool Json::erase(std::string_view key) { return t_ == Type::Object && o_->erase(key); }
std::vector<Json::Item>& Json::items() {
    if (t_ != Type::Object) *this = object();
    return o_->items;
}
const std::vector<Json::Item>& Json::items() const { return t_ == Type::Object ? o_->items : kNoItems; }

std::string Json::get_str(std::string_view key, std::string_view def) const {
    const Json* f = find(key);
    return f && f->is_string() ? f->s_ : std::string(def);
}
int64_t Json::get_int(std::string_view key, int64_t def) const {
    const Json* f = find(key);
    return f && (f->is_number() || f->is_bool()) ? f->as_int(def) : def;
}
double Json::get_num(std::string_view key, double def) const {
    const Json* f = find(key);
    return f && (f->is_number() || f->is_bool()) ? f->as_num(def) : def;
}
bool Json::get_bool(std::string_view key, bool def) const {
    const Json* f = find(key);
    return f && !f->is_null() ? f->truthy() : def;
}

Json& Json::operator[](size_t i) {
    if (t_ != Type::Array) *this = array();
    if (i >= a_->size()) a_->resize(i + 1);
    return (*a_)[i];
}
const Json& Json::operator[](size_t i) const {
    if (t_ != Type::Array || i >= a_->size()) return kNull;
    return (*a_)[i];
}
void Json::push_back(Json v) {
    if (t_ != Type::Array) *this = array();
    a_->push_back(std::move(v));
}
Json::Array& Json::arr() {
    if (t_ != Type::Array) *this = array();
    return *a_;
}
const Json::Array& Json::arr() const { return t_ == Type::Array ? *a_ : kNoArray; }

size_t Json::size() const {
    if (t_ == Type::Array) return a_->size();
    if (t_ == Type::Object) return o_->items.size();
    if (t_ == Type::String) return s_.size();
    return 0;
}

bool Json::operator==(const Json& o) const {
    if (is_number() && o.is_number()) {
        if (t_ == Type::Int && o.t_ == Type::Int) return i_ == o.i_;
        return as_num() == o.as_num();
    }
    if (t_ != o.t_) return false;
    switch (t_) {
        case Type::Null: return true;
        case Type::Bool: return b_ == o.b_;
        case Type::String: return s_ == o.s_;
        case Type::Array: return *a_ == *o.a_;
        case Type::Object: {
            if (o_->items.size() != o.o_->items.size()) return false;
            for (auto& [k, v] : o_->items) {
                const Json* f = o.find(k);
                if (!f || !(*f == v)) return false;
            }
            return true;
        }
        default: return false;
    }
}

void json_quote(std::string& out, std::string_view s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
}

static void newline(std::string& out, int indent, int level) {
    out.push_back('\n');
    out.append(static_cast<size_t>(indent * level), ' ');
}

void Json::dump_to(std::string& out, int indent, int level) const {
    switch (t_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += b_ ? "true" : "false"; break;
        case Type::Int: out += std::to_string(i_); break;
        case Type::Double: {
            if (!std::isfinite(d_)) {
                out += "null";
                break;
            }
            char buf[64];
            auto r = std::to_chars(buf, buf + sizeof buf, d_);
            std::string_view v(buf, static_cast<size_t>(r.ptr - buf));
            out += v;
            if (v.find_first_of(".eE") == std::string_view::npos) out += ".0";
            break;
        }
        case Type::String: json_quote(out, s_); break;
        case Type::Array: {
            if (a_->empty()) {
                out += "[]";
                break;
            }
            out.push_back('[');
            bool first = true;
            for (auto& v : *a_) {
                if (!first) out += indent >= 0 ? "," : ",";
                first = false;
                if (indent >= 0) newline(out, indent, level + 1);
                v.dump_to(out, indent, level + 1);
            }
            if (indent >= 0) newline(out, indent, level);
            out.push_back(']');
            break;
        }
        case Type::Object: {
            if (o_->items.empty()) {
                out += "{}";
                break;
            }
            out.push_back('{');
            bool first = true;
            for (auto& [k, v] : o_->items) {
                if (!first) out.push_back(',');
                first = false;
                if (indent >= 0) newline(out, indent, level + 1);
                json_quote(out, k);
                out += indent >= 0 ? ": " : ":";
                v.dump_to(out, indent, level + 1);
            }
            if (indent >= 0) newline(out, indent, level);
            out.push_back('}');
            break;
        }
    }
}

std::string Json::dump(int indent) const {
    std::string out;
    dump_to(out, indent, 0);
    return out;
}

namespace {

struct Parser {
    std::string_view s;
    size_t p = 0;
    int depth = 0;

    [[noreturn]] void fail(const char* what) const {
        throw JsonError(std::string("JSON: ") + what + " at " + std::to_string(p));
    }
    void ws() {
        while (p < s.size() && (s[p] == ' ' || s[p] == '\n' || s[p] == '\r' || s[p] == '\t')) ++p;
    }
    bool lit(const char* w) {
        size_t n = std::strlen(w);
        if (s.substr(p, n) == w) {
            p += n;
            return true;
        }
        return false;
    }
    static void put_utf8(std::string& out, uint32_t cp) {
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
    uint32_t hex4() {
        if (p + 4 > s.size()) fail("bad \\u escape");
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s[p++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
            else fail("bad hex digit");
        }
        return v;
    }
    std::string string() {
        ++p;
        std::string out;
        while (true) {
            if (p >= s.size()) fail("unterminated string");
            char c = s[p++];
            if (c == '"') break;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (p >= s.size()) fail("bad escape");
            char e = s[p++];
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = hex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (p + 6 <= s.size() && s[p] == '\\' && s[p + 1] == 'u') {
                            size_t save = p;
                            p += 2;
                            uint32_t lo = hex4();
                            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            } else {
                                p = save;
                                cp = 0xFFFD;
                            }
                        } else {
                            cp = 0xFFFD;
                        }
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        cp = 0xFFFD;
                    }
                    put_utf8(out, cp);
                    break;
                }
                default: fail("bad escape");
            }
        }
        return out;
    }
    Json number() {
        size_t start = p;
        bool flt = false;
        if (s[p] == '-') ++p;
        while (p < s.size()) {
            char c = s[p];
            if (c >= '0' && c <= '9') {
                ++p;
            } else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') {
                flt = true;
                ++p;
            } else {
                break;
            }
        }
        std::string_view tok = s.substr(start, p - start);
        if (tok.empty() || tok == "-") fail("bad number");
        if (!flt) {
            int64_t v = 0;
            auto r = std::from_chars(tok.data(), tok.data() + tok.size(), v);
            if (r.ec == std::errc() && r.ptr == tok.data() + tok.size()) return Json(v);
        }
        double d = 0;
        auto r = std::from_chars(tok.data(), tok.data() + tok.size(), d);
        if (r.ec != std::errc()) fail("bad number");
        return Json(d);
    }
    Json value() {
        ws();
        if (p >= s.size()) fail("unexpected end");
        if (++depth > 200) fail("too deep");
        Json out;
        char c = s[p];
        if (c == '{') {
            ++p;
            out = Json::object();
            ws();
            if (p < s.size() && s[p] == '}') {
                ++p;
            } else {
                while (true) {
                    ws();
                    if (p >= s.size() || s[p] != '"') fail("expected key");
                    std::string key = string();
                    ws();
                    if (p >= s.size() || s[p] != ':') fail("expected ':'");
                    ++p;
                    Json v = value();
                    out[key] = std::move(v);
                    ws();
                    if (p < s.size() && s[p] == ',') {
                        ++p;
                        continue;
                    }
                    if (p < s.size() && s[p] == '}') {
                        ++p;
                        break;
                    }
                    fail("expected ',' or '}'");
                }
            }
        } else if (c == '[') {
            ++p;
            out = Json::array();
            ws();
            if (p < s.size() && s[p] == ']') {
                ++p;
            } else {
                while (true) {
                    out.push_back(value());
                    ws();
                    if (p < s.size() && s[p] == ',') {
                        ++p;
                        continue;
                    }
                    if (p < s.size() && s[p] == ']') {
                        ++p;
                        break;
                    }
                    fail("expected ',' or ']'");
                }
            }
        } else if (c == '"') {
            out = Json(string());
        } else if (c == 't') {
            if (!lit("true")) fail("bad literal");
            out = Json(true);
        } else if (c == 'f') {
            if (!lit("false")) fail("bad literal");
            out = Json(false);
        } else if (c == 'n') {
            if (!lit("null")) fail("bad literal");
        } else if (c == 'N') {
            if (!lit("NaN")) fail("bad literal");
            out = Json(std::nan(""));
        } else if (c == 'I') {
            if (!lit("Infinity")) fail("bad literal");
            out = Json(HUGE_VAL);
        } else if (c == '-' && s.substr(p, 9) == "-Infinity") {
            p += 9;
            out = Json(-HUGE_VAL);
        } else {
            out = number();
        }
        --depth;
        return out;
    }
};

}

Json Json::parse(std::string_view text) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF)
        text.remove_prefix(3);
    Parser ps{text};
    Json v = ps.value();
    ps.ws();
    if (ps.p != text.size()) ps.fail("extra data");
    return v;
}

bool Json::try_parse(std::string_view text, Json& out) {
    try {
        out = parse(text);
        return true;
    } catch (...) {
        return false;
    }
}

}
