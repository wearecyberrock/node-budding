// Eden Node Lab — the native app.
//
// One C++ program that links the Node Budding engine directly (no Python, no DLL) and:
//   * serves the live lab GUI and the full HTTP API (same routes as python/nodebud/server.py),
//   * keeps an AI-readable results journal in results/live/ (report.md, summary.json, events.jsonl,
//     history.jsonl, one JSON file per race) so any agent can read what happened and analyse it,
//   * on Windows (EdenNode.exe) opens the lab in its own app window and quits when you close it,
//   * on servers (eden-node serve) runs headless, optionally behind a token, for the Eden VPS.
//
// Build: app/build_windows.ps1 (Windows) or app/build_linux.sh (Linux). See app/README.md.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <mutex>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
typedef SOCKET sock_t;
#define CLOSESOCK closesocket
static const sock_t BAD_SOCK = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define CLOSESOCK ::close
static const sock_t BAD_SOCK = -1;
#endif

#include "nodebud.h"
#include "util.hpp"

namespace fs = std::filesystem;
using nb::JVal;
using nb::JW;

static const char* kAppName = "Eden Node Lab";
static const char* kAppVersion = "1.0.0";
static const size_t kMaxBody = 8 * 1024 * 1024;
static const int kMaxStep = 20000;
static const size_t kMaxRaces = 64;

// ============================================================================
// small helpers
// ============================================================================
struct HttpError : std::runtime_error {
    int code;
    HttpError(int c, const std::string& m) : std::runtime_error(m), code(c) {}
};

static std::string read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read " + p.string());
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static void write_file_atomic(const fs::path& p, const std::string& data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f << data;
    }
    fs::rename(tmp, p, ec);
    if (ec) {  // Windows refuses to replace a file another program holds open; fall back to a plain write
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f << data;
        fs::remove(tmp, ec);
    }
}

static void append_line(const fs::path& p, const std::string& line) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::app);
    f << line << "\n";
}

static std::string now_iso() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

static std::string stamp_compact() {
    std::string s = now_iso();
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == '-' || c == ':'; }), s.end());
    return s;
}

static std::string fmt_int(double v) {
    long long n = (long long)std::llround(v);
    std::string s = std::to_string(n < 0 ? -n : n), out;
    int c = 0;
    for (auto it = s.rbegin(); it != s.rend(); ++it) {
        if (c && c % 3 == 0) out += ',';
        out += *it;
        c++;
    }
    if (n < 0) out += '-';
    std::reverse(out.begin(), out.end());
    return out;
}

static std::string fmt_pct(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.1f%%", v * 100.0);
    return b;
}

static std::string url_decode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '+') o += ' ';
        else if (s[i] == '%' && i + 2 < s.size()) {
            o += char(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else o += s[i];
    }
    return o;
}

static std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

static void replace_all(std::string& s, const std::string& from, const std::string& to) {
    if (from.empty()) return;
    for (size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + to.size())) s.replace(p, from.size(), to);
}

// Serialise a parsed JSON value back to text (the engine has a parser and a writer, but no dumper).
static void dump_into(const JVal& v, std::string& o) {
    switch (v.type) {
        case JVal::Null: o += "null"; break;
        case JVal::Bool: o += v.b ? "true" : "false"; break;
        case JVal::Num: o += nb::jnum(v.n); break;
        case JVal::Str: o += nb::jstr(v.s); break;
        case JVal::Arr:
            o += '[';
            for (size_t i = 0; i < v.a.size(); i++) { if (i) o += ','; dump_into(v.a[i], o); }
            o += ']';
            break;
        case JVal::Obj: {
            o += '{';
            bool first = true;
            for (auto& kv : v.o) {
                if (!first) o += ',';
                first = false;
                o += nb::jstr(kv.first);
                o += ':';
                dump_into(kv.second, o);
            }
            o += '}';
            break;
        }
    }
}
static std::string dump(const JVal& v) { std::string o; dump_into(v, o); return o; }

static JVal obj() { JVal v; v.type = JVal::Obj; return v; }
static JVal str_val(const std::string& s) { JVal v; v.type = JVal::Str; v.s = s; return v; }

static JVal parse_body(const std::string& body) {
    if (body.find_first_not_of(" \t\r\n") == std::string::npos) return obj();
    JVal v;
    try { v = nb::parse_json(body); } catch (const std::exception& e) { throw HttpError(400, std::string("body is not valid JSON: ") + e.what()); }
    if (v.type != JVal::Obj) throw HttpError(400, "body must be a JSON object");
    return v;
}

// take ownership of an engine string, or turn a NULL into the engine's error message
static std::string take(char* p) {
    if (!p) throw HttpError(400, nb_last_error());
    std::string s(p);
    nb_free(p);
    return s;
}

// ============================================================================
// race views: the numbers an agent needs, pulled out of the engine's state JSON
// ============================================================================
struct SideView {
    std::string name;
    double accuracy = 0, best = 0;
    long long streak = 0, neurons = 0, first = -1, result = -1;
};
struct RaceView {
    std::string id, task, mode, origin = "gui/api", created;
    long long lesson = 0, cap = 0, seed = 0;
    bool done = false;
    std::vector<SideView> sides;
};

static std::string side_label(const std::string& s) {
    if (s == "eden") return "Eden (grows itself)";
    if (s == "std") return "Standard AI (fixed backprop)";
    if (s == "ctrl") return "Eden, ideas off (control)";
    return s;
}

static RaceView view_from_state(const std::string& id, const std::string& state_json) {
    RaceView r;
    r.id = id;
    JVal s = nb::parse_json(state_json);
    r.lesson = (long long)s.num("lesson", 0);
    r.done = s.flag("done", false);
    const JVal& cfg = s["config"];
    r.task = cfg.text("task", "?");
    r.mode = cfg.text("mode", "?");
    r.cap = (long long)cfg.num("cap", 0);
    r.seed = (long long)cfg.num("seed", 0);
    for (const char* name : {"eden", "std", "ctrl"}) {
        const JVal& x = s["sides"][name];
        if (x.type != JVal::Obj) continue;
        SideView v;
        v.name = name;
        v.accuracy = x.num("accuracy", 0);
        v.best = x.num("best", 0);
        v.streak = (long long)x.num("streak", 0);
        v.neurons = (long long)x.num("neurons", 0);
        if (x["first"].type == JVal::Obj) v.first = (long long)x["first"].num("lesson", -1);
        if (x["result"].type == JVal::Obj) v.result = (long long)x["result"].num("lesson", -1);
        r.sides.push_back(v);
    }
    return r;
}

// A plain-language verdict an agent (or a person) can quote directly.
static std::string verdict(const RaceView& r) {
    const SideView* e = nullptr;
    const SideView* s = nullptr;
    for (auto& v : r.sides) {
        if (v.name == "eden") e = &v;
        if (v.name == "std") s = &v;
    }
    if (!e || !s) return "not enough data yet";
    if (e->first >= 0 && s->first >= 0) {
        if (e->first == s->first) return "TIE: both held full marks first at lesson " + fmt_int(double(e->first));
        bool eden_wins = e->first < s->first;
        long long win = eden_wins ? e->first : s->first, lose = eden_wins ? s->first : e->first;
        char b[32];
        std::snprintf(b, sizeof b, "%.2fx", double(lose) / std::max(1.0, double(win)));
        return std::string(eden_wins ? "EDEN WINS" : "STANDARD AI WINS") + ": full marks at lesson " + fmt_int(double(win)) +
               " vs " + fmt_int(double(lose)) + " (" + b + " fewer lessons)";
    }
    if (e->first >= 0) return "EDEN LEADS: Eden held full marks at lesson " + fmt_int(double(e->first)) + "; the standard AI has not yet";
    if (s->first >= 0) return "STANDARD AI LEADS: it held full marks at lesson " + fmt_int(double(s->first)) + "; Eden has not yet";
    if (e->accuracy > s->accuracy + 0.02) return "in progress, Eden ahead on test accuracy (" + fmt_pct(e->accuracy) + " vs " + fmt_pct(s->accuracy) + ")";
    if (s->accuracy > e->accuracy + 0.02) return "in progress, standard AI ahead on test accuracy (" + fmt_pct(s->accuracy) + " vs " + fmt_pct(e->accuracy) + ")";
    return "in progress, neck and neck (" + fmt_pct(e->accuracy) + " vs " + fmt_pct(s->accuracy) + ")";
}

