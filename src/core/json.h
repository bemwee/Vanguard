// json.h - a small JSON value type (parse + dump). Objects keep insertion order.
#pragma once
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>
#include <utility>

namespace vg {

class Json {
public:
    enum Type { Null, Bool, Int, Num, Str, Arr, Obj };

    Json() = default;

    Json(std::nullptr_t) {}

    Json(bool v) : t_(Bool), b_(v) {}

    Json(int v) : t_(Int), i_(v) {}

    Json(unsigned v) : t_(Int), i_(v) {}

    Json(long v) : t_(Int), i_(v) {}

    Json(long long v) : t_(Int), i_(v) {}

    Json(unsigned long v) : t_(Int), i_((long long)v) {}

    Json(unsigned long long v) : t_(Int), i_((long long)v) {}

    Json(double v) : t_(Num), d_(v) {}

    Json(const char* v) : t_(Str), s_(v ? v : "") {}

    Json(std::string v) : t_(Str), s_(std::move(v)) {}

    static Json array() {
        Json j;
        j.t_ = Arr;
        return j;
    }

    static Json object() {
        Json j;
        j.t_ = Obj;
        return j;
    }

    Type type() const { return t_; }

    bool isNull() const { return t_ == Null; }

    bool isBool() const { return t_ == Bool; }

    bool isNumber() const { return t_ == Int || t_ == Num; }

    bool isInt() const { return t_ == Int; }

    bool isStr() const { return t_ == Str; }

    bool isArr() const { return t_ == Arr; }

    bool isObj() const { return t_ == Obj; }

    bool asBool(bool d = false) const { return t_ == Bool ? b_ : d; }

    long long asInt(long long d = 0) const;
    double asNum(double d = 0) const;

    /// the string, or `d` if this is not a string (numbers are NOT converted)
    std::string asStr(const std::string& d = std::string()) const { return t_ == Str ? s_ : d; }

    /// string or number written out as text (handy for ids that may arrive either way)
    std::string text(const std::string& d = std::string()) const;

    // Objects
    bool has(const std::string& k) const;
    // missing -> a shared null
    const Json& operator[](const std::string& k) const;

    const Json& operator[](const char* k) const { return (*this)[std::string(k)]; }

    // creates (turns null into an object)
    Json& operator[](const std::string& k);

    Json& operator[](const char* k) { return (*this)[std::string(k)]; }

    void erase(const std::string& k);

    const std::vector<std::string>& keys() const { return keys_; }

    const std::vector<Json>& values() const { return vals_; }

    // Arrays
    size_t size() const { return (t_ == Arr || t_ == Obj) ? vals_.size() : 0; }

    // out of range -> a shared null
    const Json& at(size_t i) const;
    // turns null into an array
    Json& push(Json v);

    const std::vector<Json>& arr() const { return vals_; }

    std::vector<Json>& arrMut() { return vals_; }

    /// indent < 0: compact; otherwise pretty-printed with that many spaces
    std::string dump(int indent = -1) const;
    /// parse; on error returns null and fills *err (if given)
    static Json parse(const std::string& text, std::string* err = nullptr);

    bool operator==(const Json& o) const;

    bool operator!=(const Json& o) const { return !(*this == o); }

private:
    void dumpTo(std::string& out, int indent, int depth) const;
    Type t_ = Null;
    bool b_ = false;
    long long i_ = 0;
    double d_ = 0;
    std::string s_;
    std::vector<std::string> keys_;
    std::vector<Json> vals_;
};

std::string jsonQuote(const std::string& s);

/// quick builders:  jobj({{"a", 1}, {"b", "x"}})  and  jarr({1, 2, 3})
inline Json jobj(std::initializer_list<std::pair<const char*, Json>> kv) {
    Json o = Json::object();
    for (const auto& p : kv)
        o[p.first] = p.second;
    return o;
}

inline Json jarr(std::initializer_list<Json> v) {
    Json a = Json::array();
    for (const auto& x : v)
        a.push(x);
    return a;
}

// namespace vg
}  // namespace vg
