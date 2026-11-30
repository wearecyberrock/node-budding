// The text DNA: Eden written out as text, plus the instruction language that edits it.
// The observer node writes these instructions; so can a person or an agent through the API.
#include <algorithm>
#include <cctype>
#include <sstream>

#include "eden.hpp"

namespace nb {

static std::string signed2(double w) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%+.2f", w);
    return buf;
}

void EdenBrain::relabel() {
    std::vector<std::vector<double>> sum(hidden.size(), std::vector<double>(n_out, 0));
    std::vector<double> cnt(n_out, 0);
    for (const auto& e : buffer) {
        forward(e, false, false);
        cnt[e.y]++;
        for (size_t i = 0; i < hidden.size(); i++) sum[i][e.y] += nodes[hidden[i]].act;
    }
    std::vector<int> classes;
    for (int k = 0; k < n_out; k++) if (cnt[k]) classes.push_back(k);
    if (classes.size() < 3) return;
    for (size_t i = 0; i < hidden.size(); i++) {
        Node& n = nodes[hidden[i]];
        std::vector<double> mean;
        for (int k : classes) mean.push_back(sum[i][k] / cnt[k]);
        double mk = 0, mm = 0;
        for (size_t q = 0; q < classes.size(); q++) { mk += classes[q]; mm += mean[q]; }
        mk /= classes.size(); mm /= mean.size();
        double sxy = 0, sxx = 0, syy = 0;
        for (size_t q = 0; q < classes.size(); q++) {
            sxy += (classes[q] - mk) * (mean[q] - mm);
            sxx += (classes[q] - mk) * (classes[q] - mk);
            syy += (mean[q] - mm) * (mean[q] - mm);
        }
        double corr = sxy / std::sqrt(std::max(1e-12, sxx * syy));
        n.top_class = classes[std::max_element(mean.begin(), mean.end()) - mean.begin()];
        if (n.variant == "grown" && n.label.rfind("grown", 0) == 0 && lessons - n.born < P.trial) continue;
        if (std::sqrt(syy / mean.size()) < 0.05) n.label = "barely reacts";
        else if (corr > 0.85) n.label = "rises with the count";
        else if (corr < -0.85) n.label = "falls with the count";
        else n.label = "fires most for answer " + std::to_string(n.top_class);
    }
}

std::string EdenBrain::dna() {
    std::vector<int> order = hidden;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return nodes[a].order < nodes[b].order; });
    std::ostringstream o;
    o << "# EDEN DNA  lesson " << lessons << "\n";
    o << "# " << neurons() << "/" << (n_in + n_out + cap) << " neurons: " << n_in << " eyes, " << n_out << " answers, "
      << hidden.size() << " thinking, " << ram.size() << " RAM, " << ltm.size() << " long-term"
      << (observer >= 0 ? ", 1 observer" : "") << (myelin_node >= 0 ? ", 1 myelin" : "") << "\n";
    int wires = 0;
    for (auto& c : conns) wires += c.alive;
    int wrapped = 0;
    for (auto& c : conns) wrapped += c.alive && c.sheath >= 0.4;
    o << "# " << dormant.size() << " dormant genes, " << wires << " wires, " << wrapped << " of them myelinated (40%+ fixed)\n";
    o << "CHEMISTRY base " << signed2(base) << "  nodenites " << nites.size() << "  production " << signed2(nite_prod)
      << "/lesson  calm " << (calm ? "on" : "off") << "  reward " << signed2(reward_ema) << "\n";
    for (int i : order) {
        const Node& n = nodes[i];
        o << "\nNODE " << n.id << "  gen " << n.gen;
        if (!n.parent.empty()) o << "  bud of " << n.parent << " (" << n.variant << ")";
        else if (n.variant == "grown") o << "  grown by the observer";
        o << "  bias " << signed2(n.b);
        if (!n.label.empty()) o << "  \"" << n.label << "\"";
        if (n.nites) o << "  nodenites " << n.nites;
        if (!n.anchor.empty()) {
            o << "  quant: fixed core → " << n.anchor_y;
            if (n.cluster >= 0) o << " (bunch " << n.cluster << ")";
        }
        o << "\n  in ";
        if (n.inc.empty()) o << " -";
        for (int c : n.inc) {
            o << " " << nodes[conns[c].from].id << signed2(conns[c].w);
            if (conns[c].sheath >= 0.05) o << "~" << int(conns[c].sheath * 100) << "%";
        }
        o << "\n  out";
        if (n.outg.empty()) o << " -";
        for (int c : n.outg) o << " " << nodes[conns[c].to].id << signed2(conns[c].w);
        o << "\n";
    }
    bool header = false;
    for (auto& c : conns) {
        if (!c.alive || nodes[c.from].kind != NK::In || nodes[c.to].kind != NK::Out) continue;
        if (!header) { o << "\n"; header = true; }
        o << "WIRE " << nodes[c.from].id << ">" << nodes[c.to].id << " " << signed2(c.w) << " " << ck_name(c.kind) << "\n";
    }
    if (!ram.empty() || !ltm.empty()) o << "\n";
    for (int m : ram) {
        const MemEntry& e = nodes[m].entries[0];
        o << "RAM  " << e.id << "  pattern " << e.key << " → " << e.y << "  hits " << e.hits << "  forgets in "
          << std::max(0L, P.ram_ttl - (lessons - e.last_hit)) << " lessons\n";
    }
    for (int l : ltm) {
        o << "LONG " << nodes[l].id << "  " << nodes[l].entries.size() << "/" << nodes[l].capacity << " entries\n";
        for (const auto& e : nodes[l].entries)
            o << "  " << e.id << "  pattern " << e.key << " → " << e.y << "  hits " << e.hits << (e.absorbed ? "  absorbed" : "") << "\n";
    }
    if (!dormant.empty()) o << "\n";
    for (const auto& g : dormant)
        o << "DORMANT " << g.id << (g.label.empty() ? "" : "  \"" + g.label + "\"") << "  " << g.reason << " at lesson " << g.retired_at << "\n";
    if (!instr_log.empty()) o << "\n# recent instructions (observer, api)\n";
    size_t from = instr_log.size() > 15 ? instr_log.size() - 15 : 0;
    for (size_t i = from; i < instr_log.size(); i++)
        o << "# @" << instr_log[i].t << " " << instr_log[i].source << ": " << instr_log[i].line << "  -> " << instr_log[i].result << "\n";
    return o.str();
}

