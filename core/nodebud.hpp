// Node Budding: public C++ types shared by the engine, the C API and the tests.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "util.hpp"

namespace nb {

constexpr const char* kVersion = "2.0.0";

struct Example {
    std::vector<double> x;
    int y = -1;
    std::string key;  // the pattern's text ID, used by memory lookups
};

struct Dataset {
    std::string name;
    int n_in = 0, n_out = 0;
    std::vector<Example> examples;
};

// Every Eden idea can be switched off on its own.
struct Ideas {
    bool budding = true, mutation = true, ram = true, ltm = true, sleep = true, dormant = true,
         regression = true, shortcuts = true, cleanup = true, nodenites = true, base_chem = true,
         memnites = true, observer = true, myelin = true;
    static const std::vector<std::string>& names();
    bool* get(const std::string& name);
    bool any() const;
    static Ideas none();
};

struct RaceConfig {
    std::string task = "lights";   // lights | recite | math | colors | letters | custom
    std::string solo = "both";     // both | eden | std
    std::string mode = "teacher";  // teacher: told the right answer | reward: only told right or wrong
    uint32_t seed = 1;
    double lr = 0.01;
    double std_lr = 0;             // the standard AI's own learning rate; 0 = same as lr
    int cap = 29;                  // thinking + memory neurons per brain (eyes and answers are extra)
    int eden_cap = 0;              // independent cap for Eden; 0 = use cap
    int std_cap = 0;               // independent cap for Standard AI; 0 = use cap
    int eden_start = 6;            // Eden's thinking neurons at birth; -1 = same as the standard AI
    std::string std_schedule = "decay";  // constant | decay (lr / sqrt(1 + t / tau))
    double std_tau = 2000;
    bool fair = true;              // standard AI gets as many extra practice steps as Eden takes
    bool control = false;          // also run Eden with every idea off
    bool batch = false;            // stop scoring a brain once it has finished
    int max_lessons = 0;           // 0 = default for the mode
    int hold = 5;                  // checks in a row at full score to finish
    int eval_every = 10;
    double pass = 0.95;
    Ideas ideas;
    std::vector<std::pair<std::string, double>> params;  // overrides for Eden's tunable settings
    std::shared_ptr<Dataset> dataset;
    static RaceConfig from_json(const JVal& j);
    void to_json(JW& w) const;
};

struct Score {
    std::vector<double> per;  // accuracy per class, NaN where the test set has none
    int reach = -1;           // counting tasks: highest number it counts to without a miss
    bool solved = false;
    double accuracy = 0;
};

class Task {
public:
    virtual ~Task() = default;
    std::string name;
    int n_in = 10, n_out = 11;
    bool counting = true;
    std::vector<std::string> labels;
    std::vector<Example> test;
    virtual Example sample(Rng& r) const = 0;
    virtual std::string describe() const = 0;
};
std::unique_ptr<Task> make_task(const RaceConfig& c);
Example lights_example(int mask);
Example recite_example(int n);

class Brain {
public:
    virtual ~Brain() = default;
    // forward pass for a lesson; explore = sample the answer instead of taking the best
    virtual int act(const Example& ex, bool explore) = 0;
    // y_known is the right answer in teacher mode and -1 in reward mode
    virtual void feedback(const Example& ex, int answer, double reward, int y_known) = 0;
    virtual int answer(const Example& ex) = 0;  // greedy answer, no learning
    virtual void practice(int n) = 0;
    virtual int neurons() const = 0;
    virtual void view_json(JW& w, const Example& ex) = 0;
    long lessons = 0, updates = 0;
    int last_answer = -1;
    bool last_correct = false;
};

class StandardBrain : public Brain {
public:
    StandardBrain(uint32_t seed, int n_in, int n_out, int hidden, double lr, const std::string& schedule, double tau);
    int act(const Example& ex, bool explore) override;
    void feedback(const Example& ex, int answer, double reward, int y_known) override;
    int answer(const Example& ex) override;
    void practice(int n) override;
    int neurons() const override { return n_in + n_out + H; }
    void view_json(JW& w, const Example& ex) override;
    double current_lr() const;

    int n_in, n_out, H;
    std::vector<double> W1, b1, W2, b2, h, z, p;

private:
    void forward(const std::vector<double>& x);
    void train(const std::vector<double>& x, const std::vector<double>& dz);
    Rng r;
    double lr;
    std::string schedule;
    double tau;
    long t = 0;
    double baseline = 0;
    std::vector<double> mW1, vW1, mb1, vb1, mW2, vW2, mb2, vb2;
    std::vector<Example> facts;  // known right answers, for practice
};

Score score_brain(Brain& b, const Task& task, double pass);

class EdenBrain;

struct Finish { long lesson = -1, updates = 0; double seconds = 0; };

class Race {
public:
    explicit Race(const RaceConfig& c);
    ~Race();
    void step();
    void teach(const std::vector<Example>& lessons);  // lessons chosen by the caller (API)
    void set_task(const RaceConfig& c);                // new task, same brains
    void set_idea(const std::string& name, bool on);   // applies to the running Eden
    bool done() const;
    std::string state_json(const std::string& detail);
    RaceConfig cfg;
    std::unique_ptr<Task> task;
    std::unique_ptr<EdenBrain> eden, ctrl;
    std::unique_ptr<StandardBrain> std_ai;
    long lesson = 0;
    Example ex;
    struct Side {
        Brain* brain = nullptr;
        std::string name;
        Score score;
        Finish first, result;
        int streak = 0, best = -1;
        long checks_after_first = 0, solved_after_first = 0;  // stability: does it keep full marks?
        double seconds = 0;        // computer time this brain has used
        std::vector<char> recent;  // last 100 lessons right / wrong
    };
    std::vector<Side> sides;
    Side* side(const std::string& name);
    int max_lessons() const;

private:
    void run_lesson(const Example& e);
    void evaluate();
    Rng data;
};

struct BatchRow {
    uint32_t seed;
    std::vector<std::pair<std::string, Finish>> result, first;
};
std::vector<BatchRow> run_batch(const RaceConfig& base, const std::vector<uint32_t>& seeds, int threads);
std::string batch_json(const RaceConfig& base, const std::vector<BatchRow>& rows);

}  // namespace nb
