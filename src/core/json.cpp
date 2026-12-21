#include "json.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace vg {

static const Json kNull;

long long Json::asInt(long long d) const {
    if (t_ == Int)
        return i_;
    if (t_ == Num)
        return std::isfinite(d_) ? (long long)d_ : d;
    return d;
}

double Json::asNum(double d) const {
    if (t_ == Num)
        return d_;
    if (t_ == Int)
        return (double)i_;
    return d;
}

std::string Json::text(const std::string& d) const {
    if (t_ == Str)
        return s_;
    if (t_ == Int)
        return std::to_string(i_);
    if (t_ == Num) {
        char b[64];
        std::snprintf(b, sizeof b, "%.15g", d_);
        return b;
    }
    if (t_ == Bool)
        return b_ ? "true" : "false";
    return d;
}

bool Json::has(const std::string& k) const {
    if (t_ != Obj)
        return false;
    for (const auto& x : keys_)
        if (x == k)
            return true;
    return false;
}

const Json& Json::operator[](const std::string& k) const {
    if (t_ != Obj)
        return kNull;
    for (size_t i = 0; i < keys_.size(); i++)
        if (keys_[i] == k)
            return vals_[i];
    return kNull;
}

Json& Json::operator[](const std::string& k) {
    if (t_ == Null)
        t_ = Obj;
    if (t_ != Obj) {
        *this = object();
    }
    for (size_t i = 0; i < keys_.size(); i++)
        if (keys_[i] == k)
            return vals_[i];
    keys_.push_back(k);
    vals_.emplace_back();
    return vals_.back();
}

void Json::erase(const std::string& k) {
    if (t_ != Obj)
        return;
    for (size_t i = 0; i < keys_.size(); i++)
        if (keys_[i] == k) {
            keys_.erase(keys_.begin() + (long)i);
            vals_.erase(vals_.begin() + (long)i);
            return;
        }
}

const Json& Json::at(size_t i) const {
    return (t_ == Arr && i < vals_.size()) ? vals_[i] : kNull;
}

Json& Json::push(Json v) {
    if (t_ == Null)
        t_ = Arr;
    if (t_ != Arr)
        *this = array();
    vals_.push_back(std::move(v));
    return vals_.back();
}

bool Json::operator==(const Json& o) const {
    if (isNumber() && o.isNumber())
        return asNum() == o.asNum() && (t_ != Int || o.t_ != Int || i_ == o.i_);
    if (t_ != o.t_)
        return false;
    switch (t_) {
        case Null:
            return true;
        case Bool:
            return b_ == o.b_;
        case Str:
            return s_ == o.s_;
        case Arr:
            return vals_ == o.vals_;
        case Obj:
            return keys_ == o.keys_ && vals_ == o.vals_;
        default:
            return true;
    }
}

std::string jsonQuote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"':
                o += "\\\"";
                break;
            case '\\':
                o += "\\\\";
                break;
            case '\n':
                o += "\\n";
                break;
            case '\r':
                o += "\\r";
                break;
            case '\t':
                o += "\\t";
                break;
            case '\b':
                o += "\\b";
                break;
            case '\f':
                o += "\\f";
                break;
            default:
                if (c < 0x20) {
                    char b[8];
                    std::snprintf(b, sizeof b, "\\u%04x", c);
                    o += b;
                } else
                    o += (char)c;
        }
    }
    return o + "\"";
}

