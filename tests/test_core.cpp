// Mechanism tests: each idea is checked for doing what it claims, not just for running.
#include <cstdio>
#include <functional>
#include <set>

#include "eden.hpp"

using namespace nb;

static int g_fail = 0, g_pass = 0;
static void check(bool ok, const std::string& name, const std::string& detail = "") {
    (ok ? g_pass : g_fail)++;
    std::printf("%s  %s%s%s\n", ok ? "PASS" : "FAIL", name.c_str(), detail.empty() ? "" : "  -- ", detail.c_str());
}
static std::string num(double v) { char b[64]; std::snprintf(b, sizeof b, "%.4g", v); return b; }

static RaceConfig base_cfg(const std::string& task = "lights") {
    RaceConfig c;
    c.task = task;
    c.seed = 7;
    return c;
}
static EdenBrain make_eden(const Ideas& ideas, int start = 6, double lr = 0.01) {
    RaceConfig c = base_cfg();
    c.eden_start = start;
    c.lr = lr;
    return EdenBrain(11, 10, 11, c, ideas);
}
static double net_loss(EdenBrain& b, const Example& e) {
    b.forward(e, false, false);
    return -std::log(b.p_net[e.y]);
}
static void teach(EdenBrain& b, const Task& t, Rng& r, int n) {
    for (int i = 0; i < n; i++) {
        Example e = t.sample(r);
        int a = b.act(e, false);
        b.feedback(e, a, a == e.y, e.y);
    }
}

static void test_json() {
    JVal v = parse_json(R"({"a":[1,2.5,"x"],"b":{"c":true},"d":null,"e":"q\"\n"})");
    check(v["a"].a.size() == 3 && v["a"].a[1].n == 2.5 && v["b"].flag("c", false) && v["e"].s == "q\"\n", "json parses nested values");
    bool threw = false;
    try { parse_json("{\"a\":}"); } catch (const std::exception&) { threw = true; }
    check(threw, "json rejects malformed input");
}

static void test_lights_split() {
    auto task = make_task(base_cfg());
    std::set<std::string> test_keys;
    for (auto& e : task->test) if (e.y >= 2 && e.y <= 8) test_keys.insert(e.key);
    Rng r(3);
    int leaks = 0;
    for (int i = 0; i < 30000; i++) leaks += test_keys.count(task->sample(r).key);
    check(leaks == 0 && test_keys.size() > 100, "lights test patterns never appear in lessons",
          std::to_string(test_keys.size()) + " held-out patterns, " + std::to_string(leaks) + " leaks");
}

// one Adam step with a tiny rate moves each weight against the sign of its gradient
static void test_standard_gradient() {
    StandardBrain s(5, 10, 11, 12, 1e-7, "constant", 1);
    Example e = lights_example(0b1011001010);
    auto loss = [&]() { s.answer(e); return -std::log(s.p[e.y]); };
    std::vector<double> num_g;
    for (size_t i = 0; i < s.W1.size(); i += 7) {
        double w = s.W1[i];
        s.W1[i] = w + 1e-5; double lp = loss();
        s.W1[i] = w - 1e-5; double lm = loss();
        s.W1[i] = w;
        num_g.push_back((lp - lm) / 2e-5);
    }
    std::vector<double> before = s.W1;
    s.act(e, false);
    s.feedback(e, 0, 0, e.y);
    int bad = 0, checked = 0;
    for (size_t i = 0, q = 0; i < s.W1.size(); i += 7, q++) {
        if (std::fabs(num_g[q]) < 1e-7) continue;
        checked++;
        if ((s.W1[i] - before[i]) * num_g[q] > 0) bad++;
    }
    check(bad == 0 && checked > 5, "standard AI backprop matches numeric gradients", std::to_string(checked) + " weights checked");
}