static void view_to_json(JW& w, const RaceView& r) {
    w.obj().kv("id", r.id).kv("origin", r.origin).kv("task", r.task).kv("mode", r.mode).kv("cap", r.cap).kv("seed", r.seed)
        .kv("lesson", r.lesson).kv("done", r.done).kv("verdict", verdict(r));
    if (!r.created.empty()) w.kv("created", r.created);
    w.key("sides").obj();
    for (auto& s : r.sides) {
        w.key(s.name).obj().kv("label", side_label(s.name)).kv("accuracy", s.accuracy).kv("best", s.best).kv("streak", s.streak)
            .kv("neurons", s.neurons);
        w.key("full_marks_at_lesson");
        if (s.first >= 0) w.integer(s.first); else w.null();
        w.end_obj();
    }
    w.end_obj().end_obj();
}

static std::string view_markdown(const RaceView& r) {
    std::ostringstream o;
    o << "### Race " << r.id << " - " << r.task << " / " << r.mode << " (cap " << r.cap << ", seed " << r.seed << ", via " << r.origin << ")\n\n";
    o << "Lesson " << fmt_int(double(r.lesson)) << " | " << (r.done ? "finished" : "running") << "\n\n";
    o << "**Verdict:** " << verdict(r) << "\n\n";
    o << "| Brain | Test accuracy | Best | Streak | Neurons | Full marks at lesson |\n|---|---|---|---|---|---|\n";
    for (auto& s : r.sides)
        o << "| " << side_label(s.name) << " | " << fmt_pct(s.accuracy) << " | " << fmt_pct(s.best) << " | " << s.streak << " | "
          << s.neurons << " | " << (s.first >= 0 ? fmt_int(double(s.first)) : std::string("not yet")) << " |\n";
    o << "\n";
    return o.str();
}

// ============================================================================
// the journal: everything an agent needs to see what the lab did, on disk and over HTTP
// ============================================================================
class Journal {
public:
    fs::path dir;
    std::string base_url;

    void init(const fs::path& d) {
        dir = d;
        std::error_code ec;
        fs::create_directories(dir / "races", ec);
        // pick up the event counter and history from previous runs so agents see one continuous record
        try {
            std::ifstream f(dir / "history.jsonl");
            std::string line;
            while (std::getline(f, line)) if (!line.empty()) { history_.push_back(line); if (history_.size() > 200) history_.pop_front(); }
        } catch (...) {}
        event("app_started", "{\"version\":" + nb::jstr(kAppVersion) + ",\"engine\":" + nb::jstr(nb_version()) + "}");
    }

    // record one event; data must be a JSON value
    void event(const std::string& type, const std::string& data = "{}", const std::string& race = "") {
        std::lock_guard<std::mutex> g(lock_);
        long long seq = ++seq_;
        JW w;
        w.obj().kv("seq", seq).kv("time", now_iso()).kv("type", type);
        if (!race.empty()) w.kv("race", race);
        w.key("data").raw(data).end_obj();
        events_.push_back({seq, w.out});
        if (events_.size() > 2000) events_.pop_front();
        append_line(dir / "events.jsonl", w.out);
    }

    std::string events_since(long long since, int limit) {
        std::lock_guard<std::mutex> g(lock_);
        std::string o = "{\"latest\":" + std::to_string(seq_) + ",\"events\":[";
        int n = 0;
        bool first = true;
        for (auto& e : events_) {
            if (e.first <= since) continue;
            if (n++ >= limit) break;
            if (!first) o += ',';
            first = false;
            o += e.second;
        }
        return o + "]}";
    }

    void add_history(const RaceView& r) {
        JW w;
        view_to_json(w, r);
        std::string line = w.out;
        {
            std::lock_guard<std::mutex> g(lock_);
            history_.push_back(line);
            if (history_.size() > 200) history_.pop_front();
        }
        append_line(dir / "history.jsonl", line);
    }

    std::string history_json() {
        std::lock_guard<std::mutex> g(lock_);
        std::string o = "[";
        bool first = true;
        for (auto& h : history_) { if (!first) o += ','; first = false; o += h; }
        return o + "]";
    }

    std::vector<std::string> recent_events(size_t n) {
        std::lock_guard<std::mutex> g(lock_);
        std::vector<std::string> out;
        for (size_t i = events_.size() > n ? events_.size() - n : 0; i < events_.size(); i++) out.push_back(events_[i].second);
        return out;
    }

private:
    std::mutex lock_;
    long long seq_ = 0;
    std::deque<std::pair<long long, std::string>> events_;
    std::deque<std::string> history_;
};

static Journal g_journal;

// ============================================================================
// the race store (mirrors python/nodebud/store.py)
// ============================================================================
struct RaceEntry {
    int handle = 0;
    std::string created, origin = "gui/api";
    bool dirty = true, finished_logged = false;
    std::map<std::string, long long> first_seen;  // side -> lesson it first held full marks (for events)
};

class Store {
public:
    void add_dataset_value(const JVal& ds) {
        std::string name = ds.text("name", "");
        if (name.empty() || ds["examples"].type != JVal::Arr || ds["examples"].a.empty())
            throw HttpError(400, "send {\"name\": \"...\", \"examples\": [{\"x\": [numbers], \"y\": answer}, ...]}");
        JVal cfg = obj();
        cfg.o["task"] = str_val("custom");
        cfg.o["dataset"] = ds;
        int h = nb_race_new(dump(cfg).c_str());  // the engine validates it
        if (!h) throw HttpError(400, nb_last_error());
        nb_race_free(h);
        std::lock_guard<std::mutex> g(lock_);
        datasets_[name] = ds;
    }

    std::string add_dataset(const JVal& body) {
        add_dataset_value(body);
        g_journal.event("dataset_added", "{\"name\":" + nb::jstr(body.text("name", "")) + ",\"examples\":" + std::to_string(body["examples"].a.size()) + "}");
        return "{\"name\":" + nb::jstr(body.text("name", "")) + ",\"examples\":" + std::to_string(body["examples"].a.size()) + "}";
    }

    std::string datasets() {
        std::lock_guard<std::mutex> g(lock_);
        JW w;
        w.arr();
        for (auto& d : datasets_) w.obj().kv("name", d.first).kv("examples", (long long)d.second["examples"].a.size()).end_obj();
        w.end_arr();
        return w.out;
    }

    // a dataset given by name becomes the dataset itself
    JVal resolve(JVal config) {
        if (config.type != JVal::Obj) config = obj();
        if (config["dataset"].type == JVal::Str) {
            std::string name = config["dataset"].s;
            std::lock_guard<std::mutex> g(lock_);
            auto it = datasets_.find(name);
            if (it == datasets_.end()) throw HttpError(400, "no dataset called '" + name + "'; POST it to /api/datasets first");
            config.o["dataset"] = it->second;
            if (!config.has("task")) config.o["task"] = str_val("custom");
        }
        return config;
    }

