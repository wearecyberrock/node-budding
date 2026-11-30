// Growth and selection: mutation wires, shortcuts, budding, tournaments, dormant genes, cleanup.
#include <algorithm>

#include "eden.hpp"

namespace nb {

void EdenBrain::auto_connect() {
    std::vector<int> froms = inputs, tos = hidden;
    froms.insert(froms.end(), hidden.begin(), hidden.end());
    tos.insert(tos.end(), outputs.begin(), outputs.end());
    for (int tries = 0; tries < 12; tries++) {
        int a = froms[r.below(int(froms.size()))], b = tos[r.below(int(tos.size()))];
        if (!can_connect(a, b)) continue;
        add_conn(a, b, 0, CK::Mut);
        stats.mut_wires++;
        if (stats.mut_wires <= 3 || stats.mut_wires % 40 == 0)
            log("grow", "mutation: " + nodes[a].id + " grew a new wire to " + nodes[b].id);
        return;
    }
}

// a missing wire that training keeps pulling on gets opened as a trial shortcut
void EdenBrain::update_traffic() {
    auto pull = [&](int from) {
        Node& f = nodes[from];
        if (f.act == 0) return;
        for (int k = 0; k < n_out; k++) {
            int to = outputs[k];
            if (find_conn(from, to) >= 0) continue;
            double v = 0.95 * f.traffic[k] + 0.05 * nodes[to].delta * f.act;
            if (std::fabs(v) > P.call_thresh) {
                add_conn(from, to, v > 0 ? -0.05 : 0.05, CK::Call);
                nodes[from].traffic[k] = 0;
                stats.calls++;
            } else nodes[from].traffic[k] = v;
        }
    };
    for (int i : inputs) pull(i);
    for (int h : std::vector<int>(hidden)) pull(h);
}

void EdenBrain::maintain_conns() {
    std::vector<int> drop;
    for (int c = 0; c < int(conns.size()); c++) {
        Conn& k = conns[c];
        if (!k.alive) continue;
        long age = lessons - k.born;
        if (k.kind == CK::Call && age >= P.call_trial) {
            if (k.usage > P.harden_usage) {
                k.kind = CK::Hardened;
                stats.hardened++;
                if (stats.hardened <= 3 || stats.hardened % 10 == 0)
                    log("shortcut", "shortcut " + nodes[k.from].id + "→" + nodes[k.to].id + " used a lot, now a permanent wire");
            } else { drop.push_back(c); stats.calls_closed++; }
        } else if ((k.kind == CK::Mut || k.kind == CK::Nite) && age >= P.mut_prune_age && std::fabs(k.w) < P.mut_prune_w) {
            drop.push_back(c); stats.pruned++;
        } else if (k.kind == CK::Hardened && age > 800 && k.usage < 0.02) {
            drop.push_back(c); stats.pruned++;
        }
    }
    for (int c : drop) remove_conn(c);
}

void EdenBrain::maybe_bud() {
    if (int(tours.size()) >= P.max_tours || !room()) return;
    int best = -1;
    double best_s = -1;
    for (int h : hidden) {
        const Node& n = nodes[h];
        if (n.in_tour || lessons - n.born < P.bud_min_age) continue;
        double s = (n.credit + 0.01) * std::sqrt(n.stress);
        if (s > best_s) { best_s = s; best = h; }
    }
    if (best >= 0) bud(best, "proven path under load");
}

int EdenBrain::bud(int Pi, const std::string& reason) {
    if (!room() || Pi < 0 || nodes[Pi].kind != NK::Hid) return -1;
    std::string variant = ideas.mutation && stats.buds % 2 == 1 ? "connected" : "isolated";
    double order = nodes[Pi].order + 0.0005 + r.next() * 0.0005;
    int B = new_hidden(order, nodes[Pi].gen + 1);
    nodes[B].b = nodes[Pi].b;
    nodes[B].parent = nodes[Pi].id;
    nodes[B].variant = variant;
    double max_in = 0;
    for (int c : nodes[Pi].inc) max_in = std::max(max_in, std::fabs(conns[c].w));
    std::vector<int> inc = nodes[Pi].inc, outg = nodes[Pi].outg;
    for (int c : inc) {
        int from = conns[c].from;
        double w = conns[c].w;
        if (P.net2net_bud > 0.5) {
            // Net2Net: exact copy of incoming weights to preserve functionality
            if (!can_connect(from, B)) continue;
            add_conn(from, B, w, CK::Bud);
        } else {
            if (std::fabs(w) < 0.2 * max_in || !can_connect(from, B)) continue;  // refine: drop weak noise
            bool blank = r.next() < 0.1;
            add_conn(from, B, blank ? 0 : w * (1 + 0.25 * r.gauss()), CK::Bud);
        }
    }
    for (int c : outg) {
        int to = conns[c].to;
        if (!can_connect(B, to)) continue;
        conns[c].w /= 2;  // split the outgoing weight exactly in half so sum W_p + W_b == W_orig
        double w = conns[c].w;
        double out_noise = P.net2net_bud > 0.5 ? 0.0 : (0.1 * r.gauss());
        add_conn(B, to, w * (1 + out_noise), CK::Bud);
    }
    if (variant == "connected") {
        std::vector<int> froms;
        for (int i : inputs) if (can_connect(i, B)) froms.push_back(i);
        for (int h : hidden) if (can_connect(h, B)) froms.push_back(h);
        for (int i = 0; i < 2 && !froms.empty(); i++) {
            int j = r.below(int(froms.size()));
            add_conn(froms[j], B, 0.1 * r.gauss(), CK::Mut);
            froms.erase(froms.begin() + j);
        }
        std::vector<int> tos;
        for (int o : outputs) if (can_connect(B, o)) tos.push_back(o);
        if (!tos.empty()) add_conn(B, tos[r.below(int(tos.size()))], 0, CK::Mut);
    }
    nodes[Pi].in_tour = nodes[B].in_tour = true;
    tours.push_back({Pi, B, lessons, variant});
    stats.buds++;
    log("bud", nodes[Pi].id + " budded → " + nodes[B].id + " (" + variant + " copy, " + reason + ")");
    return B;
}

// a fresh neuron aimed at one answer: its input wires start as that answer's average pattern
int EdenBrain::grow_for_class(int k) {
    if (!room() || k < 0 || k >= n_out) return -1;
    std::vector<double> mk(n_in, 0), all(n_in, 0);
    int nk = 0, na = 0;
    for (const auto& e : buffer) {
        for (int i = 0; i < n_in; i++) { all[i] += e.x[i]; if (e.y == k) mk[i] += e.x[i]; }
        na++;
        if (e.y == k) nk++;
    }
    int h = new_hidden(1 + r.next() * 0.01, 0);
    nodes[h].variant = "grown";
    nodes[h].label = "grown for answer " + std::to_string(k);
    for (int i = 0; i < n_in; i++) {
        double d = (nk ? mk[i] / nk : 0) - (na ? all[i] / na : 0);
        add_conn(inputs[i], h, 2 * d + 0.1 * r.gauss(), CK::Grow);
    }
    add_conn(h, outputs[k], 0.3, CK::Grow);
    nodes[h].in_tour = true;
    tours.push_back({-1, h, lessons, "grown"});
    return h;
}

// expected reward: average confidence in the right answer over recent known answers
double EdenBrain::val_reward() {
    size_t n = std::min<size_t>(96, buffer.size());
    if (!n) return 0;
    double s = 0;
    for (size_t i = buffer.size() - n; i < buffer.size(); i++) {
        forward(buffer[i], false, false);
        s += p_net[buffer[i].y];
    }
    return s / double(n);
}

void EdenBrain::resolve(Tournament t) {
    bool live = std::any_of(tours.begin(), tours.end(), [&](const Tournament& x) {
        return x.P == t.P && x.B == t.B && x.start == t.start; });
    if (!live) return;  // an earlier decision this lesson already removed one of them
    tours.erase(std::remove_if(tours.begin(), tours.end(), [&](const Tournament& x) {
        return x.P == t.P && x.B == t.B && x.start == t.start; }), tours.end());
    int Pn = t.P, Bn = t.B;
    if (Pn >= 0) nodes[Pn].in_tour = false;
    nodes[Bn].in_tour = false;
    double R0 = val_reward();
    nodes[Bn].knocked = true;
    double Rb = val_reward();
    nodes[Bn].knocked = false;
    double Rp = R0;
    if (Pn >= 0) { nodes[Pn].knocked = true; Rp = val_reward(); nodes[Pn].knocked = false; }
    double margin = 0.003 + 0.02 * (1 - R0), valB = R0 - Rb, valP = R0 - Rp;
    if (Pn < 0) {
        if (valB > margin) { stats.grow_kept++; log("keep", "grown neuron " + nodes[Bn].id + " earns its place"); return; }
        if (ideas.regression && breaks_regression(Bn)) { stats.regression_saves++; return; }
        stats.grow_lost++;
        retire(Bn, "grown neuron added nothing");
        return;
    }
    bool con = t.variant == "connected";
    if (valB > margin && valP > margin) {
        (con ? stats.con_kept : stats.iso_kept)++;
        log("keep", nodes[Bn].id + " and " + nodes[Pn].id + " both earn their place, network grew");
        return;
    }
    int loser = valB <= valP ? Bn : Pn, winner = loser == Bn ? Pn : Bn;
    if (ideas.regression) {
        if (const MemEntry* broken = breaks_regression(loser)) {
            stats.regression_saves++;
            log("save", "removing " + nodes[loser].id + " would break memory \"" + broken->key + "\", kept it");
            return;
        }
    }
    if (loser == Bn) stats.buds_lost++;
    else { stats.parents_lost++; (con ? stats.con_kept : stats.iso_kept)++; }
    retire(loser, "lost to " + nodes[winner].id);
}

void EdenBrain::retire(int n, const std::string& reason) {
    if (ideas.dormant) {
        Gene g;
        const Node& x = nodes[n];
        g.id = x.id; g.uid = x.uid; g.label = x.label; g.parent = x.parent; g.variant = x.variant;
        g.reason = reason; g.gen = x.gen; g.top_class = x.top_class; g.order = x.order; g.b = x.b;
        g.retired_at = lessons;
        for (int c : x.inc) g.inc.push_back({nodes[conns[c].from].uid, conns[c].w});
        for (int c : x.outg) g.out.push_back({nodes[conns[c].to].uid, conns[c].w});
        dormant.push_back(g);
        if (dormant.size() > 24) dormant.erase(dormant.begin());
        log("dormant", x.id + " " + reason + ", now a dormant gene");
    } else log("delete", nodes[n].id + " " + reason + ", deleted");
    remove_node(n);
}

bool EdenBrain::reexpress(size_t gi) {
    if (gi >= dormant.size() || !room() || node_by_uid(dormant[gi].uid) >= 0) return false;
    Gene g = dormant[gi];
    int n = add_node(NK::Hid, g.id, g.order);
    Node& x = nodes[n];
    x.uid = g.uid; x.b = g.b; x.parent = g.parent; x.gen = g.gen; x.variant = g.variant;
    x.label = g.label; x.top_class = g.top_class;
    for (auto& [uid, w] : g.inc) { int f = node_by_uid(uid); if (f >= 0 && can_connect(f, n)) add_conn(f, n, w, CK::Bud); }
    for (auto& [uid, w] : g.out) { int t = node_by_uid(uid); if (t >= 0 && can_connect(n, t)) add_conn(n, t, w, CK::Bud); }
    dormant.erase(dormant.begin() + long(gi));
    stats.reexpressed++;
    return true;
}

void EdenBrain::merge_into(int keep, int gone) {
    std::vector<int> outg = nodes[gone].outg;
    for (int c : outg) {
        int to = conns[c].to;
        double w = conns[c].w;
        int ex = find_conn(keep, to);
        if (ex >= 0) conns[ex].w += w;
        else if (can_connect(keep, to)) add_conn(keep, to, w, conns[c].kind);
    }
    log("merge", "DNA cleanup: " + nodes[gone].id + " was a duplicate of " + nodes[keep].id + ", merged");
    remove_node(gone);
    stats.merged++;
}

// DNA cleanup: two genes that compute the same thing get merged into one
void EdenBrain::merge_duplicates() {
    std::vector<int> H;
    for (int h : hidden) if (!nodes[h].in_tour) H.push_back(h);
    std::vector<std::vector<std::pair<int, double>>> vec(H.size());
    std::vector<double> norm(H.size());
    for (size_t i = 0; i < H.size(); i++) {
        for (int c : nodes[H[i]].inc) vec[i].push_back({conns[c].from, conns[c].w});
        std::sort(vec[i].begin(), vec[i].end());
        double s = nodes[H[i]].b * nodes[H[i]].b;
        for (auto& e : vec[i]) s += e.second * e.second;
        norm[i] = std::sqrt(s);
    }
    std::vector<char> gone(H.size(), 0);
    for (size_t i = 0; i < H.size(); i++) {
        for (size_t j = i + 1; j < H.size() && !gone[i]; j++) {
            if (gone[j] || norm[i] == 0 || norm[j] == 0) continue;
            double ratio = norm[i] / norm[j];
            if (ratio < 0.8 || ratio > 1.25) continue;
            double dot = nodes[H[i]].b * nodes[H[j]].b;
            size_t a = 0, b = 0;
            while (a < vec[i].size() && b < vec[j].size()) {
                if (vec[i][a].first == vec[j][b].first) dot += vec[i][a++].second * vec[j][b++].second;
                else if (vec[i][a].first < vec[j][b].first) a++;
                else b++;
            }
            if (dot / (norm[i] * norm[j]) < P.merge_cos) continue;
            bool i_older = nodes[H[i]].born <= nodes[H[j]].born;
            merge_into(i_older ? H[i] : H[j], i_older ? H[j] : H[i]);
            gone[i_older ? j : i] = 1;
        }
    }
}


void EdenBrain::maybe_mitosis() {
    if (P.cell_mitosis <= 0.5 || !room()) return;
    int best = -1;
    double best_signal = 0.15;
    for (int h : hidden) {
        const Node& n = nodes[h];
        if (n.in_tour || n.mitosis_count >= P.max_mitosis) continue;
        if (n.signal_throughput > best_signal) {
            best_signal = n.signal_throughput;
            best = h;
        }
    }
    if (best >= 0 && r.next() < 0.35) {
        mitosis(best);
    }
}

int EdenBrain::mitosis(int Pi) {
    if (!room() || Pi < 0 || nodes[Pi].kind != NK::Hid) return -1;
    Node& parent = nodes[Pi];
    double order = parent.order + 0.0005 + r.next() * 0.0005;
    int D = new_hidden(order, parent.gen + 1);
    Node& daughter = nodes[D];
    daughter.b = parent.b;
    daughter.parent = parent.id;
    daughter.variant = "mitosis";
    daughter.mitosis_count = parent.mitosis_count + 1;
    parent.mitosis_count++;

    // Net2Net weight splitting so division preserves network function:
    std::vector<int> inc = parent.inc, outg = parent.outg;
    for (int c : inc) {
        int from = conns[c].from;
        if (can_connect(from, D)) add_conn(from, D, conns[c].w, CK::Bud);
    }
    for (int c : outg) {
        int to = conns[c].to;
        if (can_connect(D, to)) {
            conns[c].w /= 2.0;
            add_conn(D, to, conns[c].w, CK::Bud);
        }
    }
    // Signal-dependent arborization: number of new exploratory connections is proportional to parent's signal strength!
    int k_spawn = std::clamp(1 + int(4.0 * parent.signal_throughput), 1, 6);
    std::vector<int> candidates_in;
    for (int i : inputs) if (can_connect(i, D)) candidates_in.push_back(i);
    for (int h : hidden) if (can_connect(h, D)) candidates_in.push_back(h);
    for (int s = 0; s < k_spawn && !candidates_in.empty(); s++) {
        int idx = r.below(int(candidates_in.size()));
        add_conn(candidates_in[idx], D, 0.05 * r.gauss(), CK::Mut);
        candidates_in.erase(candidates_in.begin() + idx);
    }
    std::vector<int> candidates_out;
    for (int h : hidden) if (can_connect(D, h)) candidates_out.push_back(h);
    for (int o : outputs) if (can_connect(D, o)) candidates_out.push_back(o);
    for (int s = 0; s < k_spawn && !candidates_out.empty(); s++) {
        int idx = r.below(int(candidates_out.size()));
        add_conn(D, candidates_out[idx], 0.05 * r.gauss(), CK::Mut);
        candidates_out.erase(candidates_out.begin() + idx);
    }

    stats.buds++;
    log("mitosis", parent.id + " divided (mitosis gen " + std::to_string(daughter.mitosis_count) +
                   ", signal " + std::to_string(int(parent.signal_throughput * 100)) + "%, " +
                   std::to_string(k_spawn) + " arbor wires) → " + daughter.id);
    return D;
}

void EdenBrain::prune_dead() {
    for (int h : std::vector<int>(hidden)) {
        const Node& n = nodes[h];
        if (n.in_tour || (!n.inc.empty() && !n.outg.empty())) continue;
        remove_node(h);
        stats.pruned++;
    }
}

}  // namespace nb