static void test_eden_gradient() {
    Ideas none = Ideas::none();
    EdenBrain b = make_eden(none, 6, 1e-7);
    for (int i = 0; i < 4; i++) b.bud(b.hidden[i], "test");
    b.ideas.mutation = true;
    for (int i = 0; i < 80; i++) b.auto_connect();
    Rng r(9);
    for (auto& c : b.conns) if (c.alive && c.w == 0) c.w = 0.6 * (r.next() - 0.5);
    Example e = lights_example(0b0110011101);
    std::vector<double> num_g, before;
    std::vector<int> ids;
    int hh = 0;
    for (int c = 0; c < int(b.conns.size()); c++) {
        if (!b.conns[c].alive) continue;
        double w = b.conns[c].w;
        b.conns[c].w = w + 1e-5; double lp = net_loss(b, e);
        b.conns[c].w = w - 1e-5; double lm = net_loss(b, e);
        b.conns[c].w = w;
        num_g.push_back((lp - lm) / 2e-5);
        before.push_back(w);
        ids.push_back(c);
        if (b.nodes[b.conns[c].from].kind == NK::Hid && b.nodes[b.conns[c].to].kind == NK::Hid) hh++;
    }
    b.train_on(e, e.y);
    int bad = 0, checked = 0;
    for (size_t q = 0; q < ids.size(); q++) {
        if (std::fabs(num_g[q]) < 1e-7) continue;
        checked++;
        if ((b.conns[ids[q]].w - before[q]) * num_g[q] > 0) bad++;
    }
    check(bad == 0 && checked > 50 && hh > 0, "Eden backprop matches numeric gradients through grown wiring",
          std::to_string(checked) + " weights, " + std::to_string(hh) + " neuron-to-neuron wires");
}

static void test_bud() {
    EdenBrain b = make_eden(Ideas::none());
    auto task = make_task(base_cfg());
    Rng r(4);
    teach(b, *task, r, 400);
    std::vector<std::vector<double>> before;
    for (auto& e : task->test) { b.forward(e, false, false); before.push_back(b.z_net); }
    int parent = b.hidden[0];
    std::string pid = b.nodes[parent].id;
    int B = b.bud(parent, "test");
    double sxy = 0, sxx = 0, syy = 0;
    for (size_t i = 0; i < task->test.size(); i++) {
        b.forward(task->test[i], false, false);
        for (int k = 0; k < 11; k++) { sxy += before[i][k] * b.z_net[k]; sxx += before[i][k] * before[i][k]; syy += b.z_net[k] * b.z_net[k]; }
    }
    double corr = sxy / std::sqrt(sxx * syy);
    check(B >= 0 && b.nodes[B].parent == pid && b.nodes[B].gen == b.nodes[parent].gen + 1, "a bud records its parent and generation");
    check(corr > 0.97, "budding keeps the network's answers almost unchanged", "correlation " + num(corr));
}

static void test_tournament_and_dormant() {
    Ideas ideas = Ideas::none();
    ideas.dormant = true;
    EdenBrain b = make_eden(ideas);
    auto task = make_task(base_cfg());
    Rng r(5);
    teach(b, *task, r, 300);
    int B = b.bud(b.hidden[1], "test");
    for (int c : b.nodes[B].outg) b.conns[c].w = 0;  // a bud that contributes nothing
    std::string bid = b.nodes[B].id;
    int buid = b.nodes[B].uid;
    b.resolve(b.tours.back());
    bool gone = b.node_by_id(bid) < 0;
    check(gone && b.stats.buds_lost == 1, "a bud that adds nothing loses its tournament");
    bool stored = !b.dormant.empty() && b.dormant.back().id == bid && !b.dormant.back().inc.empty();
    check(stored, "the loser is kept as a dormant gene with its wiring");
    std::vector<std::pair<int, double>> genes_in = b.dormant.back().inc;
    bool woke = b.reexpress(b.dormant.size() - 1);
    int n = b.node_by_id(bid);
    bool same = woke && n >= 0 && b.nodes[n].uid == buid && int(b.nodes[n].inc.size()) == int(genes_in.size());
    for (size_t i = 0; same && i < genes_in.size(); i++) same = std::fabs(b.conns[b.nodes[n].inc[i]].w - genes_in[i].second) < 1e-12;
    check(same, "re-expressing a dormant gene restores the same neuron ID and weights");
}