    std::string create(const JVal& body, const std::string& origin = "gui/api") {
        std::string cfg = dump(resolve(body));
        int h = nb_race_new(cfg.c_str());
        if (!h) throw HttpError(400, nb_last_error());
        std::string id;
        int evicted = 0;
        std::string evicted_id;
        {
            std::lock_guard<std::mutex> g(lock_);
            if (races_.size() >= kMaxRaces) {
                auto oldest = races_.begin();
                for (auto it = races_.begin(); it != races_.end(); ++it) if (num(it->first) < num(oldest->first)) oldest = it;
                evicted = oldest->second.handle;
                evicted_id = oldest->first;
                races_.erase(oldest);
            }
            id = "r" + std::to_string(next_++);
            RaceEntry e;
            e.handle = h;
            e.created = now_iso();
            e.origin = origin;
            races_[id] = e;
        }
        if (evicted) nb_race_free(evicted);
        std::string st = take(nb_race_state(h, "summary"));
        RaceView v = view_from_state(id, st);
        JW w;
        w.obj().kv("task", v.task).kv("mode", v.mode).kv("cap", v.cap).kv("seed", v.seed).kv("origin", origin).end_obj();
        g_journal.event("race_created", w.out, id);
        return "{\"id\":" + nb::jstr(id) + ",\"state\":" + st + "}";
    }

    std::string list() {
        std::vector<std::pair<std::string, int>> items = snapshot();
        JW w;
        w.arr();
        for (auto& it : items) {
            char* p = nb_race_state(it.second, "summary");
            if (!p) continue;
            RaceView v = view_from_state(it.first, take(p));
            w.obj().kv("id", it.first).kv("lesson", v.lesson).kv("task", v.task).kv("mode", v.mode).kv("done", v.done).end_obj();
        }
        w.end_arr();
        return w.out;
    }

    std::string remove(const std::string& id) {
        int h = 0;
        RaceEntry e;
        {
            std::lock_guard<std::mutex> g(lock_);
            auto it = races_.find(id);
            if (it == races_.end()) throw HttpError(404, "no race '" + id + "'");
            e = it->second;
            h = e.handle;
            races_.erase(it);
        }
        try {  // keep a final record of the race before it goes
            RaceView v = view_from_state(id, take(nb_race_state(h, "summary")));
            v.origin = e.origin;
            v.created = e.created;
            write_race_file(id, v);
            if (!e.finished_logged) g_journal.add_history(v);
        } catch (...) {}
        nb_race_free(h);
        g_journal.event("race_deleted", "{}", id);
        return "{\"deleted\":" + nb::jstr(id) + "}";
    }

    std::string state(const std::string& id, const std::string& detail) {
        if (detail != "summary" && detail != "view" && detail != "full") throw HttpError(400, "detail must be summary, view or full");
        return take(nb_race_state(handle(id), detail.c_str()));
    }

    std::string step(const std::string& id, long long lessons, const std::string& detail) {
        if (lessons < 0 || lessons > kMaxStep) throw HttpError(400, "lessons must be 0.." + std::to_string(kMaxStep) + " per call");
        if (detail != "summary" && detail != "view" && detail != "full") throw HttpError(400, "detail must be summary, view or full");
        int h = handle(id);
        int ran = lessons ? nb_race_step(h, int(lessons)) : 0;
        if (ran < 0) throw HttpError(400, nb_last_error());
        mark_dirty(id);
        return "{\"ran\":" + std::to_string(ran) + ",\"state\":" + take(nb_race_state(h, detail.c_str())) + "}";
    }

    std::string settings(const std::string& id, const JVal& body) {
        std::string changes = dump(resolve(body));
        std::string out = take(nb_race_settings(handle(id), changes.c_str()));
        mark_dirty(id);
        g_journal.event("settings_changed", changes.size() > 4000 ? "{\"note\":\"large settings change (dataset)\"}" : changes, id);
        return out;
    }

    std::string dna(const std::string& id) { return take(nb_race_dna(handle(id))); }

    std::string instruct(const std::string& id, const JVal& body) {
        std::string text = body.text("instructions", "");
        if (text.find_first_not_of(" \t\r\n") == std::string::npos)
            throw HttpError(400, "send {\"instructions\": \"BUD H1\\nSET calm on\"} (one instruction per line)");
        std::string out = take(nb_race_instruct(handle(id), text.c_str()));
        mark_dirty(id);
        g_journal.event("dna_instructions", "{\"instructions\":" + nb::jstr(text) + ",\"results\":" + out + "}", id);
        return out;
    }

    std::string predict(const std::string& id, const JVal& body) {
        JVal in = obj();
        if (body.has("x")) in.o["x"] = body["x"];
        if (body.has("key")) in.o["key"] = body["key"];
        return take(nb_race_predict(handle(id), dump(in).c_str()));
    }

    std::string teach(const std::string& id, const JVal& body) {
        if (body["examples"].type != JVal::Arr || body["examples"].a.empty()) throw HttpError(400, "send {\"examples\": [{\"x\": [...], \"y\": answer}]}");
        JVal in = obj();
        in.o["examples"] = body["examples"];
        std::string out = take(nb_race_teach(handle(id), dump(in).c_str()));
        mark_dirty(id);
        g_journal.event("taught", "{\"examples\":" + std::to_string(body["examples"].a.size()) + "}", id);
        return out;
    }

    std::string batch(const JVal& body) {
        JVal config = resolve(body["config"].type == JVal::Obj ? body["config"] : obj());
        JVal req = obj();
        req.o["config"] = config;
        JVal seeds;
        seeds.type = JVal::Arr;
        if (body["seeds"].type == JVal::Arr && !body["seeds"].a.empty()) seeds = body["seeds"];
        else {
            int n = int(body.num("races", 20));
            for (int i = 1; i <= n; i++) { JVal s; s.type = JVal::Num; s.n = i; seeds.a.push_back(s); }
        }
        if (seeds.a.size() > 200) throw HttpError(400, "at most 200 races per batch");
        req.o["seeds"] = seeds;
        if (body["threads"].type == JVal::Num) req.o["threads"] = body["threads"];
        g_journal.event("batch_started", "{\"races\":" + std::to_string(seeds.a.size()) + "}");
        std::string out = take(nb_batch(dump(req).c_str()));
        std::string name = "batch_" + stamp_compact() + ".json";
        write_file_atomic(g_journal.dir / "batches" / name, out);
        g_journal.event("batch_finished", "{\"races\":" + std::to_string(seeds.a.size()) + ",\"file\":" + nb::jstr("batches/" + name) + "}");
        return out;
    }

    // ---------- journal flushing: called about once a second by a background thread ----------
    void flush() {
        std::vector<std::pair<std::string, RaceEntry>> dirty;
        {
            std::lock_guard<std::mutex> g(lock_);
            for (auto& r : races_) if (r.second.dirty) { dirty.push_back(r); r.second.dirty = false; }
        }
        for (auto& d : dirty) {
            char* p = nb_race_state(d.second.handle, "summary");
            if (!p) continue;
            RaceView v = view_from_state(d.first, take(p));
            v.origin = d.second.origin;
            v.created = d.second.created;
            write_race_file(d.first, v);
            // announce each brain's first time at full marks, and the race finishing
            for (auto& s : v.sides) {
                if (s.first >= 0 && !d.second.first_seen.count(s.name)) {
                    g_journal.event("full_marks", "{\"brain\":" + nb::jstr(s.name) + ",\"label\":" + nb::jstr(side_label(s.name)) +
                                                      ",\"lesson\":" + std::to_string(s.first) + "}", d.first);
                    set_first_seen(d.first, s.name, s.first);
                }
            }
            if (v.done && !d.second.finished_logged) {
                g_journal.event("race_finished", "{\"verdict\":" + nb::jstr(verdict(v)) + "}", d.first);
                g_journal.add_history(v);
                set_finished(d.first);
            }
        }
        if (!dirty.empty() || report_due_) write_reports();
    }

