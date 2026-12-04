#include "drugie/core/Json.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace drugie::core::json {

// ---- Value accessors -------------------------------------------------------------

std::int64_t Value::asInt(std::int64_t fallback) const {
    if (auto p = std::get_if<std::int64_t>(&data_)) return *p;
    if (auto p = std::get_if<double>(&data_)) return static_cast<std::int64_t>(*p);
    return fallback;
}

double Value::asDouble(double fallback) const {
    if (auto p = std::get_if<double>(&data_)) return *p;
    if (auto p = std::get_if<std::int64_t>(&data_)) return static_cast<double>(*p);
    return fallback;
}

const std::string& Value::asString() const {
    static const std::string empty;
    auto p = std::get_if<std::string>(&data_);
    return p ? *p : empty;
}

const Array& Value::asArray() const {
    static const Array empty;
    auto p = std::get_if<std::shared_ptr<Array>>(&data_);
    return p ? **p : empty;
}

const Object& Value::asObject() const {
    static const Object empty;
    auto p = std::get_if<std::shared_ptr<Object>>(&data_);
    return p ? **p : empty;
}

const Value& Value::operator[](const std::string& key) const {
    static const Value null;
    const Object& o = asObject();
    auto it = o.find(key);
    return it == o.end() ? null : it->second;
}

bool Value::has(const std::string& key) const { return asObject().count(key) > 0; }

// ---- parser -------------------------------------------------------------------------

namespace {

class Parser {
public:
    explicit Parser(std::string_view s) : s_(s) {}

    Result<Value> run() {
        skipWs();
        Value v;
        if (!parseValue(v, 0)) return fail();
        skipWs();
        if (pos_ != s_.size()) {
            err_ = "trailing characters";
            return fail();
        }
        return v;
    }

private:
    static constexpr int kMaxDepth = 256;

    Error fail() const {
        return makeError(ErrorCode::ParseError, "JSON: " + err_ + " at offset " + std::to_string(pos_));
    }

    void skipWs() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r'))
            ++pos_;
    }

    bool literal(std::string_view word) {
        if (s_.substr(pos_, word.size()) != word) {
            err_ = "invalid literal";
            return false;
        }
        pos_ += word.size();
        return true;
    }

    bool parseValue(Value& out, int depth) {
        if (depth > kMaxDepth) {
            err_ = "nesting too deep";
            return false;
        }
        if (pos_ >= s_.size()) {
            err_ = "unexpected end";
            return false;
        }
        switch (s_[pos_]) {
            case 'n': out = nullptr; return literal("null");
            case 't': out = true; return literal("true");
            case 'f': out = false; return literal("false");
            case '"': {
                std::string str;
                if (!parseString(str)) return false;
                out = std::move(str);
                return true;
            }
            case '[': return parseArray(out, depth);
            case '{': return parseObject(out, depth);
            default: return parseNumber(out);
        }
    }

    bool parseArray(Value& out, int depth) {
        ++pos_;  // [
        Array arr;
        skipWs();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            out = std::move(arr);
            return true;
        }
        while (true) {
            skipWs();
            Value v;
            if (!parseValue(v, depth + 1)) return false;
            arr.push_back(std::move(v));
            skipWs();
            if (pos_ >= s_.size()) {
                err_ = "unterminated array";
                return false;
            }
            if (s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (s_[pos_] == ']') {
                ++pos_;
                break;
            }
            err_ = "expected , or ]";
            return false;
        }
        out = std::move(arr);
        return true;
    }

    bool parseObject(Value& out, int depth) {
        ++pos_;  // {
        Object obj;
        skipWs();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            out = std::move(obj);
            return true;
        }
        while (true) {
            skipWs();
            if (pos_ >= s_.size() || s_[pos_] != '"') {
                err_ = "expected key";
                return false;
            }
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (pos_ >= s_.size() || s_[pos_] != ':') {
                err_ = "expected :";
                return false;
            }
            ++pos_;
            skipWs();
            Value v;
            if (!parseValue(v, depth + 1)) return false;
            obj.insert_or_assign(std::move(key), std::move(v));
            skipWs();
            if (pos_ >= s_.size()) {
                err_ = "unterminated object";
                return false;
            }
            if (s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (s_[pos_] == '}') {
                ++pos_;
                break;
            }
            err_ = "expected , or }";
            return false;
        }
        out = std::move(obj);
        return true;
    }