static void test_regression_guard() {
    Ideas ideas = Ideas::none();
    ideas.ram = ideas.regression = true;
    EdenBrain b = make_eden(ideas, 10);
    auto task = make_task(base_cfg());
    Rng r(6);
    teach(b, *task, r, 1500);
    bool found = false;
    for (auto& e : task->test) {
        if (b.net_answer(e) != e.y) continue;
        for (int h : b.hidden) {
            b.nodes[h].knocked = true;
            bool flips = b.net_answer(e) != e.y;
            b.nodes[h].knocked = false;
            if (!flips) continue;
            b.write_ram(e, e.y);
            bool guarded = b.breaks_regression(h) != nullptr;
            check(guarded, "memory tests block removing a neuron that a learned memory depends on");
            found = true;
            break;
        }
        if (found) break;
    }
    if (!found) check(false, "memory tests block removing a neuron that a learned memory depends on", "no test case found");
}

static void test_ram_ltm() {
    Ideas ideas = Ideas::none();
    ideas.ram = ideas.ltm = true;
    EdenBrain b = make_eden(ideas);
    Example e = lights_example(0b0000110001);
    b.write_ram(e, 9);  // deliberately a wrong answer, so only memory can produce it
    check(b.answer(e) == 9 && b.matched_id == b.nodes[b.ram[0]].id, "RAM recall pushes the stored answer for that exact pattern");
    Example other = lights_example(0b0000110011);
    b.answer(other);
    check(b.matched_id.empty(), "RAM does not fire for a different pattern");
    int rn = b.ram[0];
    bool moved = b.remember(rn);
    check(moved && b.ram.empty() && b.ltm.size() == 1 && b.nodes[b.ltm[0]].entries[0].id == "L1.1", "REMEMBER moves a RAM entry into a long-term bank");
    check(b.answer(e) == 9, "long-term memory still recalls it");
    for (int m = 0; m < 20; m++) { b.write_ram(lights_example(m * 37 % 1024), 3); if (!b.ram.empty()) b.remember(b.ram[0]); }
    check(b.ltm.size() >= 2 && int(b.nodes[b.ltm[0]].entries.size()) == b.P.ltm_capacity, "a long-term bank holds 16 entries, then a new bank opens");
    b.write_ram(lights_example(0b1111000000), 4);
    b.lessons += b.P.ram_ttl + 5;
    b.expire_ram();
    check(b.ram.empty() && b.stats.ram_forgot >= 1, "RAM forgets an entry nobody used within its time limit");
}

static void test_sleep() {
    Ideas ideas = Ideas::none();
    ideas.ram = ideas.sleep = true;
    EdenBrain b = make_eden(ideas);
    Example e = lights_example(0b0100100100);
    b.write_ram(e, e.y);
    b.forward(e, false, false);
    double p0 = b.p_net[e.y];
    int sleeps = 0;
    while (!b.ram.empty() && sleeps < 40) { b.sleep(); sleeps++; }
    b.forward(e, false, false);
    check(b.p_net[e.y] > p0 && b.ram.empty() && !b.fossils.empty(), "sleep replay teaches the wiring a memory, then frees its RAM neuron",
          "p(right) " + num(p0) + " → " + num(b.p_net[e.y]) + " after " + std::to_string(sleeps) + " sleeps");
}

static void test_memnite() {
    Ideas ideas = Ideas::none();
    ideas.ram = ideas.memnites = true;
    EdenBrain b = make_eden(ideas, 8);
    Example e = lights_example(0b1100000011);
    b.write_ram(e, e.y);
    b.forward(e, false, false);
    double p0 = b.p_net[e.y];
    bool sent = b.send_memnite(b.ram.empty() ? "" : b.nodes[b.ram[0]].id);
    for (int i = 0; i < 6; i++) b.step_memnites();
    b.forward(e, false, false);
    check(sent && b.stats.memnite_visits > 0 && b.p_net[e.y] > p0, "a memory nite teaches the neurons it visits",
          std::to_string(b.stats.memnite_visits) + " visits, p(right) " + num(p0) + " → " + num(b.p_net[e.y]));
}

