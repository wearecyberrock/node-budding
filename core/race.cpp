// A race: both brains get the same lessons; a brain finishes when it holds full marks.
#include <algorithm>
#include <chrono>
#include <stdexcept>
#ifndef NB_NO_THREADS  // WebAssembly builds run single-threaded; the browser uses workers instead
#include <atomic>
#include <mutex>
#include <thread>
#endif

#include "eden.hpp"

namespace nb {

const std::vector<std::string>& Ideas::names() {
    static const std::vector<std::string> n = {"budding", "mutation", "ram", "ltm", "sleep", "dormant", "regression",
                                               "shortcuts", "cleanup", "nodenites", "base_chem", "memnites", "observer",
                                               "myelin"};
    return n;
}
bool* Ideas::get(const std::string& n) {
    bool* f[] = {&budding, &mutation, &ram, &ltm, &sleep, &dormant, &regression, &shortcuts, &cleanup, &nodenites,
                 &base_chem, &memnites, &observer, &myelin};
    const auto& all = names();
    for (size_t i = 0; i < all.size(); i++) if (all[i] == n) return f[i];
    return nullptr;
}
bool Ideas::any() const {
    Ideas c = *this;
    for (auto& n : names()) if (*c.get(n)) return true;
    return false;
}
Ideas Ideas::none() {
    Ideas i;
    for (auto& n : names()) *i.get(n) = false;
    return i;
}

static std::shared_ptr<Dataset> dataset_from_json(const JVal& d) {
    auto ds = std::make_shared<Dataset>();
    ds->name = d.text("name", "data");
    const JVal& ex = d["examples"];
    if (ex.type != JVal::Arr || ex.a.empty()) throw std::runtime_error("dataset needs a non-empty \"examples\" list");
    int max_y = 0;
    for (const auto& e : ex.a) {
        Example x;
        for (const auto& v : e["x"].a) x.x.push_back(v.n);
        x.y = int(e.num("y", -1));
        if (x.x.empty() || x.y < 0) throw std::runtime_error("each example needs \"x\" (numbers) and \"y\" (answer 0, 1, 2, ...)");
        if (ds->n_in == 0) ds->n_in = int(x.x.size());
        if (int(x.x.size()) != ds->n_in) throw std::runtime_error("every example must have the same number of inputs");
        x.key = e.text("key", "");
        if (x.key.empty())
            for (size_t i = 0; i < x.x.size(); i++) x.key += (i ? "," : "") + jnum(x.x[i]);
        max_y = std::max(max_y, x.y);
        ds->examples.push_back(x);
    }
    ds->n_out = std::max(int(d.num("n_out", 0)), max_y + 1);
    if (ds->n_in > 256 || ds->n_out > 64) throw std::runtime_error("datasets are limited to 256 inputs and 64 answers");
    return ds;
}

RaceConfig RaceConfig::from_json(const JVal& j) {
    RaceConfig c;
    if (j.type != JVal::Obj) return c;
    c.task = j.text("task", c.task);
    c.solo = j.text("solo", c.solo);
    c.mode = j.text("mode", c.mode);
    if (c.mode != "teacher" && c.mode != "reward") throw std::runtime_error("mode must be teacher or reward");
    c.seed = uint32_t(j.num("seed", c.seed));
    c.lr = j.num("lr", c.lr);
    c.std_lr = j.num("std_lr", c.std_lr);
    c.cap = int(j.num("cap", c.cap));
    if (c.cap < 2 || c.cap > 2000) throw std::runtime_error("cap must be between 2 and 2000 thinking neurons");
    c.eden_cap = int(j.num("eden_cap", c.eden_cap));
    c.std_cap = int(j.num("std_cap", c.std_cap));
    if (c.eden_cap > 0 && (c.eden_cap < 2 || c.eden_cap > 2000))
        throw std::runtime_error("eden_cap must be between 2 and 2000 thinking neurons");
    if (c.std_cap > 0 && (c.std_cap < 2 || c.std_cap > 2000))
        throw std::runtime_error("std_cap must be between 2 and 2000 thinking neurons");
    const JVal& es = j["eden_start"];
    if (es.type == JVal::Str) c.eden_start = es.s == "same" ? -1 : 6;
    else if (es.type == JVal::Num) c.eden_start = int(es.n);
    c.std_schedule = j.text("std_schedule", c.std_schedule);
    c.std_tau = j.num("std_tau", c.std_tau);
    c.fair = j.flag("fair", c.fair);
    c.control = j.flag("control", c.control);
    c.batch = j.flag("batch", c.batch);
    c.max_lessons = int(j.num("max_lessons", c.max_lessons));
    c.hold = std::max(1, int(j.num("hold", c.hold)));
    c.eval_every = std::max(1, int(j.num("eval_every", c.eval_every)));
    c.pass = j.num("pass", c.pass);
    if (j["ideas"].type == JVal::Obj)
        for (auto& [k, v] : j["ideas"].o) {
            bool* f = c.ideas.get(k);
            if (!f) throw std::runtime_error("unknown idea '" + k + "'");
            *f = v.b;
        }
    if (j["params"].type == JVal::Obj)
        for (auto& [k, v] : j["params"].o) {
            EdenParams probe;
            if (!probe.set(k, v.n)) throw std::runtime_error("unknown Eden setting '" + k + "'");
            c.params.push_back({k, v.n});
        }
    if (j["dataset"].type == JVal::Obj) c.dataset = dataset_from_json(j["dataset"]);
    return c;
}

void RaceConfig::to_json(JW& w) const {
    w.obj();
    w.kv("task", task).kv("solo", solo).kv("mode", mode).kv("seed", long(seed)).kv("lr", lr).kv("std_lr", std_lr > 0 ? std_lr : lr).kv("cap", cap).kv("eden_cap", eden_cap).kv("std_cap", std_cap);
    if (eden_start < 0) w.kv("eden_start", "same"); else w.kv("eden_start", eden_start);
    w.kv("std_schedule", std_schedule).kv("std_tau", std_tau).kv("fair", fair).kv("control", control);
    w.kv("max_lessons", max_lessons).kv("hold", hold).kv("eval_every", eval_every).kv("pass", pass);
    w.key("ideas").obj();
    Ideas c = ideas;
    for (auto& n : Ideas::names()) w.kv(n, *c.get(n));
    w.end_obj();
    if (!params.empty()) {
        w.key("params").obj();
        for (auto& [k, v] : params) w.kv(k, v);
        w.end_obj();
    }
    if (dataset) w.kv("dataset", dataset->name);
    w.end_obj();
}

Race::Race(const RaceConfig& c) : cfg(c), data(c.seed * 7919u + 13u) {
    task = make_task(cfg);
    auto add = [&](Brain* b, const char* name) { Side s; s.brain = b; s.name = name; sides.push_back(s); };
    if (cfg.solo != "std") {
        eden = std::make_unique<EdenBrain>(cfg.seed * 31 + 1, task->n_in, task->n_out, cfg, cfg.ideas);
        add(eden.get(), "eden");
    }
    if (cfg.solo != "eden") {
        int scap = cfg.std_cap > 0 ? cfg.std_cap : cfg.cap;
        std_ai = std::make_unique<StandardBrain>(cfg.seed * 31 + 2, task->n_in, task->n_out, scap,
                                                 cfg.std_lr > 0 ? cfg.std_lr : cfg.lr, cfg.std_schedule, cfg.std_tau);
        add(std_ai.get(), "std");
    }
    if (cfg.control && cfg.solo != "std") {
        ctrl = std::make_unique<EdenBrain>(cfg.seed * 31 + 1, task->n_in, task->n_out, cfg, Ideas::none());
        add(ctrl.get(), "ctrl");
    }
    for (auto& s : sides) { s.score = score_brain(*s.brain, *task, cfg.pass); s.best = s.score.reach; }
}
Race::~Race() = default;

Race::Side* Race::side(const std::string& name) {
    for (auto& s : sides) if (s.name == name) return &s;
    return nullptr;
}

int Race::max_lessons() const { return cfg.max_lessons > 0 ? cfg.max_lessons : cfg.mode == "reward" ? 60000 : 12000; }

void Race::run_lesson(const Example& e) {
    ex = e;
    lesson++;
    bool reward_mode = cfg.mode == "reward";
    long before = eden ? eden->updates : 0;
    using clock = std::chrono::steady_clock;
    for (auto& s : sides) {
        auto t0 = clock::now();
        int a = s.brain->act(e, reward_mode);
        double r = a == e.y ? 1 : 0;
        s.brain->feedback(e, a, r, reward_mode ? -1 : e.y);
        s.seconds += std::chrono::duration<double>(clock::now() - t0).count();
        s.recent.push_back(char(r));
        if (s.recent.size() > 100) s.recent.erase(s.recent.begin());
    }
    if (cfg.fair && std_ai && eden) {
        auto t0 = clock::now();
        std_ai->practice(int(eden->updates - before - 1));
        Side* st = side("std");
        if (st) st->seconds += std::chrono::duration<double>(clock::now() - t0).count();
    }
    if (lesson % cfg.eval_every == 0) evaluate();
}

void Race::step() { run_lesson(task->sample(data)); }

void Race::teach(const std::vector<Example>& lessons) {
    for (const auto& e : lessons) {
        if (int(e.x.size()) != task->n_in || e.y < 0 || e.y >= task->n_out)
            throw std::runtime_error("each lesson needs " + std::to_string(task->n_in) + " inputs and an answer from 0 to " +
                                     std::to_string(task->n_out - 1));
        run_lesson(e);
    }
}

void Race::evaluate() {
    for (auto& s : sides) {
        if (cfg.batch && s.result.lesson >= 0) continue;
        s.score = score_brain(*s.brain, *task, cfg.pass);
        s.best = std::max(s.best, s.score.reach);
        s.streak = s.score.solved ? s.streak + 1 : 0;
        if (s.first.lesson >= 0) { s.checks_after_first++; s.solved_after_first += s.score.solved; }
        if (s.score.solved && s.first.lesson < 0) s.first = {lesson, s.brain->updates, s.seconds};
        if (s.streak >= cfg.hold && s.result.lesson < 0) s.result = {lesson, s.brain->updates, s.seconds};
    }
}

void Race::set_task(const RaceConfig& c) {
    auto next = make_task(c);
    if (next->n_in != task->n_in || next->n_out != task->n_out)
        throw std::runtime_error("the new task has a different number of inputs or answers; start a new race instead");
    task = std::move(next);
    cfg.task = c.task;
    cfg.dataset = c.dataset;
    for (auto& s : sides) {
        s.first = s.result = Finish();
        s.streak = 0;
        s.score = score_brain(*s.brain, *task, cfg.pass);
        s.best = s.score.reach;
    }
}

void Race::set_idea(const std::string& name, bool on) {
    if (eden) {
        bool* f = eden->ideas.get(name);
        if (!f) throw std::runtime_error("unknown idea '" + name + "'");
        *f = on;
        eden->log("setting", std::string("idea \"") + name + "\" switched " + (on ? "on" : "off") + " during the race");
    }
    bool* cf = cfg.ideas.get(name);
    if (cf) *cf = on;
}

bool Race::done() const {
    if (lesson >= max_lessons()) return true;
    for (auto& s : sides) if (s.result.lesson < 0) return false;
    return true;
}

static void finish_json(JW& w, const std::string& k, const Finish& f) {
    w.key(k);
    if (f.lesson < 0) w.null();
    else w.obj().kv("lesson", f.lesson).kv("updates", f.updates).kv("seconds", f.seconds).end_obj();
}

std::string Race::state_json(const std::string& detail) {
    JW w;
    w.obj();
    w.kv("version", kVersion).kv("lesson", lesson).kv("max_lessons", max_lessons()).kv("done", done());
    w.key("config");
    cfg.to_json(w);
    w.key("task").obj().kv("name", task->name).kv("describe", task->describe()).kv("n_in", task->n_in)
        .kv("n_out", task->n_out).kv("counting", task->counting).kv("test_size", int(task->test.size()));
    if (!task->labels.empty()) { w.key("labels").arr(); for (const auto& l : task->labels) w.str(l); w.end_arr(); }
    w.end_obj();
    w.key("ex");
    if (ex.x.empty()) w.null();
    else {
        w.obj().kv("y", ex.y).kv("key", ex.key).key("x").arr();
        for (double v : ex.x) w.num(v);
        w.end_arr().end_obj();
    }
    w.key("sides").obj();
    for (auto& s : sides) {
        w.key(s.name).obj();
        w.kv("answer", s.brain->last_answer).kv("correct", s.brain->last_correct).kv("reach", s.score.reach)
            .kv("best", s.best).kv("accuracy", s.score.accuracy).kv("solved", s.score.solved).kv("streak", s.streak)
            .kv("updates", s.brain->updates).kv("lessons", s.brain->lessons).kv("neurons", s.brain->neurons());
        int right = 0;
        for (char c : s.recent) right += c;
        w.kv("recent_right", right).kv("recent_total", int(s.recent.size())).kv("seconds", s.seconds);
        w.key("stability");
        if (s.checks_after_first) w.num(double(s.solved_after_first) / double(s.checks_after_first)); else w.null();
        w.key("per").arr();
        for (double v : s.score.per) w.num(v);
        w.end_arr();
        finish_json(w, "first", s.first);
        finish_json(w, "result", s.result);
        w.end_obj();
    }
    w.end_obj();
    w.key("eden_stats");
    if (eden) eden->stats_json(w); else w.null();
    w.key("eden_params");
    if (eden) {
        w.obj().kv("nite_surge", eden->P.nite_surge)
         .kv("nite_plast", eden->P.nite_plast)
         .kv("growth_gate", eden->P.growth_gate)
         .kv("bud_every", eden->P.bud_every)
         .kv("mem_w", eden->P.mem_w)
         .kv("sheath_grow", eden->P.sheath_grow)
         .kv("mut_every", eden->P.mut_every)
         .kv("trial_lr", eden->P.trial_lr).kv("pattern_focus", eden->P.pattern_focus).kv("dual_proc", eden->P.dual_proc)
         .kv("quant_state", eden->P.quant_state).kv("quant_gamma", eden->P.quant_gamma)
         .kv("net2net_bud", eden->P.net2net_bud).kv("art_vigilance", eden->P.art_vigilance)
         .kv("si_myelin", eden->P.si_myelin).kv("soft_mem", eden->P.soft_mem)
         .kv("cls_sleep", eden->P.cls_sleep).kv("tier_quant_ratio", eden->P.tier_quant_ratio).kv("cell_mitosis", eden->P.cell_mitosis).kv("max_mitosis", eden->P.max_mitosis).kv("pulsating_flow", eden->P.pulsating_flow).kv("pulse_amplitude", eden->P.pulse_amplitude).end_obj();
    } else w.null();
    if (detail == "view" || detail == "full") {
        Example shown = ex;
        if (shown.x.empty()) shown.x.assign(task->n_in, 0.0);
        w.key("views").obj();
        if (eden) { w.key("eden"); eden->view_json(w, shown); }
        if (std_ai) { w.key("std"); std_ai->view_json(w, shown); }
        w.end_obj();
    }
    if (detail == "full") { if (eden) w.kv("dna", eden->dna()); else w.kv("dna", ""); }
    w.end_obj();
    return w.out;
}

static void run_one(const RaceConfig& base, uint32_t seed, BatchRow& row) {
    RaceConfig c = base;
    c.seed = seed;
    c.batch = true;
    Race race(c);
    while (!race.done()) race.step();
    row.seed = seed;
    for (auto& s : race.sides) {
        row.result.push_back({s.name, s.result});
        row.first.push_back({s.name, s.first});
    }
}

std::vector<BatchRow> run_batch(const RaceConfig& base, const std::vector<uint32_t>& seeds, int threads) {
    std::vector<BatchRow> rows(seeds.size());
#ifdef NB_NO_THREADS
    (void)threads;
    for (size_t i = 0; i < seeds.size(); i++) run_one(base, seeds[i], rows[i]);
    return rows;
#else
    std::atomic<size_t> next{0};
    std::string error;
    std::mutex error_lock;
    auto work = [&]() {
        for (size_t i; (i = next++) < seeds.size();) {
            try {
                run_one(base, seeds[i], rows[i]);
            } catch (const std::exception& e) {
                std::lock_guard<std::mutex> g(error_lock);
                error = e.what();
            }
        }
    };
    int n = std::max(1, std::min<int>(threads, int(seeds.size())));
    std::vector<std::thread> pool;
    for (int t = 1; t < n; t++) pool.emplace_back(work);
    work();
    for (auto& t : pool) t.join();
    if (!error.empty()) throw std::runtime_error(error);
    return rows;
#endif
}

static double median(std::vector<double> v) {
    if (v.empty()) return NAN;
    std::sort(v.begin(), v.end());
    size_t n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

std::string batch_json(const RaceConfig& base, const std::vector<BatchRow>& rows) {
    JW w;
    w.obj();
    w.key("config");
    base.to_json(w);
    w.key("rows").arr();
    for (auto& r : rows) {
        w.obj().kv("seed", long(r.seed));
        for (auto* part : {&r.result, &r.first}) {
            w.key(part == &r.result ? "result" : "first").obj();
            for (auto& [name, f] : *part) {
                w.key(name);
                if (f.lesson < 0) w.null(); else w.integer(f.lesson);
            }
            w.end_obj();
        }
        w.key("seconds").obj();
        for (auto& [name, f] : r.result) {
            w.key(name);
            if (f.lesson < 0) w.null(); else w.num(f.seconds);
        }
        w.end_obj();
        w.end_obj();
    }
    w.end_arr();
    w.key("summary").obj();
    if (!rows.empty()) {
        for (auto& [name, f0] : rows[0].result) {
            (void)f0;
            std::vector<double> v, fv;
            int dnf = 0;
            for (auto& r : rows) {
                for (auto& [n2, f] : r.result) if (n2 == name) { if (f.lesson < 0) dnf++; v.push_back(f.lesson < 0 ? INFINITY : double(f.lesson)); }
                for (auto& [n2, f] : r.first) if (n2 == name) fv.push_back(f.lesson < 0 ? INFINITY : double(f.lesson));
            }
            w.key(name).obj().kv("median", median(v)).kv("median_first", median(fv)).kv("did_not_finish", dnf).end_obj();
        }
        int ew = 0, sw = 0, tie = 0;
        for (auto& r : rows) {
            double e = INFINITY, s = INFINITY;
            for (auto& [n2, f] : r.result) {
                if (n2 == "eden" && f.lesson >= 0) e = double(f.lesson);
                if (n2 == "std" && f.lesson >= 0) s = double(f.lesson);
            }
            if (e < s) ew++; else if (s < e) sw++; else tie++;
        }
        w.key("wins").obj().kv("eden", ew).kv("std", sw).kv("tie", tie).end_obj();
    }
    w.end_obj();
    w.end_obj();
    return w.out;
}

}  // namespace nb
