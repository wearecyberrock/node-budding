// Eden: the node budding brain. Members are public so the tests and the C API can inspect them.
#pragma once
#include <unordered_map>

#include "nodebud.hpp"

namespace nb {

enum class NK : uint8_t { In, Out, Hid, Ram, Ltm, Obs, Mye };
enum class CK : uint8_t { Base, Bud, Mut, Call, Hardened, Nite, Grow };
const char* ck_name(CK k);
const char* nk_name(NK k);

struct Conn {
    int from = -1, to = -1;
    double w = 0;
    Adam opt;
    CK kind = CK::Base;
    long born = 0, id = 0;
    double usage = 0;
    double sheath = 0;  // myelin: 0 = fully plastic, up to sheath_max = that share of the wire is fixed
    double omega = 0;   // Synaptic Intelligence: path integral of gradient * weight update
    bool alive = false;
};

struct MemEntry {
    std::string id, key;
    std::vector<double> x;
    int y = -1;
    std::vector<int> path;  // node uids on the winning path when it was stored
    int hits = 0, failed = 0;
    long born = 0, last_hit = 0;
    bool absorbed = false;  // the wiring answers it alone now
};

struct Node {
    int uid = 0;
    std::string id;
    NK kind = NK::Hid;
    double order = 0;
    double b = 0;
    Adam bopt;
    double act = 0, delta = 0;
    double stress = 0, credit = 0, scent = 0;
    long born = 0;
    int gen = 0;
    std::string parent, variant, label;
    int top_class = -1;
    std::vector<int> inc, outg;
    bool alive = true, knocked = false, in_tour = false;
    int nites = 0;
    std::vector<MemEntry> entries;  // RAM holds one, long-term memory holds up to capacity
    int capacity = 0, next_entry = 0;
    std::vector<double> aff;  // average activation per class (the observer reads this)
    double aff_all = 0;
    std::vector<double> traffic;  // per answer: how hard training pulls on a missing shortcut
    // QuantState: a fixed core (an anchor input and the activation the neuron had when that input was
    // answered right) and a plastic shell (normal learning). alpha = how familiar the current input is.
    std::vector<double> anchor;
    double h_fixed = 0, hp = 0, alpha = 0;
    int anchor_y = -1, anchor_fail = 0, cluster = -1;
    int tier = 0; // 0=Plastic, 1=QuantState, 2=Memory
    double signal_throughput = 0.0;
    int mitosis_count = 0;
};

struct Gene {  // a retired neuron kept in the DNA
    std::string id, label, parent, variant, reason;
    int uid = 0, gen = 0, top_class = -1;
    double order = 0, b = 0;
    long retired_at = 0;
    std::vector<std::pair<int, double>> inc, out;  // (node uid, weight)
};

struct Tournament {
    int P = -1, B = -1;  // P = -1 for a neuron the observer grew from scratch
    long start = 0;
    std::string variant;
};

struct Nite { int node; int age; };

struct MemNite {
    std::string entry_id, key;
    std::vector<double> x;
    int y = -1;
    std::vector<int> path;  // node uids, input side first
    size_t pos = 0;
};

struct Event { long t; std::string type, text; };
struct InstrLog { long t; std::string source, line, result; bool ok; };

struct EdenParams {
    double mem_w = 6;
    int ram_max = 6, ram_ttl = 150;
    int ltm_max = 3, ltm_capacity = 16, remember_hits = 1;
    int sleep_every = 200, sleep_rounds = 3;
    double absorb_p = 0.6;
    int bud_every = 40, bud_min_age = 80, trial = 150, max_tours = 2;
    int mut_every = 20, mut_prune_age = 300;
    double mut_prune_w = 0.15;
    double call_thresh = 0.08, harden_usage = 0.12;
    int call_trial = 150;
    double merge_cos = 0.97;
    int nite_init = 12, nite_max = 40, nite_life = 500;
    double nite_move = 0.25, nite_wire = 0.004, nite_plast = 0.15, nite_noise = 0.02, nite_prod = 0.05;
    double base_min = 0.25;
    int memnite_max = 3, memnite_every = 100;
    int observer_every = 50;
    double calm_on_err = 0.08, calm_off_err = 0.15;
    // reward-only feedback: the observer holds structural growth until reward passes this level
    double growth_gate = 0.5;
    // learning-rate multiplier for a trial wire (mutation, nodenite, shortcut) in its first 100 lessons
    double trial_lr = 0.2;
    // myelin: each right answer wraps its path's wires a little more, up to sheath_max (0.8 = 80% fixed,
    // 20% left plastic); a wrong answer thins the sheath on the wires that misled it
    double sheath_max = 0.8, sheath_grow = 0.1, sheath_thin = 0.7;
    // 0 = no limit; otherwise the longest chain of thinking neurons allowed
    int max_depth = 0;
    // Surge of nodenites directly onto winning path nodes when an answer is right (0 to disable)
    int nite_surge = 2;
    double pattern_focus = 1.0;
    double dual_proc = 1.0;
    // QuantState neurons: 1 = on. gamma sets how fast familiarity falls off with distance from the anchor
    // (mean squared input difference); bunch_dist = how close two anchors must be to join one cluster
    double quant_state = 1.0, quant_gamma = 20.0, bunch_dist = 0.12;
    // The 5 brain structure upgrades:
    double net2net_bud = 1.0;    // Net2Net function-preserving widening (zero output noise on budding)
    double art_vigilance = 0.8;  // Adaptive Resonance Theory vigilance (match tracking for anchor recruitment)
    double si_myelin = 1.0;      // Synaptic Intelligence importance-weighted myelin sheath growth
    double soft_mem = 1.0;       // Soft kernel distance-weighted memory retrieval for similar inputs
    double cls_sleep = 1.0;
    double tier_quant_ratio = 0.35;
    double cell_mitosis = 1.0;
    int max_mitosis = 3;
    double pulsating_flow = 1.0;
    double pulse_amplitude = 0.08;      // Prioritized interleaved Complementary Learning Systems sleep replay
    bool set(const std::string& name, double value);
    static const std::vector<std::string>& names();
};

struct EdenStats {
    long buds = 0, iso_kept = 0, con_kept = 0, buds_lost = 0, parents_lost = 0, regression_saves = 0;
    long ram_written = 0, ram_forgot = 0, ltm_stored = 0, absorbed = 0, sleeps = 0, reexpressed = 0;
    long mut_wires = 0, calls = 0, hardened = 0, calls_closed = 0, pruned = 0, merged = 0;
    long sheath_wraps = 0, sheath_thins = 0;
    long nites_born = 0, nite_wires = 0, memnites_sent = 0, memnite_visits = 0;
    long observer_runs = 0, observer_buds = 0, observer_grows = 0, grow_kept = 0, grow_lost = 0;
    long calm_on = 0, calm_off = 0, instructions = 0, mem_recalls = 0;
    long anchors_set = 0, anchors_released = 0, bunch_wires = 0;
    void to_json(JW& w) const;
};

class EdenBrain : public Brain {
public:
    EdenBrain(uint32_t seed, int n_in, int n_out, const RaceConfig& cfg, const Ideas& ideas);
    int act(const Example& ex, bool explore) override;
    void feedback(const Example& ex, int answer, double reward, int y_known) override;
    int answer(const Example& ex) override;
    void practice(int) override {}
    int neurons() const override;
    void view_json(JW& w, const Example& ex) override;