static void test_merge() {
    EdenBrain b = make_eden(Ideas::none());
    int a = b.hidden[0];
    int c = b.new_hidden(b.nodes[a].order + 0.001, 0);
    b.nodes[c].b = b.nodes[a].b;
    for (int k : b.nodes[a].inc) b.add_conn(b.conns[k].from, c, b.conns[k].w, CK::Base);
    for (int k : b.nodes[a].outg) b.add_conn(c, b.conns[k].to, 0.3, CK::Base);
    Example e = lights_example(0b1010101010);
    b.forward(e, false, false);
    std::vector<double> before = b.z_net;
    b.merge_duplicates();
    b.forward(e, false, false);
    double diff = 0;
    for (int k = 0; k < 11; k++) diff = std::max(diff, std::fabs(before[k] - b.z_net[k]));
    check(b.stats.merged == 1 && diff < 1e-9, "DNA cleanup merges a duplicate neuron without changing any answer", "max change " + num(diff));
}

static void test_dna_instructions() {
    EdenBrain b = make_eden(Ideas());
    auto res = b.execute("BUD H1 because I said so\nGROW class=3\nWIRE I0>O5 0.5\nPRUNE I0>O5\nSET calm on\nSET nodenites 0.2\nFLY away\n# comment", "api");
    bool ok = res.size() == 7 && res[0].ok && res[1].ok && res[2].ok && res[3].ok && res[4].ok && res[5].ok && !res[6].ok;
    check(ok && b.calm && std::fabs(b.nite_prod - 0.2) < 1e-12, "DNA instructions BUD, GROW, WIRE, PRUNE, SET run and bad ones are refused");
    std::string dna = b.dna();
    check(dna.find("NODE H1") != std::string::npos && dna.find("grown by the observer") != std::string::npos &&
              dna.find("api: BUD H1") != std::string::npos, "the DNA text lists neurons, lineage and the instruction log");
}

static void test_race_mechanisms() {
    RaceConfig c = base_cfg();
    c.max_lessons = 4000;
    Race race(c);
    for (int i = 0; i < 4000; i++) race.step();
    EdenBrain& e = *race.eden;
    const EdenStats& s = e.stats;
    check(s.buds > 0 && s.iso_kept + s.con_kept + s.buds_lost + s.parents_lost > 0, "budding and tournaments happen in a race",
          std::to_string(s.buds) + " buds");
    check(s.mut_wires > 0 && s.calls > 0, "mutation wires and trial shortcuts appear", std::to_string(s.mut_wires) + " / " + std::to_string(s.calls));
    check(s.sleeps > 0 && s.ram_written > 0, "RAM fills and Eden sleeps");
    check(s.observer_runs > 0 && s.nites_born > e.P.nite_init, "the observer runs and keeps producing nodenites");
    // nodenites should sit on neurons with more path credit than average
    double all = 0, at = 0;
    for (int h : e.hidden) all += e.nodes[h].credit;
    all /= std::max<size_t>(1, e.hidden.size());
    double sum = 0;
    int samples = 0;
    for (int i = 0; i < 300; i++) {
        race.step();
        for (auto& nt : e.nites) { sum += e.nodes[nt.node].credit; samples++; }
    }
    at = samples ? sum / samples : 0;
    all = 0;
    for (int h : e.hidden) all += e.nodes[h].credit;
    all /= std::max<size_t>(1, e.hidden.size());
    check(at > all, "nodenites gather on neurons that earn reward", "credit where nodenites sit " + num(at) + " vs average " + num(all));
    check(e.base < 1.0 && e.base >= e.P.base_min, "the base chemical calms learning as reward rises", "base " + num(e.base));
}

static void test_observer_long_term() {
    RaceConfig c = base_cfg("recite");
    Race race(c);
    for (int i = 0; i < 600; i++) race.step();
    bool from_observer = false;
    for (auto& l : race.eden->instr_log) if (l.source == "observer" && l.line.rfind("SET nodenites", 0) == 0) from_observer = true;
    check(from_observer, "the observer writes DNA instructions that control nodenite production");
    check(race.eden->stats.ltm_stored > 0, "the observer moves recurring short-term memories to long-term memory",
          std::to_string(race.eden->stats.ltm_stored) + " moved");
}

