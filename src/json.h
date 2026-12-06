// SPDX-License-Identifier: GPL-2.0-or-later
// Minimal JSON reader for mod manifests and patch files (objects, arrays, strings with \u escapes,
// numbers, true/false/null). Parse errors report the byte offset.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace s3e::json {

struct Value {
    enum Kind { kNull, kBool, kNumber, kString, kArray, kObject } kind = kNull;
    bool b = false;
    double num = 0;
    std::string str;
    std::vector<Value> arr;
    std::vector<std::pair<std::string, Value>> obj;  // file order kept

    bool IsObject() const { return kind == kObject; }
    bool IsArray() const { return kind == kArray; }
    bool IsString() const { return kind == kString; }
    bool IsNumber() const { return kind == kNumber; }
    const Value* Get(const std::string& key) const {
        for (const auto& kv : obj)
            if (kv.first == key) return &kv.second;
        return nullptr;
    }
    std::string Str(const std::string& key, const std::string& def = "") const {
        const Value* v = Get(key);
        return v && v->kind == kString ? v->str : def;
    }
    double Num(const std::string& key, double def = 0) const {
        const Value* v = Get(key);
        return v && v->kind == kNumber ? v->num : def;
    }
    bool Bool(const std::string& key, bool def = false) const {
        const Value* v = Get(key);
        return v && v->kind == kBool ? v->b : def;
    }
};

class Parser {
public:
    explicit Parser(const std::string& s) : s_(s) {}
    bool Parse(Value* out, std::string* err) {
        Ws();
        if (!ParseValue(out)) {
            if (err) *err = err_ + " at byte " + std::to_string(p_);
            return false;
        }
        Ws();
        if (p_ != s_.size()) {
            if (err) *err = "trailing data at byte " + std::to_string(p_);
            return false;
        }
        return true;
    }

private:
    const std::string& s_;
    size_t p_ = 0;
    std::string err_;

    bool Fail(const char* m) {
        err_ = m;
        return false;
    }
    void Ws() {
        while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\t' || s_[p_] == '\n' || s_[p_] == '\r')) ++p_;
    }
    bool Lit(const char* w) {
        size_t n = std::char_traits<char>::length(w);
        if (s_.compare(p_, n, w) != 0) return false;
        p_ += n;
        return true;
    }
    static void Utf8(std::string* o, uint32_t cp) {
        if (cp < 0x80) o->push_back(static_cast<char>(cp));
        else if (cp < 0x800) {
            o->push_back(static_cast<char>(0xc0 | (cp >> 6)));
            o->push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else if (cp < 0x10000) {
            o->push_back(static_cast<char>(0xe0 | (cp >> 12)));
            o->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
            o->push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else {
            o->push_back(static_cast<char>(0xf0 | (cp >> 18)));
            o->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
            o->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
            o->push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        }
    }
    bool Hex4(uint32_t* v) {
        if (p_ + 4 > s_.size()) return Fail("short \\u escape");
        *v = static_cast<uint32_t>(std::strtoul(s_.substr(p_, 4).c_str(), nullptr, 16));
        p_ += 4;
        return true;
    }
    bool ParseString(std::string* o) {
        if (s_[p_] != '"') return Fail("expected string");
        ++p_;
        while (p_ < s_.size() && s_[p_] != '"') {
            char c = s_[p_++];
            if (c != '\\') {
                o->push_back(c);
                continue;
            }
            if (p_ >= s_.size()) return Fail("bad escape");
            char e = s_[p_++];
            switch (e) {
                case 'n': o->push_back('\n'); break;
                case 't': o->push_back('\t'); break;
                case 'r': o->push_back('\r'); break;
                case 'b': o->push_back('\b'); break;
                case 'f': o->push_back('\f'); break;
                case 'u': {
                    uint32_t cp;
                    if (!Hex4(&cp)) return false;
                    if (cp >= 0xd800 && cp < 0xdc00 && s_.compare(p_, 2, "\\u") == 0) {
                        p_ += 2;
                        uint32_t lo;
                        if (!Hex4(&lo)) return false;
                        cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                    }
                    Utf8(o, cp);
                    break;
                }
                default: o->push_back(e);
            }
        }
        if (p_ >= s_.size()) return Fail("unterminated string");
        ++p_;
        return true;
    }
    bool ParseValue(Value* v) {
        if (p_ >= s_.size()) return Fail("unexpected end");
        char c = s_[p_];
        if (c == '{') {
            v->kind = Value::kObject;
            ++p_;
            Ws();
            if (p_ < s_.size() && s_[p_] == '}') return ++p_, true;
            for (;;) {
                Ws();
                std::string k;
                if (!ParseString(&k)) return false;
                Ws();
                if (p_ >= s_.size() || s_[p_] != ':') return Fail("expected ':'");
                ++p_;
                Ws();
                Value item;
                if (!ParseValue(&item)) return false;
                v->obj.emplace_back(std::move(k), std::move(item));
                Ws();
                if (p_ < s_.size() && s_[p_] == ',') { ++p_; continue; }
                if (p_ < s_.size() && s_[p_] == '}') return ++p_, true;
                return Fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            v->kind = Value::kArray;
            ++p_;
            Ws();
            if (p_ < s_.size() && s_[p_] == ']') return ++p_, true;
            for (;;) {
                Ws();
                Value item;
                if (!ParseValue(&item)) return false;
                v->arr.push_back(std::move(item));
                Ws();
                if (p_ < s_.size() && s_[p_] == ',') { ++p_; continue; }
                if (p_ < s_.size() && s_[p_] == ']') return ++p_, true;
                return Fail("expected ',' or ']'");
            }
        }
        if (c == '"') {
            v->kind = Value::kString;
            return ParseString(&v->str);
        }
        if (Lit("true")) { v->kind = Value::kBool; v->b = true; return true; }
        if (Lit("false")) { v->kind = Value::kBool; v->b = false; return true; }
        if (Lit("null")) { v->kind = Value::kNull; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const char* start = s_.c_str() + p_;
            char* end = nullptr;
            v->kind = Value::kNumber;
            v->num = std::strtod(start, &end);
            p_ += static_cast<size_t>(end - start);
            return true;
        }
        return Fail("unexpected character");
    }
};

inline bool Parse(const std::string& text, Value* out, std::string* err) {
    // tolerate a UTF-8 BOM
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xef && static_cast<unsigned char>(text[1]) == 0xbb &&
        static_cast<unsigned char>(text[2]) == 0xbf)
        return Parser(text.substr(3)).Parse(out, err) || false;
    return Parser(text).Parse(out, err);
}

}  // namespace s3e::json
