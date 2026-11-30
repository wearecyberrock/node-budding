// The C API: JSON in, JSON out, one lock around the race table.
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>
#ifndef NB_NO_THREADS
#include <mutex>
#include <thread>
#endif

#include "eden.hpp"
#include "nodebud.h"

using namespace nb;

namespace {
#ifdef NB_NO_THREADS
struct NoLock { void lock() {} void unlock() {} };
using Mutex = NoLock;
template <class M> struct Guard { explicit Guard(M&) {} };
unsigned cores() { return 1; }
#else
using Mutex = std::mutex;
template <class M> using Guard = std::lock_guard<M>;
unsigned cores() { return std::max(1u, std::thread::hardware_concurrency()); }
#endif
// the table lock is held only to look a race up; each race has its own lock, so races run in parallel
struct Entry {
    std::unique_ptr<Race> race;
    Mutex lock;
};
Mutex g_lock;
std::map<int, std::shared_ptr<Entry>> g_races;
int g_next = 1;
#ifdef NB_NO_THREADS
std::string g_error;
#else
thread_local std::string g_error;
#endif

char* dup(const std::string& s) {
    char* p = static_cast<char*>(std::malloc(s.size() + 1));
    std::memcpy(p, s.c_str(), s.size() + 1);
    return p;
}
std::shared_ptr<Entry> entry(int h) {
    Guard<Mutex> g(g_lock);
    auto it = g_races.find(h);
    if (it == g_races.end()) throw std::runtime_error("no race with handle " + std::to_string(h));
    return it->second;
}
// run f(race) under that race's own lock; errors become NULL plus nb_last_error()
template <class F> char* guarded(int h, F f) {
    try {
        auto e = entry(h);
        Guard<Mutex> g(e->lock);
        return dup(f(e->race.get()));
    } catch (const std::exception& ex) {
        g_error = ex.what();
        return nullptr;
    }
}
Example example_from(const JVal& j, const Task& task) {
    Example e;
    if (j["x"].type == JVal::Arr) for (const auto& v : j["x"].a) e.x.push_back(v.n);
    std::string key = j.text("key", "");
    if (e.x.empty() && task.name == "lights" && key.size() == 10) {
        int mask = 0;
        for (int i = 0; i < 10; i++) if (key[i] == '1') mask |= 1 << i;
        e = lights_example(mask);
    }
    if (int(e.x.size()) != task.n_in) throw std::runtime_error("input needs " + std::to_string(task.n_in) + " numbers in \"x\"");
    if (e.key.empty()) {
        if (!key.empty()) e.key = key;
        else if (task.name == "lights") {
            e.key.assign(10, '0');
            for (int i = 0; i < 10; i++) if (e.x[i] > 0.5) e.key[i] = '1';
        } else if (task.name == "recite") {
            for (int i = 0; i < 10; i++) if (e.x[i] > 0.5) e.key = "after-" + std::to_string(i);
        } else for (size_t i = 0; i < e.x.size(); i++) e.key += (i ? "," : "") + jnum(e.x[i]);
    }
    e.y = int(j.num("y", -1));
    return e;
}
}  // namespace