void Json::dumpTo(std::string& out, int indent, int depth) const {
    auto nl = [&](int d) {
        if (indent >= 0) {
            out += '\n';
            out.append((size_t)(indent * d), ' ');
        }
    };
    switch (t_) {
        case Null:
            out += "null";
            break;
        case Bool:
            out += b_ ? "true" : "false";
            break;
        case Int:
            out += std::to_string(i_);
            break;
        case Num: {
            if (!std::isfinite(d_)) {
                out += "null";
                break;
            }
            char b[64];
            if (d_ == std::floor(d_) && std::fabs(d_) < 1e15)
                std::snprintf(b, sizeof b, "%.0f", d_);
            else
                std::snprintf(b, sizeof b, "%.15g", d_);
            // 15 digits can lose the last bit; use 17 when it does not round-trip
            if (std::strtod(b, nullptr) != d_)
                std::snprintf(b, sizeof b, "%.17g", d_);
            out += b;
            break;
        }
        case Str:
            out += jsonQuote(s_);
            break;
        case Arr:
            if (vals_.empty()) {
                out += "[]";
                break;
            }
            out += '[';
            for (size_t i = 0; i < vals_.size(); i++) {
                if (i)
                    out += ',';
                nl(depth + 1);
                vals_[i].dumpTo(out, indent, depth + 1);
            }
            nl(depth);
            out += ']';
            break;
        case Obj:
            if (vals_.empty()) {
                out += "{}";
                break;
            }
            out += '{';
            for (size_t i = 0; i < vals_.size(); i++) {
                if (i)
                    out += ',';
                nl(depth + 1);
                out += jsonQuote(keys_[i]);
                out += indent >= 0 ? ": " : ":";
                vals_[i].dumpTo(out, indent, depth + 1);
            }
            nl(depth);
            out += '}';
            break;
    }
}

std::string Json::dump(int indent) const {
    std::string o;
    dumpTo(o, indent, 0);
    return o;
}

// Parser
namespace {
struct P {
    const char* s;
    const char* e;
    std::string err;
    int depth = 0;

    bool fail(const char* m) {
        if (err.empty())
            err = m;
        return false;
    }

