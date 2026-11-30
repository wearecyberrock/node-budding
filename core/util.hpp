// Small shared pieces: seeded RNG, Adam state, JSON writer and parser.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace nb {

// mulberry32, the same generator the browser prototype used
struct Rng {
    uint32_t a;
    explicit Rng(uint32_t seed = 1) : a(seed) {}
    double next() {
        a += 0x6D2B79F5u;
        uint32_t t = (a ^ (a >> 15)) * (1u | a);
        t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
        return double(t ^ (t >> 14)) / 4294967296.0;
    }
    double gauss() {
        double u = 0;
        while (u == 0) u = next();
        return std::sqrt(-2.0 * std::log(u)) * std::cos(6.283185307179586 * next());
    }
    int below(int n) { return n <= 0 ? 0 : int(next() * n); }
};

struct Adam {
    double m = 0, v = 0;
    int t = 0;
    double step(double w, double g, double lr) {
        constexpr double b1 = 0.9, b2 = 0.999, eps = 1e-8;
        t++;
        m = b1 * m + (1 - b1) * g;
        v = b2 * v + (1 - b2) * g * g;
        double mh = m / (1 - std::pow(b1, t)), vh = v / (1 - std::pow(b2, t));
        return w - lr * mh / (std::sqrt(vh) + eps);
    }
};

inline void softmax(const std::vector<double>& z, std::vector<double>& p) {
    double m = -INFINITY, s = 0;
    for (double v : z) m = std::max(m, v);
    p.resize(z.size());
    for (size_t i = 0; i < z.size(); i++) { p[i] = std::exp(z[i] - m); s += p[i]; }
    for (double& v : p) v /= s;
}
inline int argmax(const std::vector<double>& z) {
    int b = 0;
    for (int i = 1; i < int(z.size()); i++) if (z[i] > z[b]) b = i;
    return b;
}
// the network's answer; a dead heat between top scores counts as no answer (-1)
inline int pick(const std::vector<double>& z) {
    int b = argmax(z);
    for (int i = 0; i < int(z.size()); i++) if (i != b && z[i] == z[b]) return -1;
    return b;
}
inline int sample(const std::vector<double>& p, Rng& r) {
    double u = r.next(), c = 0;
    for (int i = 0; i < int(p.size()); i++) { c += p[i]; if (u < c) return i; }
    return int(p.size()) - 1;
}

// ---------- JSON ----------
std::string jstr(const std::string& s);
std::string jnum(double v);

// Minimal streaming writer: callers emit keys and values, commas are automatic.
class JW {
public:
    JW& obj() { sep(); out += '{'; first.push_back(true); return *this; }
    JW& arr() { sep(); out += '['; first.push_back(true); return *this; }
    JW& end_obj() { out += '}'; first.pop_back(); return *this; }
    JW& end_arr() { out += ']'; first.pop_back(); return *this; }
    JW& key(const std::string& k) { sep(); out += jstr(k); out += ':'; pending_key = true; return *this; }
    JW& str(const std::string& s) { sep(); out += jstr(s); return *this; }
    JW& num(double v) { sep(); out += jnum(v); return *this; }
    JW& integer(long long v) { sep(); out += std::to_string(v); return *this; }
    JW& boolean(bool b) { sep(); out += b ? "true" : "false"; return *this; }
    JW& null() { sep(); out += "null"; return *this; }
    JW& raw(const std::string& s) { sep(); out += s; return *this; }
    JW& kv(const std::string& k, const std::string& s) { return key(k).str(s); }
    JW& kv(const std::string& k, const char* s) { return key(k).str(s); }
    JW& kv(const std::string& k, double v) { return key(k).num(v); }
    JW& kv(const std::string& k, int v) { return key(k).integer(v); }
    JW& kv(const std::string& k, long v) { return key(k).integer(v); }
    JW& kv(const std::string& k, long long v) { return key(k).integer(v); }
    JW& kv(const std::string& k, bool v) { return key(k).boolean(v); }
    std::string out;

private:
    void sep() {
        if (pending_key) { pending_key = false; return; }
        if (!first.empty()) { if (!first.back()) out += ','; first.back() = false; }
    }
    std::vector<bool> first;
    bool pending_key = false;
};

struct JVal {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<JVal> a;
    std::map<std::string, JVal> o;
    bool has(const std::string& k) const { return type == Obj && o.count(k); }
    const JVal& operator[](const std::string& k) const;
    double num(const std::string& k, double d) const { return has(k) && o.at(k).type == Num ? o.at(k).n : d; }
    bool flag(const std::string& k, bool d) const { return has(k) && o.at(k).type == Bool ? o.at(k).b : d; }
    std::string text(const std::string& k, const std::string& d) const { return has(k) && o.at(k).type == Str ? o.at(k).s : d; }
};
// Throws std::runtime_error with a position on malformed input.
JVal parse_json(const std::string& text);

}  // namespace nb
