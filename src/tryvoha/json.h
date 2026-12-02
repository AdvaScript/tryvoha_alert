/*
 * Tryvoha Alert - tiny JSON reader (just enough for the Tryvoha API)
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace tryvoha {

struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<Json> items;                           // Array
    std::vector<std::pair<std::string, Json>> members; // Object

    const Json* get(const char* key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& m : members) {
            if (m.first == key) return &m.second;
        }
        return nullptr;
    }
    bool is_object() const { return type == Type::Object; }
    bool is_array() const { return type == Type::Array; }
    bool is_string() const { return type == Type::String; }
    bool is_number() const { return type == Type::Number; }
    std::string str(const char* key, const std::string& fallback = {}) const {
        const Json* v = get(key);
        return v && v->type == Type::String ? v->string : fallback;
    }
    double num(const char* key, double fallback = -1) const {
        const Json* v = get(key);
        return v && v->type == Type::Number ? v->number : fallback;
    }
};

// Returns false on malformed input. Depth is limited so hostile input cannot overflow the stack.
bool parse_json(const std::string& text, Json& out);

// "2026-08-31T08:21:06Z" -> unix time, 0 on failure.
int64_t parse_iso8601_utc(const std::string& text);

} // namespace tryvoha