static void test_determinism_and_modes() {
    RaceConfig c = base_cfg();
    Race a(c), b(c);
    for (int i = 0; i < 700; i++) { a.step(); b.step(); }
    bool same = a.eden->dna() == b.eden->dna() && a.std_ai->W1 == b.std_ai->W1 && a.std_ai->W2 == b.std_ai->W2;
    for (size_t i = 0; i < a.sides.size(); i++) same = same && a.sides[i].score.per == b.sides[i].score.per;
    check(same, "the same race number replays exactly (timing aside)");
    RaceConfig rc = base_cfg("recite");
    rc.mode = "reward";
    Race rr(rc);
    for (int i = 0; i < 6000; i++) rr.step();
    rr.std_ai->lessons += 0;
    double e_acc = score_brain(*rr.eden, *rr.task, 0.95).accuracy, s_acc = score_brain(*rr.std_ai, *rr.task, 0.95).accuracy;
    check(e_acc > 0.5 && s_acc > 0.5, "reward-only mode: both brains learn from right/wrong alone", "Eden " + num(e_acc) + ", standard " + num(s_acc));
}

static void test_caps_and_live_changes() {
    for (int cap : {20, 1000}) {
        RaceConfig c = base_cfg();
        c.cap = cap;
        c.eden_start = -1;
        Race race(c);
        for (int i = 0; i < 150; i++) race.step();
        check(race.eden->neurons() <= 21 + cap && int(race.eden->hidden.size()) == cap - 2 && race.std_ai->H == cap,
              "cap " + std::to_string(cap) + ": both brains the same size, Eden within its cap");
    }
    RaceConfig c = base_cfg();
    Race race(c);
    for (int i = 0; i < 300; i++) race.step();
    int h = int(race.eden->hidden.size());
    RaceConfig t = c;
    t.task = "recite";
    race.set_task(t);
    race.set_idea("sleep", false);
    race.step();
    check(race.lesson == 301 && int(race.eden->hidden.size()) >= h - 2 && !race.eden->ideas.sleep && race.task->name == "recite",
          "switching task and ideas keeps the same brains and lesson count");
}

// myelin: a learned task should survive interference from a different task better when wrapped
static void test_myelin_protects() {
    double kept[2] = {0, 0}, max_sheath = 0;
    auto lights = make_task(base_cfg("lights")), recite = make_task(base_cfg("recite"));
    for (int seed = 1; seed <= 10; seed++)
        for (int with = 0; with < 2; with++) {
            Ideas ideas = Ideas::none();
            ideas.myelin = with == 1;
            RaceConfig c = base_cfg();
            c.eden_start = 12;
            EdenBrain b(uint32_t(seed * 13), 10, 11, c, ideas);
            Rng r{uint32_t(seed)};
            teach(b, *lights, r, 3000);
            teach(b, *recite, r, 30);  // a different task pulls on the same answer neurons
            int ok = 0;
            for (auto& e : lights->test) ok += b.net_answer(e) == e.y;
            kept[with] += double(ok) / lights->test.size() / 10;
            if (with) for (auto& c2 : b.conns) if (c2.alive) max_sheath = std::max(max_sheath, c2.sheath);
        }
    check(max_sheath > 0.3 && max_sheath <= 0.8 + 1e-12, "myelin wraps wires on rewarded paths, never past 80%", "thickest sheath " + num(max_sheath));
    check(kept[1] > kept[0] + 0.03, "myelin keeps more of a learned task after a different task interferes",
          "counting accuracy kept " + num(kept[0]) + " without, " + num(kept[1]) + " with (10 brains each)");
}

static void test_depth_limit() {
    RaceConfig c = base_cfg();
    c.params = {{"max_depth", 2}};
    Race race(c);
    for (int i = 0; i < 3000; i++) race.step();
    int deepest = 0;
    for (int h : race.eden->hidden) deepest = std::max(deepest, race.eden->depth_of(h));
    check(deepest <= 2, "a depth limit keeps chains of thinking neurons short", "deepest chain " + std::to_string(deepest));
}

int main() {
    std::vector<std::function<void()>> tests = {
        test_json, test_lights_split, test_standard_gradient, test_eden_gradient, test_bud, test_tournament_and_dormant,
        test_regression_guard, test_ram_ltm, test_sleep, test_memnite, test_merge, test_dna_instructions,
        test_race_mechanisms, test_observer_long_term, test_determinism_and_modes, test_caps_and_live_changes,
        test_myelin_protects, test_depth_limit};
    for (auto& t : tests) t();
    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
