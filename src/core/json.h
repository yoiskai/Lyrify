#pragma once
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ly {

class JsonError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct JsonObject;
struct JsonObjectDeleter {
    void operator()(JsonObject* p) const noexcept;
};

class Json {
public:
    enum class Type { Null, Bool, Int, Double, String, Array, Object };
    using Array = std::vector<Json>;
    using Item = std::pair<std::string, Json>;

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool v) : t_(Type::Bool), b_(v) {}
    Json(int v) : t_(Type::Int), i_(v) {}
    Json(unsigned v) : t_(Type::Int), i_(v) {}
    Json(long v) : t_(Type::Int), i_(v) {}
    Json(long long v) : t_(Type::Int), i_(v) {}
    Json(unsigned long long v) : t_(Type::Int), i_(static_cast<int64_t>(v)) {}
    Json(double v) : t_(Type::Double), d_(v) {}
    Json(const char* v) : t_(Type::String), s_(v ? v : "") {}
    Json(std::string v) : t_(Type::String), s_(std::move(v)) {}
    Json(std::string_view v) : t_(Type::String), s_(v) {}
    Json(Array v);

    Json(const Json& o);
    Json(Json&& o) noexcept;
    Json& operator=(const Json& o);
    Json& operator=(Json&& o) noexcept;
    ~Json();

    static Json array();
    static Json object();
    static Json parse(std::string_view text);
    static bool try_parse(std::string_view text, Json& out);

    Type type() const { return t_; }
    bool is_null() const { return t_ == Type::Null; }
    bool is_bool() const { return t_ == Type::Bool; }
    bool is_int() const { return t_ == Type::Int; }
    bool is_double() const { return t_ == Type::Double; }
    bool is_number() const { return t_ == Type::Int || t_ == Type::Double; }
    bool is_string() const { return t_ == Type::String; }
    bool is_array() const { return t_ == Type::Array; }
    bool is_object() const { return t_ == Type::Object; }

    bool truthy() const;

    bool as_bool(bool def = false) const;
    int64_t as_int(int64_t def = 0) const;
    double as_num(double def = 0.0) const;
    const std::string& as_str() const;
    std::string str(std::string_view def = "") const;

    Json& operator[](std::string_view key);
    const Json& operator[](std::string_view key) const;
    const Json& operator[](const char* key) const { return (*this)[std::string_view(key)]; }
    Json& operator[](const char* key) { return (*this)[std::string_view(key)]; }
    Json* find(std::string_view key);
    const Json* find(std::string_view key) const;
    bool contains(std::string_view key) const { return find(key) != nullptr; }
    bool erase(std::string_view key);
    void set(std::string_view key, Json v) { (*this)[key] = std::move(v); }
    std::vector<Item>& items();
    const std::vector<Item>& items() const;
    std::string get_str(std::string_view key, std::string_view def = "") const;
    int64_t get_int(std::string_view key, int64_t def = 0) const;
    double get_num(std::string_view key, double def = 0.0) const;
    bool get_bool(std::string_view key, bool def = false) const;

    Json& operator[](size_t i);
    const Json& operator[](size_t i) const;
    Json& operator[](int i) { return (*this)[static_cast<size_t>(i)]; }
    const Json& operator[](int i) const { return (*this)[static_cast<size_t>(i)]; }
    void push_back(Json v);
    Array& arr();
    const Array& arr() const;

    size_t size() const;
    bool empty() const { return size() == 0; }

    std::string dump(int indent = -1) const;
    bool operator==(const Json& o) const;
    bool operator!=(const Json& o) const { return !(*this == o); }

private:
    void dump_to(std::string& out, int indent, int level) const;
    Type t_ = Type::Null;
    bool b_ = false;
    int64_t i_ = 0;
    double d_ = 0.0;
    std::string s_;
    std::unique_ptr<Array> a_;
    std::unique_ptr<JsonObject, JsonObjectDeleter> o_;
};

void json_quote(std::string& out, std::string_view s);

}
