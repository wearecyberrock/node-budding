#include <cstdio>
#include <stdexcept>

#include "util.hpp"

namespace nb {

std::string jstr(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", c); o += buf; }
                else o += char(c);
        }
    }
    return o + "\"";
}

std::string jnum(double v) {
    if (!std::isfinite(v)) return "null";
    if (v == std::floor(v) && std::fabs(v) < 1e15) return std::to_string((long long)v);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}

static const JVal kNull;
const JVal& JVal::operator[](const std::string& k) const {
    if (type != Obj) return kNull;
    auto it = o.find(k);
    return it == o.end() ? kNull : it->second;
}

namespace {
struct Parser {
    const std::string& t;
    size_t i = 0;
    [[noreturn]] void fail(const char* what) {
        throw std::runtime_error(std::string("bad JSON at character ") + std::to_string(i) + ": " + what);
    }
    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) i++; }
    bool eat(char c) { ws(); if (i < t.size() && t[i] == c) { i++; return true; } return false; }
    JVal value(int depth) {
        if (depth > 64) fail("nested too deep");
        ws();
        if (i >= t.size()) fail("unexpected end");
        char c = t[i];
        if (c == '{') return object(depth);
        if (c == '[') return array(depth);
        if (c == '"') { JVal v; v.type = JVal::Str; v.s = string(); return v; }
        if (t.compare(i, 4, "true") == 0) { i += 4; JVal v; v.type = JVal::Bool; v.b = true; return v; }
        if (t.compare(i, 5, "false") == 0) { i += 5; JVal v; v.type = JVal::Bool; return v; }
        if (t.compare(i, 4, "null") == 0) { i += 4; return JVal(); }
        return number();
    }
    JVal object(int depth) {
        JVal v; v.type = JVal::Obj; i++;
        if (eat('}')) return v;
        do {
            ws();
            if (i >= t.size() || t[i] != '"') fail("expected a key");
            std::string k = string();
            if (!eat(':')) fail("expected ':'");
            v.o[k] = value(depth + 1);
        } while (eat(','));
        if (!eat('}')) fail("expected '}'");
        return v;
    }
    JVal array(int depth) {
        JVal v; v.type = JVal::Arr; i++;
        if (eat(']')) return v;
        do { v.a.push_back(value(depth + 1)); } while (eat(','));
        if (!eat(']')) fail("expected ']'");
        return v;
    }
    std::string string() {
        std::string s; i++;
        while (i < t.size() && t[i] != '"') {
            char c = t[i++];
            if (c != '\\') { s += c; continue; }
            if (i >= t.size()) fail("bad escape");
            char e = t[i++];
            switch (e) {
                case 'n': s += '\n'; break;
                case 't': s += '\t'; break;
                case 'r': s += '\r'; break;
                case 'b': s += '\b'; break;
                case 'f': s += '\f'; break;
                case 'u': {
                    if (i + 4 > t.size()) fail("bad \\u escape");
                    unsigned cp = std::stoul(t.substr(i, 4), nullptr, 16);
                    i += 4;
                    if (cp < 0x80) s += char(cp);
                    else if (cp < 0x800) { s += char(0xC0 | (cp >> 6)); s += char(0x80 | (cp & 0x3F)); }
                    else { s += char(0xE0 | (cp >> 12)); s += char(0x80 | ((cp >> 6) & 0x3F)); s += char(0x80 | (cp & 0x3F)); }
                    break;
                }
                default: s += e;
            }
        }
        if (i >= t.size()) fail("unterminated string");
        i++;
        return s;
    }
    JVal number() {
        size_t start = i;
        if (t[i] == '-') i++;
        while (i < t.size() && (isdigit((unsigned char)t[i]) || t[i] == '.' || t[i] == 'e' || t[i] == 'E' || t[i] == '+' || t[i] == '-')) i++;
        if (start == i) fail("unexpected character");
        JVal v; v.type = JVal::Num;
        try { v.n = std::stod(t.substr(start, i - start)); } catch (...) { fail("bad number"); }
        return v;
    }
};
}  // namespace

JVal parse_json(const std::string& text) {
    Parser p{text};
    JVal v = p.value(0);
    p.ws();
    if (p.i != text.size()) p.fail("trailing characters");
    return v;
}

}  // namespace nb
