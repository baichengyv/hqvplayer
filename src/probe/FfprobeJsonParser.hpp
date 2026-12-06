#pragma once

// 轻量 JSON 解析器：只读 ffprobe 输出，不引入第三方 JSON 库。
#include <cctype>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace xc::probe {
namespace detail {

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Object, Array };

    Type type{Type::Null};
    bool boolValue{false};
    double numberValue{0.0};
    std::string stringValue;
    std::map<std::string, JsonValue> objectValue;
    std::vector<JsonValue> arrayValue;

    const JsonValue* get(const std::string& key) const {
        if (type != Type::Object) {
            return nullptr;
        }
        const auto it = objectValue.find(key);
        return it == objectValue.end() ? nullptr : &it->second;
    }

    std::string asString(const std::string& fallback = "") const {
        return type == Type::String ? stringValue : fallback;
    }

    double asNumber(double fallback = 0.0) const {
        return type == Type::Number ? numberValue : fallback;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& text) : text_(text) {}

    bool parse(JsonValue& out) {
        skipWhitespace();
        if (!parseValue(out)) {
            return false;
        }
        skipWhitespace();
        return pos_ == text_.size();
    }

private:
    void skipWhitespace() {
        while (pos_ < text_.size()) {
            const unsigned char c = static_cast<unsigned char>(text_[pos_]);
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool consume(char c) {
        if (pos_ < text_.size() && text_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool parseValue(JsonValue& out) {
        skipWhitespace();
        if (pos_ >= text_.size()) {
            return false;
        }
        const char c = text_[pos_];
        if (c == '{') {
            return parseObject(out);
        }
        if (c == '[') {
            return parseArray(out);
        }
        if (c == '"') {
            out.type = JsonValue::Type::String;
            return parseString(out.stringValue);
        }
        if (c == 't') {
            return parseLiteral("true", out, JsonValue::Type::Bool, true);
        }
        if (c == 'f') {
            return parseLiteral("false", out, JsonValue::Type::Bool, false);
        }
        if (c == 'n') {
            return parseLiteral("null", out, JsonValue::Type::Null, false);
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            out.type = JsonValue::Type::Number;
            return parseNumber(out.numberValue);
        }
        return false;
    }

    bool parseLiteral(const char* literal, JsonValue& out,
                      JsonValue::Type type, bool boolValue) {
        const std::size_t length = std::string(literal).size();
        if (text_.compare(pos_, length, literal) != 0) {
            return false;
        }
        pos_ += length;
        out.type = type;
        out.boolValue = boolValue;
        return true;
    }

    bool parseString(std::string& out) {
        if (!consume('"')) {
            return false;
        }
        out.clear();
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') {
                return true;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ >= text_.size()) {
                return false;
            }
            const char escaped = text_[pos_++];
            switch (escaped) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    if (pos_ + 4 > text_.size()) {
                        return false;
                    }
                    unsigned codePoint = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char hex = text_[pos_++];
                        unsigned digit = 0;
                        if (hex >= '0' && hex <= '9') {
                            digit = static_cast<unsigned>(hex - '0');
                        } else if (hex >= 'a' && hex <= 'f') {
                            digit = static_cast<unsigned>(hex - 'a' + 10);
                        } else if (hex >= 'A' && hex <= 'F') {
                            digit = static_cast<unsigned>(hex - 'A' + 10);
                        } else {
                            return false;
                        }
                        codePoint = codePoint * 16 + digit;
                    }
                    appendUtf8(out, codePoint);
                    break;
                }
                default:
                    return false;
            }
        }
        return false;
    }

    void appendUtf8(std::string& out, unsigned codePoint) {
        if (codePoint <= 0x7FU) {
            out += static_cast<char>(codePoint);
        } else if (codePoint <= 0x7FFU) {
            out += static_cast<char>(0xC0U | (codePoint >> 6));
            out += static_cast<char>(0x80U | (codePoint & 0x3FU));
        } else {
            out += static_cast<char>(0xE0U | (codePoint >> 12));
            out += static_cast<char>(0x80U | ((codePoint >> 6) & 0x3FU));
            out += static_cast<char>(0x80U | (codePoint & 0x3FU));
        }
    }

    bool parseNumber(double& out) {
        const std::size_t start = pos_;
        if (pos_ < text_.size() && text_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= text_.size() || !std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
            return false;
        }
        while (pos_ < text_.size() &&
               std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
            ++pos_;
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            while (pos_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) {
                ++pos_;
            }
            while (pos_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                ++pos_;
            }
        }
        const std::string token = text_.substr(start, pos_ - start);
        char* end = nullptr;
        out = std::strtod(token.c_str(), &end);
        return end != nullptr && *end == '\0';
    }

    bool parseObject(JsonValue& out) {
        if (!consume('{')) {
            return false;
        }
        out.type = JsonValue::Type::Object;
        skipWhitespace();
        if (consume('}')) {
            return true;
        }
        while (true) {
            skipWhitespace();
            std::string key;
            if (!parseString(key)) {
                return false;
            }
            skipWhitespace();
            if (!consume(':')) {
                return false;
            }
            JsonValue value;
            if (!parseValue(value)) {
                return false;
            }
            out.objectValue[key] = value;
            skipWhitespace();
            if (consume('}')) {
                return true;
            }
            if (!consume(',')) {
                return false;
            }
        }
    }

    bool parseArray(JsonValue& out) {
        if (!consume('[')) {
            return false;
        }
        out.type = JsonValue::Type::Array;
        skipWhitespace();
        if (consume(']')) {
            return true;
        }
        while (true) {
            JsonValue value;
            if (!parseValue(value)) {
                return false;
            }
            out.arrayValue.push_back(value);
            skipWhitespace();
            if (consume(']')) {
                return true;
            }
            if (!consume(',')) {
                return false;
            }
        }
    }

    const std::string& text_;
    std::size_t pos_{0};
};

}  // namespace detail
}  // namespace xc::probe
