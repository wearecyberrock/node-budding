// Eden's graph, forward and backward passes, and the per-lesson loop.
#include <algorithm>

#include "eden.hpp"

namespace nb {

const char* ck_name(CK k) {
    switch (k) {
        case CK::Base: return "base";
        case CK::Bud: return "bud";
        case CK::Mut: return "mutation";
        case CK::Call: return "trial-shortcut";
        case CK::Hardened: return "hardened-shortcut";
        case CK::Nite: return "nodenite";
        case CK::Grow: return "grown";
    }
    return "?";
}
const char* nk_name(NK k) {
    switch (k) {
        case NK::In: return "eye";
        case NK::Out: return "answer";
        case NK::Hid: return "thinking";
        case NK::Ram: return "ram";
        case NK::Ltm: return "long-term";
        case NK::Obs: return "observer";
        case NK::Mye: return "myelin";
    }
    return "?";
}

EdenBrain::EdenBrain(uint32_t seed, int n_in_, int n_out_, const RaceConfig& cfg, const Ideas& ideas_)
    : r(seed), ideas(ideas_), n_in(n_in_), n_out(n_out_), cap(cfg.eden_cap > 0 ? cfg.eden_cap : cfg.cap), lr(cfg.lr) {
    for (auto& [k, v] : cfg.params) P.set(k, v);
    z_net.assign(n_out, 0); z_all.assign(n_out, 0); p_net.assign(n_out, 0); p_all.assign(n_out, 0);
    paths.resize(n_out);
    class_reward.assign(n_out, 0);
    class_seen.assign(n_out, 0);
    for (int i = 0; i < n_in; i++) add_node(NK::In, "I" + std::to_string(i), 0);
    for (int k = 0; k < n_out; k++) add_node(NK::Out, "O" + std::to_string(k), 1e9);
    if (ideas.observer) observer = add_node(NK::Obs, "OBS", -1);
    if (ideas.myelin) myelin_node = add_node(NK::Mye, "MYE", -2);
    int room_left = cap - (observer >= 0 ? 1 : 0) - (myelin_node >= 0 ? 1 : 0);
    int start = cfg.eden_start < 0 ? room_left : std::min(cfg.eden_start, room_left);
    start = std::max(1, start);
    for (int j = 0; j < start; j++) {
        int h = new_hidden(1 + j * 0.01, 0);
        for (int i : inputs) add_conn(i, h, r.gauss() / std::sqrt(double(n_in)), CK::Base);
        for (int o : outputs) add_conn(h, o, r.gauss() / std::sqrt(double(cap)), CK::Base);
    }
    nite_prod = P.nite_prod;
    if (ideas.nodenites)
        for (int i = 0; i < P.nite_init; i++) spawn_nite(hidden[r.below(int(hidden.size()))]);
}

const std::vector<std::string>& EdenParams::names() {
    static const std::vector<std::string> n = {
        "mem_w", "ram_max", "ram_ttl", "ltm_max", "ltm_capacity", "remember_hits", "sleep_every", "sleep_rounds",
        "absorb_p", "bud_every", "bud_min_age", "trial", "max_tours", "mut_every", "mut_prune_age", "mut_prune_w",
        "call_thresh", "harden_usage", "call_trial", "merge_cos", "nite_init", "nite_max", "nite_life", "nite_move",
        "nite_wire", "nite_plast", "nite_noise", "nite_prod", "base_min", "memnite_max", "memnite_every",
        "observer_every", "calm_on_err", "calm_off_err", "growth_gate", "trial_lr", "sheath_max", "sheath_grow",
        "sheath_thin", "max_depth", "nite_surge", "pattern_focus", "dual_proc", "quant_state", "quant_gamma", "bunch_dist", "net2net_bud", "art_vigilance", "si_myelin", "soft_mem", "cls_sleep", "tier_quant_ratio", "cell_mitosis", "pulsating_flow", "pulse_amplitude"};
    return n;
}

bool EdenParams::set(const std::string& name, double v) {
    int* ints[] = {&ram_max, &ram_ttl, &ltm_max, &ltm_capacity, &remember_hits, &sleep_every, &sleep_rounds,
                   &bud_every, &bud_min_age, &trial, &max_tours, &mut_every, &mut_prune_age, &call_trial, &nite_init,
                   &nite_max, &nite_life, &memnite_max, &memnite_every, &observer_every, &max_depth, &nite_surge, &max_mitosis};
    const char* int_names[] = {"ram_max", "ram_ttl", "ltm_max", "ltm_capacity", "remember_hits", "sleep_every",
                               "sleep_rounds", "bud_every", "bud_min_age", "trial", "max_tours", "mut_every",
                               "mut_prune_age", "call_trial", "nite_init", "nite_max", "nite_life", "memnite_max",
                               "memnite_every", "observer_every", "max_depth", "nite_surge", "max_mitosis"};
    double* dbls[] = {&mem_w, &absorb_p, &mut_prune_w, &call_thresh, &harden_usage, &merge_cos, &nite_move, &nite_wire,
                      &nite_plast, &nite_noise, &nite_prod, &base_min, &calm_on_err, &calm_off_err, &growth_gate, &trial_lr,
                      &sheath_max, &sheath_grow, &sheath_thin, &pattern_focus, &dual_proc, &quant_state, &quant_gamma, &bunch_dist, &net2net_bud, &art_vigilance, &si_myelin, &soft_mem, &cls_sleep, &tier_quant_ratio, &cell_mitosis, &pulsating_flow, &pulse_amplitude};
    const char* dbl_names[] = {"mem_w", "absorb_p", "mut_prune_w", "call_thresh", "harden_usage", "merge_cos",
                               "nite_move", "nite_wire", "nite_plast", "nite_noise", "nite_prod", "base_min",
                               "calm_on_err", "calm_off_err", "growth_gate", "trial_lr", "sheath_max", "sheath_grow", "sheath_thin", "pattern_focus", "dual_proc", "quant_state", "quant_gamma", "bunch_dist", "net2net_bud", "art_vigilance", "si_myelin", "soft_mem", "cls_sleep"};
    for (size_t i = 0; i < sizeof ints / sizeof *ints; i++)
        if (name == int_names[i]) { *ints[i] = std::max(name == "max_depth" ? 0 : 1, int(v)); return true; }
    for (size_t i = 0; i < sizeof dbls / sizeof *dbls; i++)
        if (name == dbl_names[i]) { *dbls[i] = v; return true; }
    return false;
}

int EdenBrain::add_node(NK kind, const std::string& id, double order) {
    Node n;
    n.uid = next_uid++;
    n.id = id;
    n.kind = kind;
    n.order = order;
    n.born = lessons;
    if (kind == NK::In || kind == NK::Hid) n.traffic.assign(n_out, 0);
    if (kind == NK::Hid) n.aff.assign(n_out, 0);
    nodes.push_back(std::move(n));
    int i = int(nodes.size()) - 1;
    switch (kind) {
        case NK::In: inputs.push_back(i); break;
        case NK::Out: outputs.push_back(i); break;
        case NK::Hid: hidden.push_back(i); break;
        case NK::Ram: ram.push_back(i); break;
        case NK::Ltm: ltm.push_back(i); break;
        case NK::Obs: break;
    }
    dirty = true;
    return i;
}

int EdenBrain::new_hidden(double order, int gen) {
    int i = add_node(NK::Hid, "H" + std::to_string(++next_h), order);
    nodes[i].gen = gen;
    return i;
}

static void drop(std::vector<int>& v, int x) {
    auto it = std::find(v.begin(), v.end(), x);
    if (it != v.end()) { *it = v.back(); v.pop_back(); }
}

void EdenBrain::remove_node(int i) {
    Node& n = nodes[i];
    while (!n.inc.empty()) remove_conn(n.inc.back());
    while (!n.outg.empty()) remove_conn(n.outg.back());
    n.alive = false;
    drop(hidden, i); drop(ram, i); drop(ltm, i);
    std::vector<Tournament> keep;
    for (auto& t : tours) {
        if (t.P == i || t.B == i) {
            if (t.P >= 0) nodes[t.P].in_tour = false;
            nodes[t.B].in_tour = false;
        } else keep.push_back(t);
    }
    tours.swap(keep);
    for (auto& nt : nites)
        if (nt.node == i) nt.node = hidden.empty() ? -1 : hidden[r.below(int(hidden.size()))];
    nites.erase(std::remove_if(nites.begin(), nites.end(), [](const Nite& x) { return x.node < 0; }), nites.end());
    dirty = true;
}

static long long ckey(int a, int b) { return (long long)a << 32 | (unsigned)b; }

bool EdenBrain::can_connect(int from, int to) const {
    if (from == to || from < 0 || to < 0) return false;
    const Node &a = nodes[from], &b = nodes[to];
    if (!a.alive || !b.alive) return false;
    if (!(a.kind == NK::In || a.kind == NK::Hid) || !(b.kind == NK::Hid || b.kind == NK::Out)) return false;
    if (!(a.order < b.order) || conn_key.count(ckey(from, to))) return false;
    // a depth limit keeps chains of thinking neurons from growing longer than max_depth
    if (P.max_depth > 0 && a.kind == NK::Hid && b.kind == NK::Hid && depth_of(from) + 1 + height_of(to) > P.max_depth) return false;
    return true;
}

int EdenBrain::depth_of(int n) const {
    int d = 1;
    for (int c : nodes[n].inc)
        if (nodes[conns[c].from].kind == NK::Hid) d = std::max(d, depth_of(conns[c].from) + 1);
    return d;
}

int EdenBrain::height_of(int n) const {
    int h = 0;
    for (int c : nodes[n].outg)
        if (nodes[conns[c].to].kind == NK::Hid) h = std::max(h, height_of(conns[c].to) + 1);
    return h;
}

int EdenBrain::find_conn(int from, int to) const {
    auto it = conn_key.find(ckey(from, to));
    return it == conn_key.end() ? -1 : it->second;
}

int EdenBrain::add_conn(int from, int to, double w, CK kind) {
    if (conn_key.count(ckey(from, to))) return -1;
    int c;
    if (!free_conns.empty()) { c = free_conns.back(); free_conns.pop_back(); }
    else { conns.emplace_back(); c = int(conns.size()) - 1; }
    Conn& k = conns[c];
    k = Conn();
    k.from = from; k.to = to; k.w = w; k.kind = kind; k.born = lessons; k.alive = true; k.id = ++next_conn_id;
    nodes[from].outg.push_back(c);
    nodes[to].inc.push_back(c);
    conn_key[ckey(from, to)] = c;
    return c;
}

void EdenBrain::remove_conn(int c) {
    Conn& k = conns[c];
    if (!k.alive) return;
    drop(nodes[k.from].outg, c);
    drop(nodes[k.to].inc, c);
    conn_key.erase(ckey(k.from, k.to));
    k.alive = false;
    free_conns.push_back(c);
}

int EdenBrain::node_by_id(const std::string& id) const {
    for (int i = 0; i < int(nodes.size()); i++) if (nodes[i].alive && nodes[i].id == id) return i;
    return -1;
}
int EdenBrain::node_by_uid(int uid) const {
    for (int i = 0; i < int(nodes.size()); i++) if (nodes[i].alive && nodes[i].uid == uid) return i;
    return -1;
}

int EdenBrain::inner_count() const {
    return int(hidden.size() + ram.size() + ltm.size()) + (observer >= 0 ? 1 : 0) + (myelin_node >= 0 ? 1 : 0);
}
int EdenBrain::neurons() const { return n_in + n_out + inner_count(); }

void EdenBrain::forward(const Example& ex, bool use_mem, bool noise) {
    if (dirty) {
        topo = hidden;
        std::sort(topo.begin(), topo.end(), [&](int a, int b) { return nodes[a].order < nodes[b].order; });
        dirty = false;
    }
    for (int i = 0; i < n_in; i++) nodes[inputs[i]].act = ex.x[i];
    for (int idx : topo) {
        Node& n = nodes[idx];
        if (n.knocked) { n.act = 0; n.hp = 0; n.alpha = 0; continue; }
        double s = n.b;
        for (int c : n.inc) s += conns[c].w * nodes[conns[c].from].act;
        if (noise && n.nites) s += r.gauss() * P.nite_noise * std::min(n.nites, 5);
        n.hp = std::tanh(s);
        n.alpha = 0;
        if (P.quant_state > 0.5 && !n.anchor.empty() && n.anchor.size() == ex.x.size()) {
            double d2 = 0;
            for (size_t i = 0; i < ex.x.size(); i++) { double q = ex.x[i] - n.anchor[i]; d2 += q * q; }
            n.alpha = std::exp(-P.quant_gamma * d2 / double(ex.x.size()));
            if (n.alpha < 1e-4) n.alpha = 0;
        }
        // familiar input: the fixed core replays what worked; novel input: the plastic shell answers
        n.act = n.alpha * n.h_fixed + (1 - n.alpha) * n.hp;
    }
    for (int k = 0; k < n_out; k++) {
        Node& o = nodes[outputs[k]];
        double s = o.b;
        for (int c : o.inc) s += conns[c].w * nodes[conns[c].from].act;
        z_net[k] = s;
    }
    matched_node = matched_entry = -1;
    matched_id.clear();
    for (int m : ram) nodes[m].act = 0;
    for (int m : ltm) nodes[m].act = 0;
    z_all = z_net;
    if (use_mem && !ex.key.empty()) {
        int best_m = -1, best_e = -1;
        double best_dist2 = 1e9;
        for (auto* list : {&ram, &ltm}) {
            for (int m : *list) {
                for (int e = 0; e < int(nodes[m].entries.size()); e++) {
                    const MemEntry& entry = nodes[m].entries[e];
                    if (entry.key == ex.key) {
                        matched_node = m; matched_entry = e;
                        break;
                    } else if (P.soft_mem > 0.5 && !entry.x.empty() && entry.x.size() == ex.x.size()) {
                        double d2 = 0;
                        for (size_t q = 0; q < ex.x.size(); q++) { double diff = ex.x[q] - entry.x[q]; d2 += diff * diff; }
                        d2 /= double(ex.x.size());
                        if (d2 < best_dist2) { best_dist2 = d2; best_m = m; best_e = e; }
                    }
                }
                if (matched_node >= 0) break;
            }
            if (matched_node >= 0) break;
        }
        if (matched_node >= 0) {
            const MemEntry& e = nodes[matched_node].entries[matched_entry];
            nodes[matched_node].act = 1;
            matched_id = e.id;
            if (e.y >= 0 && e.y < n_out) {
                if (P.pattern_focus > 0.5) {
                    for (int k = 0; k < n_out; k++) z_all[k] = (k == e.y ? 50.0 : -50.0);
                } else {
                    z_all[e.y] += P.mem_w;
                }
            }
        } else if (P.soft_mem > 0.5 && best_m >= 0 && best_dist2 < 0.20) {
            // Soft kernel-weighted memory assistance for novel similar patterns
            const MemEntry& e = nodes[best_m].entries[best_e];
            double soft_alpha = std::exp(-P.quant_gamma * best_dist2);
            if (soft_alpha > 0.1 && e.y >= 0 && e.y < n_out) {
                z_all[e.y] += soft_alpha * P.mem_w;
                nodes[best_m].act = soft_alpha;
            }
        }
    }
    softmax(z_net, p_net);
    softmax(z_all, p_all);
}

double EdenBrain::plasticity(int node) const {
    if (!ideas.nodenites) return 1;
    return 1 + P.nite_plast * std::min(nodes[node].nites, 6);
}

void EdenBrain::backward(const std::vector<double>& dout, int only) {
    for (int k = 0; k < n_out; k++) nodes[outputs[k]].delta = dout[k];
    for (int i = int(topo.size()) - 1; i >= 0; i--) {
        Node& n = nodes[topo[i]];
        double d = 0;
        for (int c : n.outg) d += conns[c].w * nodes[conns[c].to].delta;
        // only the plastic share of a neuron learns; the fixed core takes no gradient
        n.delta = n.knocked ? 0 : d * (1 - n.alpha) * (1 - n.hp * n.hp);
        if (only < 0) n.stress = 0.98 * n.stress + 0.02 * n.delta * n.delta;
    }
    double rate = lr * base;
    for (auto& c : conns) {
        if (!c.alive) continue;
        if (only >= 0 && c.from != only && c.to != only) continue;
        double a = nodes[c.from].act;
        if (only < 0) {
            c.usage = 0.98 * c.usage + 0.02 * std::fabs(c.w * a);
            double grad = nodes[c.to].delta * a;
            c.omega = 0.995 * c.omega + 0.005 * std::fabs(grad * rate);
        }
        bool trial = (c.kind == CK::Mut || c.kind == CK::Nite || c.kind == CK::Call) && lessons - c.born < 100;
        double fixed = ideas.myelin ? c.sheath : 0;
        c.w = c.opt.step(c.w, nodes[c.to].delta * a, rate * plasticity(c.to) * (trial ? P.trial_lr : 1) * (1 - fixed));
    }
    for (int idx : topo) {
        if (only >= 0 && idx != only) continue;
        Node& n = nodes[idx];
        n.b = n.bopt.step(n.b, n.delta, rate * plasticity(idx));
    }
    if (only < 0)
        for (int idx : outputs) nodes[idx].b = nodes[idx].bopt.step(nodes[idx].b, nodes[idx].delta, rate);
    updates++;
}

void EdenBrain::train_on(const Example& ex, int y, int only) {
    forward(ex, false, false);
    std::vector<double> d(n_out);
    for (int k = 0; k < n_out; k++) d[k] = p_net[k] - (k == y ? 1 : 0);
    backward(d, only);
}

int EdenBrain::net_answer(const Example& ex) {
    forward(ex, false, false);
    return pick(z_net);
}

int EdenBrain::act(const Example& ex, bool explore) {
    forward(ex, ideas.ram || ideas.ltm, ideas.nodenites);
    last_answer = explore ? sample(p_all, r) : pick(z_all);
    return last_answer;
}

int EdenBrain::answer(const Example& ex) {
    forward(ex, ideas.ram || ideas.ltm, false);
    return pick(z_all);
}

void EdenBrain::feedback(const Example& ex, int a, double reward, int y) {
    lessons++;
    organs();
    bool right = reward > 0;
    last_correct = right;
    reward_ema += 0.01 * (reward - reward_ema);
    err_ema += 0.01 * ((1 - reward) - err_ema);
    int k = y >= 0 ? y : a;  // which answer this lesson tells us about
    if (k >= 0) { class_reward[k] += 0.05 * (reward - class_reward[k]); class_seen[k]++; }
    for (int h : hidden) nodes[h].credit *= 0.995;
    if (right && a >= 0) {
        record_path(a);
        if (ideas.myelin) wrap_path(a);
    } else if (ideas.myelin && a >= 0) {
        thin_sheath(a, y);
    }
    if (P.quant_state > 0.5) {
        check_anchors(right);
        if (right && a >= 0) anchor_path(ex, a);
    }
    if (matched_node >= 0) {
        MemEntry& m = nodes[matched_node].entries[matched_entry];
        m.hits++;
        m.last_hit = lessons;
        stats.mem_recalls++;
    }

    std::vector<double> d(n_out, 0.0);
    if (y >= 0) {
        for (int j = 0; j < n_out; j++) d[j] = p_net[j] - (j == y ? 1 : 0);
    } else if (a >= 0) {
        double adv = reward - baseline;
        baseline += 0.02 * (reward - baseline);
        for (int j = 0; j < n_out; j++) d[j] = adv * (p_net[j] - (j == a ? 1 : 0));
    }
    backward(d);
    if (k >= 0)
        for (int h : hidden) {
            Node& n = nodes[h];
            n.aff[k] += 0.02 * (n.act - n.aff[k]);
            n.aff_all += 0.02 * (n.act - n.aff_all);
        }
    if (y < 0 && ideas.observer) blind = reward_ema < P.growth_gate;
    if (ideas.shortcuts && growth_ok()) update_traffic();
    if (ideas.ram) {
        if (y >= 0 && !right) write_ram(ex, y);
        if (y >= 0 && right && P.pattern_focus > 0.5 && !find_entry(ex.key)) write_ram(ex, y);
        if (y < 0 && right && !find_entry(ex.key)) write_ram(ex, a);
    }
    if (y >= 0 || right) {
        buffer.push_back(ex);
        buffer.back().y = y >= 0 ? y : a;
        if (buffer.size() > 128) buffer.erase(buffer.begin());
    }
    base = ideas.base_chem ? P.base_min + (1 - P.base_min) * std::min(1.0, 2 * err_ema) : 1;

    if (lessons % 10 == 0) expire_ram();
    if (ideas.mutation && growth_ok() && lessons % P.mut_every == 0) auto_connect();
    if (lessons % 25 == 0) maintain_conns();
    if (ideas.budding && growth_ok() && lessons % P.bud_every == 0) maybe_bud();
    if (P.cell_mitosis > 0.5 && growth_ok() && lessons % 30 == 0) maybe_mitosis();
    for (auto t : std::vector<Tournament>(tours))
        if (lessons - t.start >= P.trial) resolve(t);
    if (ideas.nodenites) step_nites();
    if (ideas.memnites) step_memnites();
    if (ideas.observer && lessons % P.observer_every == 0) observe();
    if (ideas.sleep && lessons % P.sleep_every == 0) sleep();
}

// the winning backprop path: the strongest positive contributors behind a rewarded answer
void EdenBrain::record_path(int cls) {
    std::vector<int> path, frontier{outputs[cls]};
    std::vector<char> seen(nodes.size(), 0);
    for (int depth = 0; depth < 3 && !frontier.empty(); depth++) {
        std::vector<int> next;
        for (int node : frontier) {
            std::vector<std::pair<double, int>> contrib;
            for (int c : nodes[node].inc) {
                int f = conns[c].from;
                if (nodes[f].kind != NK::Hid) continue;
                double v = conns[c].w * nodes[f].act;
                if (v > 0) contrib.push_back({v, f});
            }
            if (contrib.empty()) continue;
            std::sort(contrib.begin(), contrib.end(), [](auto& x, auto& y) { return x.first > y.first; });
            for (size_t i = 0; i < contrib.size() && i < 2; i++) {
                if (contrib[i].first < 0.4 * contrib[0].first || seen[contrib[i].second]) continue;
                seen[contrib[i].second] = 1;
                path.push_back(contrib[i].second);
                next.push_back(contrib[i].second);
            }
        }
        frontier = next;
    }
    paths[cls].clear();
    for (int n : path) {
        nodes[n].credit += 0.05 * (1 - nodes[n].credit);
        paths[cls].push_back(nodes[n].uid);
        if (ideas.nodenites && P.nite_surge > 0) {
            for (int s = 0; s < P.nite_surge && int(nites.size()) < P.nite_max; s++) {
                spawn_nite(n);
            }
        }
    }
    last_path = paths[cls];
}

void EdenBrain::log(const std::string& type, const std::string& text) {
    events.push_back({lessons, type, text});
    if (events.size() > 300) events.erase(events.begin());
}

}  // namespace nb