    void write_reports() {
        report_due_ = false;
        std::vector<RaceView> views = all_views();
        // summary.json: the machine-readable picture
        JW w;
        w.obj().kv("app", kAppName).kv("version", kAppVersion).kv("engine", nb_version()).kv("updated", now_iso()).kv("server", g_journal.base_url);
        w.key("races").arr();
        for (auto& v : views) view_to_json(w, v);
        w.end_arr();
        w.key("history").raw(g_journal.history_json());
        w.end_obj();
        write_file_atomic(g_journal.dir / "summary.json", w.out);
        write_file_atomic(g_journal.dir / "report.md", report_markdown(views));
    }

    std::string report_markdown(const std::vector<RaceView>& views) {
        std::ostringstream o;
        o << "# " << kAppName << " - live results\n\n";
        o << "Updated " << now_iso() << " | engine " << nb_version() << " | server " << g_journal.base_url << "\n\n";
        o << "Eden is a self-growing network (neurons bud mutated copies along rewarded paths, keep short and long-term memory, "
             "release chemical signals, and rewrite their own DNA). It races a standard fixed backprop network on the same lessons "
             "with the same neuron cap. A brain wins by holding full marks for 50 lessons in a row.\n\n";
        o << "## Races open now (" << views.size() << ")\n\n";
        if (views.empty()) o << "_No races open. Start one in the app, or POST /api/races._\n\n";
        for (auto& v : views) o << view_markdown(v);
        o << "## Finished races (most recent last)\n\n";
        std::string hist = g_journal.history_json();
        JVal h;
        try { h = nb::parse_json(hist); } catch (...) {}
        if (h.a.empty()) o << "_None yet._\n\n";
        else {
            o << "| Race | Task / mode | Cap | Verdict |\n|---|---|---|---|\n";
            size_t start = h.a.size() > 25 ? h.a.size() - 25 : 0;
            for (size_t i = start; i < h.a.size(); i++) {
                const JVal& x = h.a[i];
                o << "| " << x.text("id", "?") << " (" << x.text("origin", "") << ") | " << x.text("task", "?") << " / " << x.text("mode", "?")
                  << " | " << (long long)x.num("cap", 0) << " | " << x.text("verdict", "") << " |\n";
            }
            o << "\n";
        }
        o << "## Recent events\n\n```\n";
        for (auto& e : g_journal.recent_events(15)) o << e << "\n";
        o << "```\n\n";
        o << "## For AI agents\n\n"
             "- Read this file, `summary.json` (all races + history), `events.jsonl` (every event), `races/<id>.json`.\n"
             "- Over HTTP: `GET /api/agent/report`, `GET /api/agent/summary`, `GET /api/agent/events?since=<seq>`, full API at `GET /api`.\n"
             "- Drive it: `POST /api/races {\"task\":\"lights\",\"cap\":100}`, `POST /api/races/<id>/step {\"lessons\":3000}`, "
             "`POST /api/races/<id>/dna {\"instructions\":\"GROW class=5\"}`.\n";
        return o.str();
    }

    std::string agent_summary() {
        std::vector<RaceView> views = all_views();
        JW w;
        w.obj().kv("app", kAppName).kv("version", kAppVersion).kv("updated", now_iso()).kv("results_dir", g_journal.dir.string());
        w.key("races").arr();
        for (auto& v : views) view_to_json(w, v);
        w.end_arr();
        w.key("history").raw(g_journal.history_json());
        w.end_obj();
        return w.out;
    }

    std::string agent_report() { return report_markdown(all_views()); }

    void request_report() { report_due_ = true; }

private:
    static long long num(const std::string& id) { return std::atoll(id.c_str() + 1); }

    int handle(const std::string& id) {
        std::lock_guard<std::mutex> g(lock_);
        auto it = races_.find(id);
        if (it == races_.end()) throw HttpError(404, "no race '" + id + "'");
        return it->second.handle;
    }
    void mark_dirty(const std::string& id) {
        std::lock_guard<std::mutex> g(lock_);
        auto it = races_.find(id);
        if (it != races_.end()) it->second.dirty = true;
    }
    void set_first_seen(const std::string& id, const std::string& side, long long lesson) {
        std::lock_guard<std::mutex> g(lock_);
        auto it = races_.find(id);
        if (it != races_.end()) it->second.first_seen[side] = lesson;
    }
    void set_finished(const std::string& id) {
        std::lock_guard<std::mutex> g(lock_);
        auto it = races_.find(id);
        if (it != races_.end()) it->second.finished_logged = true;
    }
    std::vector<std::pair<std::string, int>> snapshot() {
        std::lock_guard<std::mutex> g(lock_);
        std::vector<std::pair<std::string, int>> out;
        for (auto& r : races_) out.push_back({r.first, r.second.handle});
        std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return num(a.first) < num(b.first); });
        return out;
    }
    std::vector<RaceView> all_views() {
        std::vector<std::pair<std::string, RaceEntry>> items;
        {
            std::lock_guard<std::mutex> g(lock_);
            for (auto& r : races_) items.push_back(r);
        }
        std::sort(items.begin(), items.end(), [](auto& a, auto& b) { return num(a.first) < num(b.first); });
        std::vector<RaceView> out;
        for (auto& it : items) {
            char* p = nb_race_state(it.second.handle, "summary");
            if (!p) continue;
            RaceView v = view_from_state(it.first, take(p));
            v.origin = it.second.origin;
            v.created = it.second.created;
            out.push_back(v);
        }
        return out;
    }
    void write_race_file(const std::string& id, const RaceView& v) {
        JW w;
        view_to_json(w, v);
        write_file_atomic(g_journal.dir / "races" / (id + ".json"), w.out);
    }

    std::mutex lock_;
    std::map<std::string, RaceEntry> races_;
    std::map<std::string, JVal> datasets_;
    int next_ = 1;
    std::atomic<bool> report_due_{true};
};

static Store g_store;

// ============================================================================
// resources: where the GUI, the API docs and the results live
// ============================================================================
struct Paths {
    fs::path root, gui, data, results;
};
static Paths g_paths;

static fs::path exe_dir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(sizeof buf / sizeof buf[0]));
    return fs::path(std::wstring(buf, n)).parent_path();
#else
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::current_path() : p.parent_path();
#endif
}

static fs::path first_existing(const std::vector<fs::path>& candidates, const std::string& marker) {
    for (auto& c : candidates) {
        std::error_code ec;
        if (fs::exists(c / marker, ec)) return fs::weakly_canonical(c, ec);
    }
    return {};
}

static void resolve_paths(const std::string& root_override, const std::string& results_override) {
    fs::path root = root_override.empty() ? exe_dir() : fs::path(root_override);
    g_paths.root = root;
    g_paths.gui = first_existing({root / "gui", root / "python" / "nodebud" / "gui", root.parent_path() / "python" / "nodebud" / "gui",
                                  root.parent_path().parent_path() / "python" / "nodebud" / "gui"}, "index.html");
    g_paths.data = first_existing({root / "data", root / "app" / "data", root.parent_path() / "app" / "data",
                                   root.parent_path().parent_path() / "app" / "data"}, "describe.json");
    g_paths.results = results_override.empty() ? root / "results" : fs::path(results_override);
    if (g_paths.gui.empty()) throw std::runtime_error("cannot find the lab GUI (gui/index.html) next to " + root.string());
    if (g_paths.data.empty()) throw std::runtime_error("cannot find the API data (data/describe.json) next to " + root.string());
}