    void ws() {
        while (s < e && (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r'))
            s++;
    }

    static void utf8(std::string& o, unsigned cp) {
        if (cp < 0x80)
            o += (char)cp;
        else if (cp < 0x800) {
            o += (char)(0xC0 | (cp >> 6));
            o += (char)(0x80 | (cp & 63));
        } else if (cp < 0x10000) {
            o += (char)(0xE0 | (cp >> 12));
            o += (char)(0x80 | ((cp >> 6) & 63));
            o += (char)(0x80 | (cp & 63));
        } else {
            o += (char)(0xF0 | (cp >> 18));
            o += (char)(0x80 | ((cp >> 12) & 63));
            o += (char)(0x80 | ((cp >> 6) & 63));
            o += (char)(0x80 | (cp & 63));
        }
    }

    bool hex4(unsigned& v) {
        if (e - s < 4)
            return fail("bad \\u escape");
        v = 0;
        for (int i = 0; i < 4; i++) {
            char c = *s++;
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= (unsigned)(c - 'A' + 10);
            else
                return fail("bad \\u escape");
        }
        return true;
    }

    bool str(std::string& o) {
        // opening quote
        s++;
        while (s < e) {
            unsigned char c = (unsigned char)*s++;
            if (c == '"')
                return true;
            if (c < 0x20)
                return fail("control character in string");
            if (c != '\\') {
                o += (char)c;
                continue;
            }
            if (s >= e)
                break;
            char x = *s++;
            switch (x) {
                case '"':
                    o += '"';
                    break;
                case '\\':
                    o += '\\';
                    break;
                case '/':
                    o += '/';
                    break;
                case 'b':
                    o += '\b';
                    break;
                case 'f':
                    o += '\f';
                    break;
                case 'n':
                    o += '\n';
                    break;
                case 'r':
                    o += '\r';
                    break;
                case 't':
                    o += '\t';
                    break;
                case 'u': {
                    unsigned v;
                    if (!hex4(v))
                        return false;
                    if (v >= 0xD800 && v < 0xDC00) {
                        if (e - s >= 6 && s[0] == '\\' && s[1] == 'u') {
                            s += 2;
                            unsigned lo;
                            if (!hex4(lo))
                                return false;
                            if (lo >= 0xDC00 && lo < 0xE000)
                                v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
                            else
                                v = 0xFFFD;
                        } else
                            v = 0xFFFD;
                    } else if (v >= 0xDC00 && v < 0xE000)
                        v = 0xFFFD;
                    utf8(o, v);
                    break;
                }
                default:
                    return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }

    bool val(Json& out) {
        ws();
        if (s >= e)
            return fail("unexpected end");
        if (++depth > 200)
            return fail("too deeply nested");
        bool ok = val2(out);
        depth--;
        return ok;
    }

    bool lit(const char* w) {
        size_t n = std::strlen(w);
        if ((size_t)(e - s) >= n && std::strncmp(s, w, n) == 0) {
            s += n;
            return true;
        }
        return false;
    }

    bool val2(Json& out) {
        char c = *s;
        if (c == '{') {
            s++;
            out = Json::object();
            ws();
            if (s < e && *s == '}') {
                s++;
                return true;
            }
            for (;;) {
                ws();
                if (s >= e || *s != '"')
                    return fail("expected a key");
                std::string k;
                if (!str(k))
                    return false;
                ws();
                if (s >= e || *s != ':')
                    return fail("expected ':'");
                s++;
                Json v;
                if (!val(v))
                    return false;
                out[k] = std::move(v);
                ws();
                if (s < e && *s == ',') {
                    s++;
                    continue;
                }
                if (s < e && *s == '}') {
                    s++;
                    return true;
                }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            s++;
            out = Json::array();
            ws();
            if (s < e && *s == ']') {
                s++;
                return true;
            }
            for (;;) {
                Json v;
                if (!val(v))
                    return false;
                out.push(std::move(v));
                ws();
                if (s < e && *s == ',') {
                    s++;
                    continue;
                }
                if (s < e && *s == ']') {
                    s++;
                    return true;
                }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') {
            std::string v;
            if (!str(v))
                return false;
            out = Json(std::move(v));
            return true;
        }
        if (lit("true")) {
            out = Json(true);
            return true;
        }
        if (lit("false")) {
            out = Json(false);
            return true;
        }
        if (lit("null")) {
            out = Json();
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const char* b = s;
            bool isInt = true;
            if (*s == '-')
                s++;
            if (s >= e || !(*s >= '0' && *s <= '9'))
                return fail("bad number");
            if (*s == '0')
                s++;
            else
                while (s < e && *s >= '0' && *s <= '9')
                    s++;
            if (s < e && *s == '.') {
                isInt = false;
                s++;
                if (s >= e || !(*s >= '0' && *s <= '9'))
                    return fail("bad number");
                while (s < e && *s >= '0' && *s <= '9')
                    s++;
            }
            if (s < e && (*s == 'e' || *s == 'E')) {
                isInt = false;
                s++;
                if (s < e && (*s == '+' || *s == '-'))
                    s++;
                if (s >= e || !(*s >= '0' && *s <= '9'))
                    return fail("bad number");
                while (s < e && *s >= '0' && *s <= '9')
                    s++;
            }
            std::string num(b, s);
            if (isInt && num.size() <= 18) {
                out = Json((long long)std::strtoll(num.c_str(), nullptr, 10));
                return true;
            }
            out = Json(std::strtod(num.c_str(), nullptr));
            return true;
        }
        return fail("unexpected character");
    }
};

// namespace
}  // namespace

Json Json::parse(const std::string& text, std::string* err) {
    const char* b = text.data();
    const char* e = b + text.size();
    // BOM
    if (e - b >= 3 && (unsigned char)b[0] == 0xEF && (unsigned char)b[1] == 0xBB &&
        (unsigned char)b[2] == 0xBF)
        b += 3;
    P p{b, e, {}};
    Json out;
    if (!p.val(out)) {
        if (err)
            *err = p.err;
        return Json();
    }
    p.ws();
    if (p.s != p.e) {
        if (err)
            *err = "extra text after the value";
        return Json();
    }
    if (err)
        err->clear();
    return out;
}

// namespace vg
}  // namespace vg
