#pragma once
// ---------------------------------------------------------------------------
// json.hpp -- minimal JSON *writer* for the dashboard API.
//
// The dashboard only emits JSON (requests carry parameters in the query
// string), so a writer with correct string escaping is all that is needed.
// ---------------------------------------------------------------------------

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace zg::dashboard {

/// Quote and escape a string for JSON (RFC 8259 §7).
inline std::string json_quote(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 2);
    out += '"';
    for (const char c : text) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out += c;
                }
        }
    }
    out += '"';
    return out;
}

/// Finite numbers as JSON numbers; NaN/inf become null (JSON has no NaN).
inline std::string json_number(double value) {
    if (!std::isfinite(value)) return "null";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.6g", value);
    return buf;
}

/// Build an object field by field:  JsonObject().add("a", 1).add("b", "x").str()
class JsonObject {
public:
    JsonObject& raw(std::string_view key, std::string_view json_value) {
        body_ += body_.empty() ? "" : ",";
        body_ += json_quote(key);
        body_ += ':';
        body_ += json_value;
        return *this;
    }
    JsonObject& add(std::string_view key, std::string_view value) { return raw(key, json_quote(value)); }
    JsonObject& add(std::string_view key, const char* value) { return add(key, std::string_view(value)); }
    JsonObject& add(std::string_view key, const std::string& value) { return add(key, std::string_view(value)); }
    JsonObject& add(std::string_view key, double value) { return raw(key, json_number(value)); }
    JsonObject& add(std::string_view key, int64_t value) { return raw(key, std::to_string(value)); }
    JsonObject& add(std::string_view key, int value) { return raw(key, std::to_string(value)); }
    JsonObject& add(std::string_view key, std::size_t value) { return raw(key, std::to_string(value)); }
    JsonObject& add(std::string_view key, bool value) { return raw(key, value ? "true" : "false"); }

    [[nodiscard]] std::string str() const { return "{" + body_ + "}"; }

private:
    std::string body_;
};

/// Build an array element by element.
class JsonArray {
public:
    JsonArray& raw(std::string_view json_value) {
        body_ += body_.empty() ? "" : ",";
        body_ += json_value;
        return *this;
    }
    JsonArray& add(std::string_view value) { return raw(json_quote(value)); }
    JsonArray& add(double value) { return raw(json_number(value)); }

    [[nodiscard]] std::string str() const { return "[" + body_ + "]"; }

private:
    std::string body_;
};

}  // namespace zg::dashboard