static void load_datasets() {
    fs::path p = g_paths.data / "datasets.json";
    std::error_code ec;
    if (!fs::exists(p, ec)) return;
    JVal list = nb::parse_json(read_file(p));
    for (auto& ds : list.a) {
        try { g_store.add_dataset_value(ds); } catch (const std::exception& e) { std::cerr << "dataset skipped: " << e.what() << "\n"; }
    }
}

// /api with this app's agent endpoints added on top of the engine's own description
static std::string describe_json() {
    JVal d = nb::parse_json(read_file(g_paths.data / "describe.json"));
    JVal app = obj();
    app.o["name"] = str_val(kAppName);
    app.o["version"] = str_val(kAppVersion);
    app.o["server"] = str_val(g_journal.base_url);
    app.o["results_dir"] = str_val(g_journal.dir.string());
    JVal eps = obj();
    eps.o["GET /api/agent/report"] = str_val("Markdown report of every open and finished race, with plain-language verdicts. Start here.");
    eps.o["GET /api/agent/summary"] = str_val("The same as JSON: races, per-brain accuracy, neurons, lesson of full marks, verdicts, history.");
    eps.o["GET /api/agent/events?since=SEQ&limit=N"] = str_val("Everything that happened since event SEQ (race created, full marks, finished, DNA edits, batches).");
    eps.o["GET /api/agent/history"] = str_val("Finished races, newest last (kept across restarts).");
    eps.o["GET /api/health"] = str_val("Liveness check; needs no token.");
    app.o["agent_endpoints"] = eps;
    app.o["files"] = str_val("results/live/report.md, summary.json, events.jsonl, history.jsonl, races/<id>.json, batches/*.json");
    d.o["eden_node_app"] = app;
    std::string out = dump(d);
    replace_all(out, "\"this page\"", nb::jstr(g_journal.base_url));
    return out;
}

static std::string openapi_json() {
    std::string s = read_file(g_paths.data / "openapi.json");
    replace_all(s, "http://127.0.0.1:8765", g_journal.base_url);
    return s;
}

static std::string llms_txt() {
    std::string s = read_file(g_paths.data / "llms.txt");
    replace_all(s, "http://127.0.0.1:8765", g_journal.base_url);
    s += "\n\n## Eden Node Lab (native app) - results for agents\n"
         "- GET /api/agent/report: markdown report of open and finished races with verdicts (start here)\n"
         "- GET /api/agent/summary: the same as JSON\n"
         "- GET /api/agent/events?since=SEQ: event stream (race_created, full_marks, race_finished, dna_instructions, batch_finished)\n"
         "- GET /api/agent/history: finished races across restarts\n"
         "- Files on disk: " + g_journal.dir.string() + " (report.md, summary.json, events.jsonl, history.jsonl, races/, batches/)\n"
         "- Command line: eden-node race --task lights --cap 100 --lessons 20000 prints a JSON result\n";
    return s;
}

static std::string validation_json() {
    std::error_code ec;
    for (fs::path p : {g_paths.root / "results" / "validation.json", g_paths.root.parent_path() / "results" / "validation.json"})
        if (fs::exists(p, ec)) return read_file(p);
    return "{\"available\":false,\"how\":\"run: python run.py validate\"}";
}

// ============================================================================
// HTTP
// ============================================================================
struct Request {
    std::string method, path, query_string, body;
    std::map<std::string, std::string> headers, query;
};
struct Response {
    int code = 200;
    std::string type = "application/json", body;
    std::vector<std::string> extra_headers;
};

static std::string g_token;  // empty = no login (only safe on 127.0.0.1)

static const char* status_text(int c) {
    switch (c) {
        case 200: return "OK";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 404: return "Not Found";
        case 413: return "Payload Too Large";
        default: return "Internal Server Error";
    }
}