    static void appendUtf8(std::string& out, std::uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool hex4(std::uint32_t& out) {
        if (pos_ + 4 > s_.size()) {
            err_ = "bad \\u escape";
            return false;
        }
        out = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s_[pos_++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<std::uint32_t>(c - 'A' + 10);
            else {
                err_ = "bad hex digit";
                return false;
            }
        }
        return true;
    }

    bool parseString(std::string& out) {
        ++pos_;  // opening quote
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) {
                err_ = "control character in string";
                return false;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ >= s_.size()) break;
            char e = s_[pos_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    std::uint32_t cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        std::uint32_t lo = 0;
                        if (pos_ + 2 <= s_.size() && s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            if (!hex4(lo)) return false;
                            if (lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            else cp = 0xFFFD;
                        } else {
                            cp = 0xFFFD;
                        }
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        cp = 0xFFFD;
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: err_ = "bad escape"; return false;
            }
        }
        err_ = "unterminated string";
        return false;
    }

    bool parseNumber(Value& out) {
        const std::size_t start = pos_;
        bool isFloat = false;
        if (pos_ < s_.size() && s_[pos_] == '-') ++pos_;
        while (pos_ < s_.size()) {
            char c = s_[pos_];
            if (c >= '0' && c <= '9') {
                ++pos_;
            } else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') {
                isFloat = true;
                ++pos_;
            } else {
                break;
            }
        }
        std::string_view num = s_.substr(start, pos_ - start);
        if (num.empty() || num == "-") {
            err_ = "unexpected character";
            return false;
        }
        if (!isFloat) {
            std::int64_t v = 0;
            auto [p, ec] = std::from_chars(num.data(), num.data() + num.size(), v);
            if (ec == std::errc() && p == num.data() + num.size()) {
                out = v;
                return true;
            }
        }
        // strtod needs a NUL-terminated buffer; numbers are short.
        std::string buf(num);
        char* end = nullptr;
        double d = std::strtod(buf.c_str(), &end);
        if (end != buf.c_str() + buf.size() || !std::isfinite(d)) {
            err_ = "invalid number";
            return false;
        }
        out = d;
        return true;
    }

    std::string_view s_;
    std::size_t pos_ = 0;
    std::string err_ = "error";
};

void writeString(std::string& out, const std::string& s) {
    out += '"';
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
                    out += static_cast<char>(c);  // UTF-8 passes through untouched
                }
        }
    }
    out += '"';
}

void indent(std::string& out, bool pretty, int level) {
    if (!pretty) return;
    out += '\n';
    out.append(static_cast<std::size_t>(level) * 2, ' ');
}

void write(std::string& out, const Value& v, bool pretty, int level) {
    if (v.isNull()) {
        out += "null";
    } else if (v.isBool()) {
        out += v.asBool() ? "true" : "false";
    } else if (v.isInt()) {
        out += std::to_string(v.asInt());
    } else if (v.isNumber()) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.17g", v.asDouble());
        out += buf;
    } else if (v.isString()) {
        writeString(out, v.asString());
    } else if (v.isArray()) {
        const Array& a = v.asArray();
        out += '[';
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (i) out += ',';
            indent(out, pretty, level + 1);
            write(out, a[i], pretty, level + 1);
        }
        if (!a.empty()) indent(out, pretty, level);
        out += ']';
    } else {
        const Object& o = v.asObject();
        out += '{';
        bool first = true;
        for (const auto& [k, val] : o) {
            if (!first) out += ',';
            first = false;
            indent(out, pretty, level + 1);
            writeString(out, k);
            out += pretty ? ": " : ":";
            write(out, val, pretty, level + 1);
        }
        if (!o.empty()) indent(out, pretty, level);
        out += '}';
    }
}

}  // namespace

Result<Value> parse(std::string_view text) { return Parser(text).run(); }

std::string stringify(const Value& value, bool pretty) {
    std::string out;
    write(out, value, pretty, 0);
    return out;
}

}  // namespace drugie::core::json