extern "C" {

const char* nb_version(void) { return kVersion; }
char* nb_alloc(int size) { return static_cast<char*>(std::malloc(size_t(size > 0 ? size : 1))); }
const char* nb_last_error(void) { return g_error.c_str(); }
void nb_set_error(const char* message) { g_error = message ? message : ""; }
void nb_free(char* s) { std::free(s); }

int nb_race_new(const char* config_json) {
    try {
        RaceConfig c = RaceConfig::from_json(parse_json(config_json && *config_json ? config_json : "{}"));
        auto e = std::make_shared<Entry>();
        e->race = std::make_unique<Race>(c);
        Guard<Mutex> g(g_lock);
        int h = g_next++;
        g_races[h] = e;
        return h;
    } catch (const std::exception& e) {
        g_error = e.what();
        return 0;
    }
}

void nb_race_free(int h) {
    Guard<Mutex> g(g_lock);
    g_races.erase(h);
}

int nb_race_step(int h, int n) {
    try {
        auto e = entry(h);
        Guard<Mutex> g(e->lock);
        Race* r = e->race.get();
        int done = 0;
        while (done < n) { r->step(); done++; }  // a finished race keeps training; 'done' is in the state
        return done;
    } catch (const std::exception& e) {
        g_error = e.what();
        return -1;
    }
}

char* nb_race_state(int h, const char* detail) {
    return guarded(h, [&](Race* r) { return r->state_json(detail ? detail : "summary"); });
}

char* nb_race_dna(int h) {
    return guarded(h, [&](Race* r) { return r->eden ? r->eden->dna() : ""; });
}

char* nb_race_instruct(int h, const char* text) {
    return guarded(h, [&](Race* r) {
        if (!r->eden) return std::string("{\"results\":[]}");
        auto res = r->eden->execute(text ? text : "", "api");
        JW w;
        w.obj().key("results").arr();
        for (auto& x : res) w.obj().kv("line", x.line).kv("ok", x.ok).kv("message", x.msg).end_obj();
        w.end_arr().end_obj();
        return w.out;
    });
}

char* nb_race_predict(int h, const char* input) {
    return guarded(h, [&](Race* r) {
        Example e = example_from(parse_json(input ? input : "{}"), *r->task);
        JW w;
        w.obj();
        w.key("input").obj().kv("key", e.key).end_obj();
        for (auto& s : r->sides) {
            int a = s.brain->answer(e);
            w.key(s.name).obj().kv("answer", a);
            if (auto* eb = dynamic_cast<EdenBrain*>(s.brain)) {
                w.key("p").arr();
                for (double v : eb->p_all) w.num(v);
                w.end_arr();
                w.kv("memory", eb->matched_id).kv("wiring_alone", eb->net_answer(e));
            } else if (auto* sb = dynamic_cast<StandardBrain*>(s.brain)) {
                w.key("p").arr();
                for (double v : sb->p) w.num(v);
                w.end_arr();
            }
            w.end_obj();
        }
        w.end_obj();
        return w.out;
    });
}

char* nb_race_teach(int h, const char* lessons) {
    return guarded(h, [&](Race* r) {
        JVal j = parse_json(lessons ? lessons : "{}");
        std::vector<Example> list;
        for (const auto& item : j["examples"].a) {
            Example e = example_from(item, *r->task);
            if (e.y < 0) throw std::runtime_error("each example needs \"y\", the right answer");
            list.push_back(e);
        }
        r->teach(list);
        return r->state_json("summary");
    });
}

char* nb_race_settings(int h, const char* settings) {
    return guarded(h, [&](Race* r) {
        JVal j = parse_json(settings ? settings : "{}");
        if (j["ideas"].type == JVal::Obj)
            for (auto& [k, v] : j["ideas"].o) r->set_idea(k, v.b);
        if (j["params"].type == JVal::Obj && r->eden) {
            for (auto& [k, v] : j["params"].o) {
                if (!r->eden->P.set(k, v.n))
                    throw std::runtime_error("unknown Eden parameter '" + k + "'");
                bool found = false;
                for (auto& p : r->cfg.params) { if (p.first == k) { p.second = v.n; found = true; break; } }
                if (!found) r->cfg.params.push_back({k, v.n});
                r->eden->log("setting", "parameter '" + k + "' updated to " + std::to_string(v.n));
            }
        }
        if (j["solo"].type == JVal::Str) r->cfg.solo = j["solo"].s;
        if (j["fair"].type == JVal::Bool) r->cfg.fair = j["fair"].b;
        if (j["mode"].type == JVal::Str) {
            if (j["mode"].s != "teacher" && j["mode"].s != "reward") throw std::runtime_error("mode must be teacher or reward");
            r->cfg.mode = j["mode"].s;
        }
        if (j["cap"].type == JVal::Num) {
            int c = int(j.num("cap", r->cfg.cap));
            if (c >= 2 && c <= 2000) {
                r->cfg.cap = c;
                if (r->eden && r->cfg.eden_cap == 0) r->eden->cap = c;
            }
        }
        if (j["eden_cap"].type == JVal::Num) {
            int c = int(j.num("eden_cap", r->cfg.eden_cap));
            if (c >= 2 && c <= 2000) {
                r->cfg.eden_cap = c;
                if (r->eden) r->eden->cap = c;
            }
        }
        if (j["std_cap"].type == JVal::Num) {
            int c = int(j.num("std_cap", r->cfg.std_cap));
            if (c >= 2 && c <= 2000) r->cfg.std_cap = c;
        }
        if (j["eden_start"].type == JVal::Num) {
            r->cfg.eden_start = int(j.num("eden_start", r->cfg.eden_start));
        }
        if (j["task"].type == JVal::Str && j["task"].s != r->cfg.task) {
            RaceConfig c = r->cfg;
            c.task = j["task"].s;
            if (j["dataset"].type == JVal::Obj) {
                c = RaceConfig::from_json(j);
                c.seed = r->cfg.seed;
            }
            r->set_task(c);
        }
        return r->state_json("summary");
    });
}

char* nb_batch(const char* request) {
    try {
        JVal j = parse_json(request ? request : "{}");
        RaceConfig c = RaceConfig::from_json(j["config"]);
        if (j["config"].type != JVal::Obj || !j["config"].has("control")) c.control = true;
        std::vector<uint32_t> seeds;
        for (const auto& v : j["seeds"].a) seeds.push_back(uint32_t(v.n));
        if (seeds.empty()) for (uint32_t s = 1; s <= 20; s++) seeds.push_back(s);
        int threads = int(j.num("threads", double(cores())));
        return dup(batch_json(c, run_batch(c, seeds, threads)));
    } catch (const std::exception& e) {
        g_error = e.what();
        return nullptr;
    }
}

}  // extern "C"