static std::string mime(const fs::path& p) {
    std::string e = lower(p.extension().string());
    if (e == ".html") return "text/html; charset=utf-8";
    if (e == ".js") return "text/javascript; charset=utf-8";
    if (e == ".css") return "text/css; charset=utf-8";
    if (e == ".svg") return "image/svg+xml";
    if (e == ".json") return "application/json";
    if (e == ".png") return "image/png";
    if (e == ".ico") return "image/x-icon";
    if (e == ".woff2") return "font/woff2";
    if (e == ".txt" || e == ".md") return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

static bool serve_static(const Request& rq, Response& rs) {
    std::string name;
    if (rq.path == "/" || rq.path == "/index.html") name = "index.html";
    else if (rq.path.rfind("/gui/", 0) == 0) name = rq.path.substr(5);
    else if (rq.path == "/favicon.ico") {
        fs::path ico = g_paths.data / "eden_node.ico";
        std::error_code ec;
        if (!fs::exists(ico, ec)) return false;
        rs.type = "image/x-icon";
        rs.body = read_file(ico);
        return true;
    } else return false;
    if (name.empty() || name.find("..") != std::string::npos || name.find('\\') != std::string::npos || name.find(':') != std::string::npos) return false;
    fs::path target = g_paths.gui / fs::path(name);
    std::error_code ec;
    if (!fs::is_regular_file(target, ec)) return false;
    rs.type = mime(target);
    rs.body = read_file(target);
    return true;
}

static bool authorized(const Request& rq, Response& rs) {
    if (g_token.empty()) return true;
    if (rq.path == "/api/health") return true;
    auto h = rq.headers.find("authorization");
    if (h != rq.headers.end() && h->second == "Bearer " + g_token) return true;
    h = rq.headers.find("x-eden-token");
    if (h != rq.headers.end() && h->second == g_token) return true;
    h = rq.headers.find("cookie");
    if (h != rq.headers.end() && h->second.find("eden_node_token=" + g_token) != std::string::npos) return true;
    auto q = rq.query.find("token");
    if (q != rq.query.end() && q->second == g_token) {  // opening /?token=... once logs the browser in
        rs.extra_headers.push_back("Set-Cookie: eden_node_token=" + g_token + "; Path=/; HttpOnly; SameSite=Lax; Max-Age=31536000");
        return true;
    }
    return false;
}

static std::atomic<bool> g_stop{false};
static std::atomic<bool> g_has_heartbeat{false};
static std::atomic<int64_t> g_last_heartbeat_ms{0};

static inline int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

using Handler = std::function<std::string(const Request&, const JVal&, const std::string&)>;
struct Route { std::string method; std::regex pattern; Handler fn; std::string type = "application/json"; };

static std::vector<Route> build_routes() {
    auto R = [](const std::string& p) { return std::regex("^" + p + "$"); };
    std::string id = "/(r\\d+)";
    std::vector<Route> r;
        r.push_back({"POST", R("/api/heartbeat"), [](auto&, auto&, auto&) {
                     g_last_heartbeat_ms = now_ms();
                     g_has_heartbeat = true;
                     return "{\"ok\":true}"; }});
    r.push_back({"POST", R("/api/shutdown"), [](auto&, auto&, auto&) {
                     g_last_heartbeat_ms = now_ms() - 30000;
                     return "{\"ok\":true}"; }});
    r.push_back({"GET", R("/api/health"), [](auto&, auto&, auto&) {
                     return std::string("{\"ok\":true,\"app\":\"eden-node\",\"version\":\"") + kAppVersion + "\",\"engine\":\"" + nb_version() + "\"}"; }});
    r.push_back({"GET", R("/api"), [](auto&, auto&, auto&) { return describe_json(); }});
    r.push_back({"GET", R("/api/openapi.json"), [](auto&, auto&, auto&) { return openapi_json(); }});
    r.push_back({"GET", R("/api/ideas"), [](auto&, auto&, auto&) { return dump(nb::parse_json(read_file(g_paths.data / "describe.json"))["ideas"]); }});
    r.push_back({"GET", R("/api/races"), [](auto&, auto&, auto&) { return g_store.list(); }});
    r.push_back({"POST", R("/api/races"), [](auto&, const JVal& b, auto&) { return g_store.create(b); }});
    r.push_back({"GET", R("/api/races" + id), [](const Request& q, auto&, const std::string& i) {
                     auto d = q.query.find("detail");
                     return g_store.state(i, d == q.query.end() ? "summary" : d->second); }});
    r.push_back({"DELETE", R("/api/races" + id), [](auto&, auto&, const std::string& i) { return g_store.remove(i); }});
    r.push_back({"POST", R("/api/races" + id + "/step"), [](auto&, const JVal& b, const std::string& i) {
                     return g_store.step(i, (long long)b.num("lessons", 1), b.text("detail", "summary")); }});
    r.push_back({"POST", R("/api/races" + id + "/settings"), [](auto&, const JVal& b, const std::string& i) { return g_store.settings(i, b); }});
    r.push_back({"GET", R("/api/races" + id + "/dna"), [](auto&, auto&, const std::string& i) { return g_store.dna(i); }, "text/plain; charset=utf-8"});
    r.push_back({"POST", R("/api/races" + id + "/dna"), [](auto&, const JVal& b, const std::string& i) { return g_store.instruct(i, b); }});
    r.push_back({"POST", R("/api/races" + id + "/predict"), [](auto&, const JVal& b, const std::string& i) { return g_store.predict(i, b); }});
    r.push_back({"POST", R("/api/races" + id + "/teach"), [](auto&, const JVal& b, const std::string& i) { return g_store.teach(i, b); }});
    r.push_back({"POST", R("/api/batch"), [](auto&, const JVal& b, auto&) { return g_store.batch(b); }});
    r.push_back({"GET", R("/api/datasets"), [](auto&, auto&, auto&) { return g_store.datasets(); }});
    r.push_back({"POST", R("/api/datasets"), [](auto&, const JVal& b, auto&) { return g_store.add_dataset(b); }});
    r.push_back({"GET", R("/llms.txt"), [](auto&, auto&, auto&) { return llms_txt(); }, "text/plain; charset=utf-8"});
    r.push_back({"GET", R("/api/validation"), [](auto&, auto&, auto&) { return validation_json(); }});
    // agent layer
    r.push_back({"GET", R("/api/agent/report"), [](auto&, auto&, auto&) { return g_store.agent_report(); }, "text/markdown; charset=utf-8"});
    r.push_back({"GET", R("/api/agent/summary"), [](auto&, auto&, auto&) { return g_store.agent_summary(); }});
    r.push_back({"GET", R("/api/agent/history"), [](auto&, auto&, auto&) { return g_journal.history_json(); }});
    r.push_back({"GET", R("/api/agent/events"), [](const Request& q, auto&, auto&) {
                     auto s = q.query.find("since");
                     auto l = q.query.find("limit");
                     long long since = s == q.query.end() ? 0 : std::atoll(s->second.c_str());
                     int limit = l == q.query.end() ? 200 : std::max(1, std::min(2000, std::atoi(l->second.c_str())));
                     return g_journal.events_since(since, limit); }});
    return r;
}

static std::vector<Route> g_routes;

static Response handle(const Request& rq) {
    Response rs;
    try {
        if (rq.method == "OPTIONS") { rs.code = 204; rs.type = "text/plain"; return rs; }
        if (!authorized(rq, rs)) {
            rs.code = 401;
            rs.body = "{\"error\":\"this Eden Node server needs a token: open /?token=YOUR_TOKEN once, or send Authorization: Bearer YOUR_TOKEN\"}";
            return rs;
        }
        if (rq.method == "GET" && serve_static(rq, rs)) return rs;
        for (auto& route : g_routes) {
            std::smatch m;
            if (route.method != rq.method || !std::regex_match(rq.path, m, route.pattern)) continue;
            JVal body = rq.method == "POST" ? parse_body(rq.body) : obj();
            rs.body = route.fn(rq, body, m.size() > 1 ? m[1].str() : std::string());
            rs.type = route.type;
            return rs;
        }
        rs.code = 404;
        rs.body = "{\"error\":" + nb::jstr("no endpoint " + rq.method + " " + rq.path + "; see GET /api") + "}";
    } catch (const HttpError& e) {
        rs = Response();
        rs.code = e.code;
        rs.body = "{\"error\":" + nb::jstr(e.what()) + "}";
    } catch (const std::exception& e) {
        rs = Response();
        rs.code = 400;
        rs.body = "{\"error\":" + nb::jstr(e.what()) + "}";
    }
    return rs;
}

static bool send_all(sock_t s, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        int n = send(s, data.data() + sent, int(std::min<size_t>(data.size() - sent, 1 << 20)), 0);
        if (n <= 0) return false;
        sent += size_t(n);
    }
    return true;
}

static void serve_connection(sock_t s) {
    std::string buf;
    char chunk[16384];
    size_t header_end = std::string::npos;
    while (header_end == std::string::npos) {
        int n = recv(s, chunk, sizeof chunk, 0);
        if (n <= 0) { CLOSESOCK(s); return; }
        buf.append(chunk, size_t(n));
        header_end = buf.find("\r\n\r\n");
        if (buf.size() > 65536 && header_end == std::string::npos) { CLOSESOCK(s); return; }
    }
    Request rq;
    std::istringstream hs(buf.substr(0, header_end));
    std::string line, target, version;
    std::getline(hs, line);
    {
        std::istringstream ls(line);
        ls >> rq.method >> target >> version;
    }
    while (std::getline(hs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t c = line.find(':');
        if (c == std::string::npos) continue;
        std::string v = line.substr(c + 1);
        v.erase(0, v.find_first_not_of(' '));
        rq.headers[lower(line.substr(0, c))] = v;
    }
    size_t q = target.find('?');
    rq.path = url_decode(target.substr(0, q));
    if (q != std::string::npos) {
        rq.query_string = target.substr(q + 1);
        std::istringstream qs(rq.query_string);
        std::string kv;
        while (std::getline(qs, kv, '&')) {
            size_t e = kv.find('=');
            if (e == std::string::npos) rq.query[url_decode(kv)] = "";
            else rq.query[url_decode(kv.substr(0, e))] = url_decode(kv.substr(e + 1));
        }
    }
    size_t length = 0;
    auto cl = rq.headers.find("content-length");
    if (cl != rq.headers.end()) length = size_t(std::strtoull(cl->second.c_str(), nullptr, 10));
    Response rs;
    if (length > kMaxBody) {
        rs.code = 413;
        rs.body = "{\"error\":\"request body too large\"}";
    } else {
        rq.body = buf.substr(header_end + 4);
        while (rq.body.size() < length) {
            int n = recv(s, chunk, sizeof chunk, 0);
            if (n <= 0) break;
            rq.body.append(chunk, size_t(n));
        }
        if (rq.body.size() > length) rq.body.resize(length);
        rs = handle(rq);
    }
    std::ostringstream out;
    out << "HTTP/1.1 " << rs.code << " " << status_text(rs.code) << "\r\n"
        << "Content-Type: " << rs.type << "\r\n"
        << "Content-Length: " << rs.body.size() << "\r\n"
        << "Cache-Control: no-store\r\n"
        << "Access-Control-Allow-Origin: *\r\n"
        << "Access-Control-Allow-Headers: Content-Type, Authorization, X-Eden-Token\r\n"
        << "Access-Control-Allow-Methods: GET, POST, DELETE, OPTIONS\r\n"
        << "Server: eden-node/" << kAppVersion << "\r\n";
    for (auto& h : rs.extra_headers) out << h << "\r\n";
    out << "Connection: close\r\n\r\n";
    send_all(s, out.str() + rs.body);
#ifdef _WIN32
    shutdown(s, SD_SEND);
#else
    shutdown(s, SHUT_WR);
#endif
    CLOSESOCK(s);
}

static sock_t listen_on(const std::string& host, int port) {
    sock_t s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == BAD_SOCK) return BAD_SOCK;
#ifdef _WIN32
    BOOL excl = TRUE;  // never share a port with another program
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof excl);
#else
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(port));
    if (host == "0.0.0.0" || host.empty()) a.sin_addr.s_addr = htonl(INADDR_ANY);
    else if (inet_pton(AF_INET, host == "localhost" ? "127.0.0.1" : host.c_str(), &a.sin_addr) != 1) { CLOSESOCK(s); return BAD_SOCK; }
    if (bind(s, (sockaddr*)&a, sizeof a) != 0 || listen(s, 64) != 0) { CLOSESOCK(s); return BAD_SOCK; }
    return s;
}