    std::string dna();
    struct InstrResult { std::string line; bool ok; std::string msg; };
    std::vector<InstrResult> execute(const std::string& text, const std::string& source);
    void stats_json(JW& w) const;

    // ---- graph ----
    int add_node(NK kind, const std::string& id, double order);
    int new_hidden(double order, int gen);
    void remove_node(int i);
    int add_conn(int from, int to, double w, CK kind);
    void remove_conn(int c);
    bool can_connect(int from, int to) const;
    int find_conn(int from, int to) const;
    int node_by_id(const std::string& id) const;
    int node_by_uid(int uid) const;
    int inner_count() const;
    bool room() const { return inner_count() < cap; }
    void forward(const Example& ex, bool use_mem, bool noise);
    void backward(const std::vector<double>& dout, int only_node = -1);
    void train_on(const Example& ex, int y, int only_node = -1);
    int net_answer(const Example& ex);
    void record_path(int cls);
    void log(const std::string& type, const std::string& text);

    // ---- growth and selection ----
    void auto_connect();
    void update_traffic();
    void maintain_conns();
    void maybe_bud();
    int bud(int P, const std::string& reason);
    void maybe_mitosis();
    int mitosis(int P);
    int grow_for_class(int k);
    void resolve(Tournament t);
    double val_reward();
    const MemEntry* breaks_regression(int node);
    void retire(int n, const std::string& reason);
    bool reexpress(size_t gene);
    void merge_duplicates();
    void merge_into(int keep, int gone);
    void prune_dead();
    void relabel();

    // ---- memory ----
    MemEntry* find_entry(const std::string& key);
    MemEntry* entry_by_id(const std::string& id, int* owner = nullptr);
    void write_ram(const Example& ex, int y);
    void expire_ram();
    bool remember(int ram_node);
    void sleep();
    void grow_for(const MemEntry& m);
    bool send_memnite(const std::string& entry_id);
    void step_memnites();
    std::vector<int> entry_path(const MemEntry& m);

    // ---- myelin and depth ----
    void wrap_path(int cls);
    void thin_sheath(int wrong, int right);
    int depth_of(int n) const;
    int height_of(int n) const;
    void organs();

    // ---- chemistry and the observer ----
    void step_nites();
    void spawn_nite(int node);
    double plasticity(int node) const;
    void observe();
    void observe_memory();

    // ---- QuantState ----
    void anchor_path(const Example& ex, int cls);
    void check_anchors(bool right);
    void bunch_clusters(std::vector<std::string>& lines);

    // ---- state ----
    Rng r;
    Ideas ideas;
    EdenParams P;
    EdenStats stats;
    int n_in, n_out, cap;
    double lr;
    std::vector<Node> nodes;
    std::vector<Conn> conns;
    std::vector<int> free_conns;
    std::unordered_map<long long, int> conn_key;
    std::vector<int> inputs, outputs, hidden, topo, ram, ltm;
    int observer = -1, myelin_node = -1;
    bool dirty = true;
    int next_uid = 0, next_h = 0, next_r = 0, next_l = 0;
    long next_conn_id = 0;
    std::vector<double> z_net, z_all, p_net, p_all;
    int matched_node = -1, matched_entry = -1;  // memory entry that fired on the last forward pass
    std::string matched_id;
    std::vector<Gene> dormant;
    std::vector<MemEntry> fossils;
    std::vector<Example> buffer;  // recent known right answers
    std::vector<Event> events;
    std::vector<InstrLog> instr_log;
    std::vector<Tournament> tours;
    std::vector<Nite> nites;
    std::vector<MemNite> memnites;
    std::vector<std::vector<int>> paths;  // winning path per class (node uids)
    std::vector<int> last_path;
    std::vector<double> class_reward;     // per class, how often it is right
    std::vector<long> class_seen;
    double reward_ema = 0, err_ema = 1, baseline = 0, base = 1, nite_prod = 0;
    bool calm = false;
    bool blind = false;  // only told right/wrong: the observer is holding off on rebuilding
    bool growth_ok() const { return !calm && !blind; }
    double nite_acc = 0;
};

}  // namespace nb
