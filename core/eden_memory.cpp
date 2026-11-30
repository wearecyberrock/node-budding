// Memory: RAM (short-term) and long-term memory neurons, sleep, memory tests, memory nites.
#include <algorithm>

#include "eden.hpp"

namespace nb {

MemEntry* EdenBrain::find_entry(const std::string& key) {
    if (key.empty()) return nullptr;
    for (auto* list : {&ram, &ltm})
        for (int m : *list)
            for (auto& e : nodes[m].entries)
                if (e.key == key) return &e;
    return nullptr;
}

MemEntry* EdenBrain::entry_by_id(const std::string& id, int* owner) {
    for (auto* list : {&ram, &ltm})
        for (int m : *list)
            for (auto& e : nodes[m].entries)
                if (e.id == id) { if (owner) *owner = m; return &e; }
    return nullptr;
}

std::vector<int> EdenBrain::entry_path(const MemEntry& m) {
    std::vector<int> idx;
    for (int uid : m.path) {
        int n = node_by_uid(uid);
        if (n >= 0 && nodes[n].kind == NK::Hid) idx.push_back(n);
    }
    if (idx.empty() && m.y >= 0) {
        std::vector<std::pair<double, int>> into;
        for (int c : nodes[outputs[m.y]].inc)
            if (nodes[conns[c].from].kind == NK::Hid) into.push_back({std::fabs(conns[c].w), conns[c].from});
        std::sort(into.rbegin(), into.rend());
        for (size_t i = 0; i < into.size() && i < 3; i++) idx.push_back(into[i].second);
    }
    std::sort(idx.begin(), idx.end(), [&](int a, int b) { return nodes[a].order < nodes[b].order; });
    return idx;
}

// RAM: a fast, small, fleeting store. A surprising pattern goes in straight away.
void EdenBrain::write_ram(const Example& ex, int y) {
    if (ex.key.empty() || find_entry(ex.key)) return;
    MemEntry e;
    e.key = ex.key;
    e.x = ex.x;
    e.y = y;
    e.path = paths[y];
    e.born = e.last_hit = lessons;
    int slot = -1;
    if (int(ram.size()) >= P.ram_max || !room()) {
        if (ram.empty()) return;
        slot = ram[0];
        for (int m : ram) {
            const MemEntry& a = nodes[m].entries[0];
            const MemEntry& b = nodes[slot].entries[0];
            if (a.hits < b.hits || (a.hits == b.hits && a.last_hit < b.last_hit)) slot = m;
        }
        stats.ram_forgot++;
    } else {
        slot = add_node(NK::Ram, "R" + std::to_string(++next_r), 0.5);
        nodes[slot].capacity = 1;
    }
    e.id = nodes[slot].id;
    nodes[slot].entries.assign(1, e);
    nodes[slot].born = lessons;
    stats.ram_written++;
    if (stats.ram_written <= 4 || stats.ram_written % 25 == 0)
        log("mem", "stored \"" + ex.key + "\" → " + std::to_string(y) + " in RAM neuron " + nodes[slot].id);
}

void EdenBrain::expire_ram() {
    if (ideas.observer) observe_memory();
    for (int m : std::vector<int>(ram)) {
        const MemEntry& e = nodes[m].entries[0];
        if (ideas.ltm && !ideas.observer && e.hits >= P.remember_hits) { remember(m); continue; }
        if (P.pattern_focus > 0.5 && ideas.ltm && e.hits >= 1) { remember(m); continue; }
        if (lessons - e.last_hit > P.ram_ttl) { remove_node(m); stats.ram_forgot++; }
    }
}

// short-term to long-term: the entry moves into a long-term bank and its RAM neuron is freed
bool EdenBrain::remember(int rn) {
    if (!ideas.ltm || rn < 0 || nodes[rn].kind != NK::Ram || nodes[rn].entries.empty()) return false;
    int bank = -1;
    for (int l : ltm) if (int(nodes[l].entries.size()) < nodes[l].capacity) { bank = l; break; }
    if (bank < 0 && int(ltm.size()) < P.ltm_max) {
        bank = add_node(NK::Ltm, "L" + std::to_string(++next_l), 0.5);
        nodes[bank].capacity = P.ltm_capacity;
    }
    if (bank < 0) {
        // every bank is full: overwrite an absorbed entry first, otherwise the least used one
        int bi = -1, ei = -1, bh = 0;
        bool babs = false;
        for (int l : ltm)
            for (int j = 0; j < int(nodes[l].entries.size()); j++) {
                const MemEntry& e = nodes[l].entries[j];
                if (bi < 0 || (e.absorbed && !babs) || (e.absorbed == babs && e.hits < bh)) {
                    bi = l; ei = j; babs = e.absorbed; bh = e.hits;
                }
            }
        if (bi < 0) return false;
        nodes[bi].entries.erase(nodes[bi].entries.begin() + ei);
        bank = bi;
    }
    MemEntry e = nodes[rn].entries[0];
    e.id = nodes[bank].id + "." + std::to_string(++nodes[bank].next_entry);
    e.failed = 0;
    std::string from = nodes[rn].id;
    nodes[bank].entries.push_back(e);
    remove_node(rn);
    stats.ltm_stored++;
    if (stats.ltm_stored <= 5 || stats.ltm_stored % 20 == 0)
        log("ltm", "moved \"" + e.key + "\" from " + from + " to long-term memory " + e.id);
    return true;
}

// memories double as tests: would knocking this neuron out break something already learned?
const MemEntry* EdenBrain::breaks_regression(int node) {
    std::vector<const MemEntry*> tests;
    for (const auto& f : fossils) tests.push_back(&f);
    for (auto* list : {&ram, &ltm})
        for (int m : *list)
            for (const auto& e : nodes[m].entries) tests.push_back(&e);
    std::vector<const MemEntry*> known;
    for (auto* t : tests) {
        Example ex{t->x, t->y, t->key};
        if (net_answer(ex) == t->y) known.push_back(t);
    }
    nodes[node].knocked = true;
    const MemEntry* broken = nullptr;
    for (auto* t : known) {
        Example ex{t->x, t->y, t->key};
        if (net_answer(ex) != t->y) { broken = t; break; }
    }
    nodes[node].knocked = false;
    return broken;
}

void EdenBrain::sleep() {
    stats.sleeps++;
    std::vector<MemEntry> todo;
    for (int m : ram) todo.push_back(nodes[m].entries[0]);
    for (int l : ltm) for (const auto& e : nodes[l].entries) if (!e.absorbed) todo.push_back(e);
    // CLS Prioritized Replay: sort memories by current prediction error (highest error first)
    if (P.cls_sleep > 0.5 && todo.size() > 1) {
        std::sort(todo.begin(), todo.end(), [&](const MemEntry& a, const MemEntry& b) {
            forward(Example{a.x, a.y, a.key}, false, false);
            double loss_a = 1.0 - p_net[a.y];
            forward(Example{b.x, b.y, b.key}, false, false);
            double loss_b = 1.0 - p_net[b.y];
            return loss_a > loss_b;
        });
    }

    for (int round = 0; round < P.sleep_rounds; round++) {
        for (size_t i = 0; i < todo.size(); i++) {
            const auto& e = todo[i];
            train_on(Example{e.x, e.y, e.key}, e.y);
            // Interleaved replay: mix in recent background examples from buffer to prevent class forgetting
            if (P.cls_sleep > 0.5 && !buffer.empty()) {
                const auto& bg = buffer[r.below(int(buffer.size()))];
                train_on(bg, bg.y);
            }
        }
    }
    int absorbed = 0;
    std::vector<MemEntry> stuck;
    for (const auto& t : todo) {
        int owner = -1;
        MemEntry* e = entry_by_id(t.id, &owner);
        if (!e) continue;
        forward(Example{e->x, e->y, e->key}, false, false);
        if (argmax(z_net) == e->y && p_net[e->y] > P.absorb_p) {
            absorbed++;
            stats.absorbed++;
            if (nodes[owner].kind == NK::Ram) {
                fossils.push_back(*e);
                if (fossils.size() > 40) fossils.erase(fossils.begin());
                remove_node(owner);
            } else e->absorbed = true;
        } else if (++e->failed >= 2) {
            e->failed = 0;
            stuck.push_back(*e);
        }
    }
    for (const auto& m : stuck) grow_for(m);
    if (ideas.cleanup && !calm) { merge_duplicates(); prune_dead(); }
    relabel();
    log("sleep", "slept: replayed " + std::to_string(todo.size()) + " memories, " + std::to_string(absorbed) +
                     " absorbed into the wiring");
}

// a memory that won't absorb means the wiring lacks room there
void EdenBrain::grow_for(const MemEntry& m) {
    if (ideas.dormant) {
        for (size_t g = 0; g < dormant.size(); g++) {
            if (dormant[g].top_class != m.y) continue;
            std::string id = dormant[g].id;
            if (reexpress(g)) { log("wake", "memory " + m.id + " won't absorb, re-expressed dormant gene " + id); return; }
        }
    }
    if (!ideas.budding || int(tours.size()) >= P.max_tours + 1 || !room()) return;
    std::vector<int> cands;
    for (int n : entry_path(m)) if (!nodes[n].in_tour) cands.push_back(n);
    if (cands.empty()) for (int h : hidden) if (!nodes[h].in_tour) cands.push_back(h);
    if (cands.empty()) return;
    int best = cands[0];
    for (int n : cands) if (nodes[n].stress > nodes[best].stress) best = n;
    bud(best, "memory " + m.id + " won't absorb");
}

// memory nites carry one memory along its path and teach each neuron they pass
bool EdenBrain::send_memnite(const std::string& id) {
    if (int(memnites.size()) >= P.memnite_max) return false;
    MemEntry* e = entry_by_id(id);
    if (!e) return false;
    std::vector<int> path = entry_path(*e);
    if (path.empty()) return false;
    MemNite mn;
    mn.entry_id = e->id; mn.key = e->key; mn.x = e->x; mn.y = e->y;
    for (int n : path) mn.path.push_back(nodes[n].uid);
    memnites.push_back(mn);
    stats.memnites_sent++;
    if (stats.memnites_sent <= 3 || stats.memnites_sent % 20 == 0)
        log("memnite", "memory nite carries " + id + " (\"" + e->key + "\" → " + std::to_string(e->y) + ") along " +
                           std::to_string(path.size()) + " neurons");
    return true;
}

void EdenBrain::step_memnites() {
    if (!ideas.observer && lessons % P.memnite_every == 0) {
        std::vector<std::string> ids;
        for (auto* list : {&ram, &ltm})
            for (int m : *list) for (const auto& e : nodes[m].entries) if (!e.absorbed) ids.push_back(e.id);
        if (!ids.empty()) send_memnite(ids[r.below(int(ids.size()))]);
    }
    std::vector<MemNite> keep;
    for (auto& mn : memnites) {
        int node = -1;
        while (mn.pos < mn.path.size() && (node = node_by_uid(mn.path[mn.pos])) < 0) mn.pos++;
        if (node < 0) continue;
        train_on(Example{mn.x, mn.y, mn.key}, mn.y, node);
        nodes[node].scent += 1;
        stats.memnite_visits++;
        if (++mn.pos < mn.path.size()) keep.push_back(mn);
    }
    memnites.swap(keep);
}

}  // namespace nb