// Is an Eden Node server already answering on this port? (so a second launch just opens a window)
static bool eden_node_running(int port) {
    sock_t s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == BAD_SOCK) return false;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(port));
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    bool ok = false;
    if (connect(s, (sockaddr*)&a, sizeof a) == 0) {
        send_all(s, "GET /api/health HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
        std::string got;
        char b[2048];
        int n;
        while ((n = recv(s, b, sizeof b, 0)) > 0) got.append(b, size_t(n));
        ok = got.find("\"app\":\"eden-node\"") != std::string::npos;
    }
    CLOSESOCK(s);
    return ok;
}



static void accept_loop(sock_t ls) {
    while (!g_stop) {
        sock_t c = accept(ls, nullptr, nullptr);
        if (c == BAD_SOCK) { if (g_stop) break; continue; }
        std::thread(serve_connection, c).detach();
    }
}

static void flusher_loop() {
    while (!g_stop) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        try { g_store.flush(); } catch (const std::exception& e) { std::cerr << "journal: " << e.what() << "\n"; }
    }
}

// ============================================================================
// command line
// ============================================================================
struct Options {
    std::string cmd = "app", host = "127.0.0.1", root, results, token;
    int port = 8765;
    bool open = false, same_size = false;
    std::string task = "lights", mode = "teacher", ideas_off, dataset;
    long long cap = 100, seed = 1, lessons = 20000, races = 20, threads = 0;
};

static void usage() {
    std::cout <<
        "Eden Node Lab " << kAppVersion << " (engine " << nb_version() << ")\n\n"
        "  eden-node serve  [--host 127.0.0.1] [--port 8765] [--token SECRET] [--open]   run the lab server\n"
        "  eden-node race   [--task lights|recite|math|colors|letters|digits] [--mode teacher|reward] [--cap 100] [--seed 1]\n"
        "                   [--same-size] [--lessons 20000] [--ideas-off budding,sleep]       one race, JSON result\n"
        "  eden-node batch  [same race options] [--races 20] [--threads N]                    many races, JSON result\n"
        "  eden-node report                                                                   print results/live/report.md\n"
        "  eden-node version\n\n"
        "Common: --root DIR (where gui/ and data/ live), --results DIR (default ROOT/results).\n"
        "The token can also come from the EDEN_NODE_TOKEN environment variable. Without a token, only bind 127.0.0.1.\n";
}

static Options parse_args(const std::vector<std::string>& args) {
    Options o;
    size_t i = 0;
    if (!args.empty() && args[0].rfind("--", 0) != 0) o.cmd = args[i++];
    auto val = [&](const std::string& flag) -> std::string {
        if (i + 1 >= args.size()) throw std::runtime_error(flag + " needs a value");
        return args[++i];
    };
    for (; i < args.size(); i++) {
        const std::string& a = args[i];
        if (a == "--host") o.host = val(a);
        else if (a == "--port") o.port = std::atoi(val(a).c_str());
        else if (a == "--root") o.root = val(a);
        else if (a == "--results") o.results = val(a);
        else if (a == "--token") o.token = val(a);
        else if (a == "--open") o.open = true;
        else if (a == "--task") o.task = val(a);
        else if (a == "--mode") o.mode = val(a);
        else if (a == "--cap") o.cap = std::atoll(val(a).c_str());
        else if (a == "--seed") o.seed = std::atoll(val(a).c_str());
        else if (a == "--lessons") o.lessons = std::atoll(val(a).c_str());
        else if (a == "--races") o.races = std::atoll(val(a).c_str());
        else if (a == "--threads") o.threads = std::atoll(val(a).c_str());
        else if (a == "--same-size") o.same_size = true;
        else if (a == "--ideas-off") o.ideas_off = val(a);
        else if (a == "--help" || a == "-h") o.cmd = "help";
        else throw std::runtime_error("unknown option " + a + " (try --help)");
    }
    if (const char* t = std::getenv("EDEN_NODE_TOKEN")) if (o.token.empty()) o.token = t;
    return o;
}

static JVal race_config(const Options& o) {
    JVal c = obj();
    auto num = [](double v) { JVal x; x.type = JVal::Num; x.n = v; return x; };
    if (o.task == "digits") {  // the bundled real dataset
        c.o["task"] = str_val("custom");
        c.o["dataset"] = str_val("digits");
    } else c.o["task"] = str_val(o.task);
    c.o["mode"] = str_val(o.mode);
    c.o["cap"] = num(double(o.cap));
    c.o["seed"] = num(double(o.seed));
    if (o.same_size) c.o["eden_start"] = str_val("same");
    if (!o.ideas_off.empty()) {
        JVal ideas = obj();
        std::istringstream ss(o.ideas_off);
        std::string k;
        while (std::getline(ss, k, ',')) if (!k.empty()) { JVal f; f.type = JVal::Bool; f.b = false; ideas.o[k] = f; }
        c.o["ideas"] = ideas;
    }
    return c;
}

static void init_core(const Options& o, const std::string& base_url) {
    resolve_paths(o.root, o.results);
    g_journal.base_url = base_url;
    g_journal.init(g_paths.results / "live");
    load_datasets();
    g_routes = build_routes();
}

static int cmd_race(const Options& o) {
    init_core(o, "(command line)");
    JVal cfg = race_config(o);
    std::string created = g_store.create(cfg, "cli");
    std::string id = nb::parse_json(created).text("id", "r1");
    long long done_lessons = 0;
    bool finished = false;
    while (done_lessons < o.lessons && !finished) {
        long long n = std::min<long long>(2000, o.lessons - done_lessons);
        std::string st = g_store.step(id, n, "summary");
        done_lessons += n;
        finished = nb::parse_json(st)["state"].flag("done", false);
    }
    g_store.flush();
    std::string state = g_store.state(id, "summary");
    RaceView v = view_from_state(id, state);
    v.origin = "cli";
    JW w;
    w.obj().kv("verdict", verdict(v)).key("race");
    view_to_json(w, v);
    w.key("results_dir").str(g_journal.dir.string()).end_obj();
    std::string file = "cli_race_" + stamp_compact() + ".json";
    write_file_atomic(g_journal.dir / "races" / file, w.out);
    if (!v.done) g_journal.add_history(v);
    g_store.write_reports();
    std::cout << w.out << std::endl;
    return 0;
}