namespace {
std::string upper(std::string s) { for (auto& c : s) c = char(std::toupper((unsigned char)c)); return s; }
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
bool split_arrow(const std::string& s, std::string& a, std::string& b) {
    size_t p = s.find('>');
    if (p == std::string::npos) return false;
    a = s.substr(0, p);
    b = s.substr(p + 1);
    return !a.empty() && !b.empty();
}
}  // namespace

std::vector<EdenBrain::InstrResult> EdenBrain::execute(const std::string& text, const std::string& source) {
    std::vector<InstrResult> out;
    std::istringstream in(text);
    std::string raw;
    while (std::getline(in, raw)) {
        std::string line = trim(raw);
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ls(line);
        std::string cmd, a, b;
        ls >> cmd >> a >> b;
        cmd = upper(cmd);
        bool ok = false;
        std::string msg;
        auto hid = [&](const std::string& id) { int n = node_by_id(id); return n >= 0 && nodes[n].kind == NK::Hid ? n : -1; };
        if (cmd == "BUD") {
            int n = hid(a);
            if (n < 0) msg = "no thinking neuron called " + a;
            else if (!room()) msg = "no room: Eden is at its neuron cap";
            else {
                std::string why = trim(line.substr(line.find(a) + a.size()));
                int B = bud(n, why.empty() ? "instruction from " + source : why);
                ok = B >= 0;
                msg = ok ? a + " budded into " + nodes[B].id : "could not bud " + a;
                if (ok && source == "observer") stats.observer_buds++;
            }
        } else if (cmd == "GROW") {
            std::string v = a.rfind("class=", 0) == 0 ? a.substr(6) : a;
            int k = v.empty() ? -1 : std::atoi(v.c_str());
            if (k < 0 || k >= n_out) msg = "GROW needs class=<answer number>";
            else if (!room()) msg = "no room: Eden is at its neuron cap";
            else {
                int h = grow_for_class(k);
                ok = h >= 0;
                msg = ok ? "grew " + nodes[h].id + " aimed at answer " + v : "could not grow";
                if (ok) log("grow", source + " grew " + nodes[h].id + " to improve answer " + v);
                if (ok && source == "observer") stats.observer_grows++;
            }
        } else if (cmd == "WIRE" || cmd == "PRUNE") {
            std::string fa, fb;
            int f = -1, t = -1;
            if (split_arrow(a, fa, fb)) { f = node_by_id(fa); t = node_by_id(fb); }
            if (f < 0 || t < 0) msg = "write it as " + cmd + " <from>><to>, e.g. I3>O4";
            else if (cmd == "WIRE") {
                ok = can_connect(f, t) && add_conn(f, t, b.empty() ? 0 : std::atof(b.c_str()), CK::Mut) >= 0;
                msg = ok ? "wired " + a : "that wire can't be added (exists, or would point backwards)";
            } else {
                int c = find_conn(f, t);
                ok = c >= 0;
                if (ok) remove_conn(c);
                msg = ok ? "pruned " + a : "no such wire";
            }
        } else if (cmd == "RETIRE") {
            int n = hid(a);
            ok = n >= 0 && !nodes[n].in_tour;
            if (ok) retire(n, "retired by " + source);
            msg = ok ? a + " retired" : "can't retire " + a + " (missing, or in a tournament)";
        } else if (cmd == "WAKE") {
            ok = false;
            for (size_t g = 0; g < dormant.size() && !ok; g++) if (dormant[g].id == a) ok = reexpress(g);
            msg = ok ? a + " re-expressed from dormant DNA" : "no dormant gene " + a + " (or no room)";
        } else if (cmd == "MERGE") {
            int x = hid(a), y = hid(b);
            ok = x >= 0 && y >= 0 && x != y && !nodes[y].in_tour;
            if (ok) merge_into(x, y);
            msg = ok ? b + " merged into " + a : "MERGE needs two different thinking neurons";
        } else if (cmd == "REMEMBER") {
            int n = node_by_id(a);
            ok = remember(n);
            msg = ok ? a + " moved to long-term memory" : "can't remember " + a + " (not a RAM neuron, or long-term memory is off)";
        } else if (cmd == "SEND") {
            ok = ideas.memnites && send_memnite(a);
            msg = ok ? "memory nite sent with " + a : "can't send " + a + " (unknown entry, nites busy, or memory nites off)";
        } else if (cmd == "SET") {
            std::string k = upper(a);
            if (k == "NODENITES") {
                nite_prod = std::clamp(std::atof(b.c_str()), 0.0, 1.0);
                ok = true;
                msg = "nodenite production " + b + " per lesson";
            } else if (k == "CALM") {
                bool on = upper(b) == "ON";
                if (on != calm) {
                    calm = on;
                    (on ? stats.calm_on : stats.calm_off)++;
                    log("calm", on ? "doing well: rewiring paused to keep what it learned" : "slipping: rewiring back on");
                }
                ok = true;
                msg = std::string("calm ") + (on ? "on" : "off");
            } else msg = "SET knows nodenites <rate> and calm on|off";
        } else if (cmd == "SLEEP") {
            sleep();
            ok = true;
            msg = "slept";
        } else {
            msg = "unknown instruction " + cmd + " (BUD GROW WIRE PRUNE RETIRE WAKE MERGE REMEMBER SEND SET SLEEP)";
        }
        stats.instructions++;
        instr_log.push_back({lessons, source, line, msg, ok});
        if (instr_log.size() > 80) instr_log.erase(instr_log.begin());
        out.push_back({line, ok, msg});
    }
    return out;
}