static int cmd_batch(const Options& o) {
    init_core(o, "(command line)");
    JVal body = obj();
    body.o["config"] = race_config(o);
    JVal n;
    n.type = JVal::Num;
    n.n = double(o.races);
    body.o["races"] = n;
    if (o.threads > 0) { JVal t; t.type = JVal::Num; t.n = double(o.threads); body.o["threads"] = t; }
    std::cout << g_store.batch(body) << std::endl;
    g_store.write_reports();
    return 0;
}

static int cmd_report(const Options& o) {
    resolve_paths(o.root, o.results);
    fs::path p = g_paths.results / "live" / "report.md";
    std::error_code ec;
    if (!fs::exists(p, ec)) { std::cout << "No report yet: run a race first.\n"; return 1; }
    std::cout << read_file(p);
    return 0;
}

// start the server; returns the bound port or throws
static std::pair<sock_t, int> start_server(Options& o, bool search_free_port) {
    sock_t ls = BAD_SOCK;
    int port = o.port;
    for (int tries = 0; tries < (search_free_port ? 20 : 1) && ls == BAD_SOCK; tries++, port++) ls = listen_on(o.host, port);
    if (ls == BAD_SOCK) throw std::runtime_error("cannot listen on " + o.host + ":" + std::to_string(o.port) + " (port busy?)");
    port--;
    std::string shown = (o.host == "0.0.0.0" || o.host.empty()) ? "127.0.0.1" : o.host;
    init_core(o, "http://" + shown + ":" + std::to_string(port));
    g_token = o.token;
    std::thread(accept_loop, ls).detach();
    std::thread(flusher_loop).detach();
    return {ls, port};
}

#ifdef _WIN32
// ---------------------------------------------------------------------------
// Windows: open the lab in its own app window (Edge or Chrome in --app mode) and wait for it to close
// ---------------------------------------------------------------------------
static std::wstring widen(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(size_t(n > 0 ? n - 1 : 0), L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    return w;
}

static std::wstring find_app_browser() {
    std::vector<std::wstring> c;
    for (const wchar_t* env : {L"ProgramFiles(x86)", L"ProgramFiles", L"LOCALAPPDATA"}) {
        wchar_t buf[MAX_PATH];
        DWORD n = GetEnvironmentVariableW(env, buf, MAX_PATH);
        if (!n || n >= MAX_PATH) continue;
        std::wstring b(buf);
        c.push_back(b + L"\\Microsoft\\Edge\\Application\\msedge.exe");
        c.push_back(b + L"\\Google\\Chrome\\Application\\chrome.exe");
        c.push_back(b + L"\\BraveSoftware\\Brave-Browser\\Application\\brave.exe");
    }
    for (auto& p : c) if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
    return L"";
}

static void open_window_and_wait(const std::string& url) {
    std::wstring browser = find_app_browser();
    if (!browser.empty()) {
        wchar_t buf[MAX_PATH];
        DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
        std::wstring profile = (n && n < MAX_PATH ? std::wstring(buf) : std::wstring(L".")) + L"\\EdenNodeLab\\window";
        std::wstring cmd = L"\"" + browser + L"\" --app=" + widen(url) + L" --user-data-dir=\"" + profile +
                           L"\" --no-first-run --no-default-browser-check --window-size=1440,940";
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, INFINITE);  // our own browser profile, so this is the window's process
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return;
        }
    }
    // no Edge/Chrome: use the default browser and keep running until the user says stop
    ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    MessageBoxW(nullptr, (L"Eden Node Lab is running at " + widen(url) + L"\n\nClick OK to stop it.").c_str(), L"Eden Node Lab",
                MB_OK | MB_ICONINFORMATION);
}

static void fatal_box(const std::string& msg) {
    MessageBoxW(nullptr, widen(msg).c_str(), L"Eden Node Lab", MB_OK | MB_ICONERROR);
}
#endif

static int run(const std::vector<std::string>& args, bool gui_launcher) {
    Options o = parse_args(args);
    if (o.cmd == "help") { usage(); return 0; }
    if (o.cmd == "version") { std::cout << kAppName << " " << kAppVersion << " (engine " << nb_version() << ")\n"; return 0; }
    if (o.cmd == "race") return cmd_race(o);
    if (o.cmd == "batch") return cmd_batch(o);
    if (o.cmd == "report") return cmd_report(o);
#ifndef _WIN32
    if (o.cmd == "app") o.cmd = "serve";  // no desktop window on servers
#endif
    if (o.cmd == "serve") {
        if (o.token.empty() && o.host != "127.0.0.1" && o.host != "localhost")
            std::cerr << "warning: no --token; anyone who can reach " << o.host << ":" << o.port << " can drive this lab.\n";
        auto [ls, port] = start_server(o, false);
        (void)ls;
        std::string url = g_journal.base_url;
        std::cout << kAppName << " running at " << url << "  (API " << url << "/api, agents " << url << "/api/agent/report)\n"
                  << "Results journal: " << g_journal.dir.string() << "\n" << std::flush;
#ifdef _WIN32
        if (o.open) ShellExecuteW(nullptr, L"open", widen(url + (o.token.empty() ? "" : "/?token=" + o.token)).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
        while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(500));
        return 0;
    }
    if (o.cmd == "app") {
#ifdef _WIN32
        (void)gui_launcher;
        if (eden_node_running(o.port)) {  // already open: just show another window
            open_window_and_wait("http://127.0.0.1:" + std::to_string(o.port));
            return 0;
        }
        auto [ls, port] = start_server(o, true);
        (void)ls;
        open_window_and_wait("http://127.0.0.1:" + std::to_string(port));
        g_stop = true;
        try { g_store.write_reports(); } catch (...) {}
        g_journal.event("app_closed");
        return 0;
#else
        (void)gui_launcher;
#endif
    }
    usage();
    return 2;
}

#ifdef _WIN32
static std::vector<std::string> utf8_args() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> out;
    for (int i = 1; i < argc; i++) {
        int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s(size_t(n > 0 ? n - 1 : 0), '\0');
        if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &s[0], n, nullptr, nullptr);
        out.push_back(s);
    }
    LocalFree(argv);
    return out;
}
#endif

#if defined(_WIN32) && defined(EDEN_GUI_APP)
// EdenNode.exe: the double-click desktop app (no console window)
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    try {
        return run(utf8_args(), true);
    } catch (const std::exception& e) {
        fatal_box(std::string("Eden Node Lab could not start:\n\n") + e.what());
        return 1;
    }
}
#else
// eden-node(.exe): the command-line / server build
int main(int argc, char** argv) {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    std::vector<std::string> args = utf8_args();
    (void)argc; (void)argv;
#else
    signal(SIGPIPE, SIG_IGN);
    std::vector<std::string> args(argv + 1, argv + argc);
    auto stop = [](int) { g_stop = true; };
    signal(SIGINT, stop);
    signal(SIGTERM, stop);
#endif
    if (args.empty()) args.push_back("serve");
    try {
        return run(args, false);
    } catch (const std::exception& e) {
        std::cerr << "eden-node: " << e.what() << "\n";
        return 1;
    }
}
#endif