void EdenStats::to_json(JW& w) const {
    w.obj();
#define F(x) w.kv(#x, x);
    F(buds) F(iso_kept) F(con_kept) F(buds_lost) F(parents_lost) F(regression_saves) F(ram_written) F(ram_forgot)
    F(ltm_stored) F(absorbed) F(sleeps) F(reexpressed) F(mut_wires) F(calls) F(hardened) F(calls_closed) F(pruned)
    F(sheath_wraps) F(sheath_thins)
    F(merged) F(nites_born) F(nite_wires) F(memnites_sent) F(memnite_visits) F(observer_runs) F(observer_buds)
    F(observer_grows) F(grow_kept) F(grow_lost) F(calm_on) F(calm_off) F(instructions) F(mem_recalls)
    F(anchors_set) F(anchors_released) F(bunch_wires)
#undef F
    w.end_obj();
}

void EdenBrain::stats_json(JW& w) const { stats.to_json(w); }

void EdenBrain::view_json(JW& w, const Example& ex) {
    if (!ex.x.empty()) forward(ex, ideas.ram || ideas.ltm, false);
    std::vector<int> depth(nodes.size(), 0);
    for (int i : topo) {
        int d = 1;
        for (int c : nodes[i].inc) if (nodes[conns[c].from].kind == NK::Hid) d = std::max(d, depth[conns[c].from] + 1);
        depth[i] = d;
    }
    std::vector<char> on_path(nodes.size(), 0), in_tour(nodes.size(), 0);
    for (int uid : last_path) { int n = node_by_uid(uid); if (n >= 0) on_path[n] = 1; }
    for (auto& t : tours) { if (t.P >= 0) in_tour[t.P] = 1; in_tour[t.B] = 1; }
    w.obj();
    w.kv("kind", "eden").kv("lesson", lessons).kv("neurons", neurons()).kv("cap", cap);
    w.kv("base", base).kv("nite_prod", nite_prod).kv("calm", calm).kv("err_ema", err_ema).kv("reward_ema", reward_ema);
    w.kv("matched", matched_id);
    w.key("p").arr();
    for (double v : p_all) w.num(v);
    w.end_arr();
    w.key("nodes").arr();
    for (int i = 0; i < int(nodes.size()); i++) {
        const Node& n = nodes[i];
        if (!n.alive) continue;
        w.obj().kv("i", i).kv("id", n.id).kv("k", nk_name(n.kind)).kv("a", std::round(n.act * 1000) / 1000);
        if (n.kind == NK::Hid) {
            w.kv("o", n.order).kv("d", depth[i]).kv("g", n.gen).kv("born", n.born).kv("nites", n.nites).kv("scent", n.scent).kv("tier", n.tier).kv("signal", std::round(n.signal_throughput * 100) / 100).kv("mitosis", n.mitosis_count);
            if (!n.parent.empty()) w.kv("parent", n.parent);
            if (!n.variant.empty()) w.kv("variant", n.variant);
            if (!n.label.empty()) w.kv("label", n.label);
            if (on_path[i]) w.kv("path", true);
            if (in_tour[i]) w.kv("tour", true);
            if (!n.anchor.empty()) w.kv("anchor", true).kv("ay", n.anchor_y).kv("alpha", std::round(n.alpha * 100) / 100);
            if (n.cluster >= 0) w.kv("cluster", n.cluster);
        }
        w.end_obj();
    }
    w.end_arr();
    w.key("wires").arr();
    for (auto& c : conns) {
        if (!c.alive) continue;
        w.arr().integer(c.from).integer(c.to).num(std::round(c.w * 1000) / 1000)
            .num(std::round(c.w * nodes[c.from].act * 1000) / 1000).integer(int(c.kind)).integer(lessons - c.born)
            .num(std::round(c.sheath * 100) / 100).end_arr();
    }
    w.end_arr();
    w.key("ram").arr();
    for (int m : ram) {
        const MemEntry& e = nodes[m].entries[0];
        w.obj().kv("i", m).kv("id", e.id).kv("key", e.key).kv("y", e.y).kv("hits", e.hits)
            .kv("ttl", std::max(0L, P.ram_ttl - (lessons - e.last_hit))).end_obj();
    }
    w.end_arr();
    w.key("ltm").arr();
    for (int l : ltm) {
        w.obj().kv("i", l).kv("id", nodes[l].id).kv("cap", nodes[l].capacity).key("entries").arr();
        for (const auto& e : nodes[l].entries)
            w.obj().kv("id", e.id).kv("key", e.key).kv("y", e.y).kv("hits", e.hits).kv("absorbed", e.absorbed).end_obj();
        w.end_arr().end_obj();
    }
    w.end_arr();
    w.key("nites").arr();
    for (auto& nt : nites) w.integer(nt.node);
    w.end_arr();
    w.key("memnites").arr();
    for (auto& mn : memnites) {
        int at = mn.pos < mn.path.size() ? node_by_uid(mn.path[mn.pos]) : -1;
        int prev = mn.pos > 0 ? node_by_uid(mn.path[mn.pos - 1]) : -1;
        w.obj().kv("id", mn.entry_id).kv("y", mn.y).kv("at", at).kv("from", prev).end_obj();
    }
    w.end_arr();
    w.kv("observer", observer).kv("myelin_node", myelin_node);
    // the latest 8 instructions, with the observer's routine production setting shown only once
    std::vector<size_t> shown;
    bool rate_shown = false;
    for (size_t i = instr_log.size(); i-- > 0 && shown.size() < 8;) {
        bool rate = instr_log[i].line.rfind("SET nodenites", 0) == 0 && instr_log[i].source == "observer";
        if (rate && rate_shown) continue;
        rate_shown = rate_shown || rate;
        shown.push_back(i);
    }
    w.key("instructions").arr();
    for (size_t k = shown.size(); k-- > 0;) {
        const auto& x = instr_log[shown[k]];
        w.obj().kv("t", x.t).kv("source", x.source).kv("line", x.line).kv("result", x.result).kv("ok", x.ok).end_obj();
    }
    w.end_arr();
    w.key("dormant").arr();
    for (auto& g : dormant) w.obj().kv("id", g.id).kv("label", g.label).kv("reason", g.reason).kv("t", g.retired_at).end_obj();
    w.end_arr();
    w.key("events").arr();
    size_t ef = events.size() > 12 ? events.size() - 12 : 0;
    for (size_t i = ef; i < events.size(); i++) w.obj().kv("t", events[i].t).kv("type", events[i].type).kv("text", events[i].text).end_obj();
    w.end_arr();
    w.key("stats");
    stats.to_json(w);
    w.end_obj();
}

}  // namespace nb
