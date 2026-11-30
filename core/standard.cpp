// The normal AI: a fixed, fully connected network trained by backprop with Adam.
#include "nodebud.hpp"

namespace nb {

StandardBrain::StandardBrain(uint32_t seed, int n_in_, int n_out_, int hidden, double lr_, const std::string& schedule_, double tau_)
    : n_in(n_in_), n_out(n_out_), H(hidden), r(seed), lr(lr_), schedule(schedule_), tau(tau_) {
    W1.resize(size_t(H) * n_in);
    for (double& w : W1) w = r.gauss() / std::sqrt(double(n_in));
    b1.assign(H, 0);
    W2.resize(size_t(n_out) * H);
    for (double& w : W2) w = r.gauss() / std::sqrt(double(H));
    b2.assign(n_out, 0);
    for (auto* v : {&mW1, &vW1}) v->assign(W1.size(), 0);
    for (auto* v : {&mb1, &vb1}) v->assign(H, 0);
    for (auto* v : {&mW2, &vW2}) v->assign(W2.size(), 0);
    for (auto* v : {&mb2, &vb2}) v->assign(n_out, 0);
    h.assign(H, 0);
    z.assign(n_out, 0);
    p.assign(n_out, 0);
}

double StandardBrain::current_lr() const {
    return schedule == "decay" ? lr / std::sqrt(1.0 + double(t) / tau) : lr;
}

void StandardBrain::forward(const std::vector<double>& x) {
    for (int j = 0; j < H; j++) {
        double s = b1[j];
        const double* w = &W1[size_t(j) * n_in];
        for (int i = 0; i < n_in; i++) s += w[i] * x[i];
        h[j] = std::tanh(s);
    }
    for (int k = 0; k < n_out; k++) {
        double s = b2[k];
        const double* w = &W2[size_t(k) * H];
        for (int j = 0; j < H; j++) s += w[j] * h[j];
        z[k] = s;
    }
    softmax(z, p);
}

static inline void adam_update(std::vector<double>& P, std::vector<double>& M, std::vector<double>& V, size_t i,
                               double g, double lr, double c1, double c2) {
    M[i] = 0.9 * M[i] + 0.1 * g;
    V[i] = 0.999 * V[i] + 0.001 * g * g;
    P[i] -= lr * (M[i] / c1) / (std::sqrt(V[i] / c2) + 1e-8);
}

// dz = gradient of the loss with respect to the output scores
void StandardBrain::train(const std::vector<double>& x, const std::vector<double>& dz) {
    forward(x);
    std::vector<double> dh(H, 0.0);
    t++;
    double c1 = 1 - std::pow(0.9, double(t)), c2 = 1 - std::pow(0.999, double(t)), a = current_lr();
    for (int k = 0; k < n_out; k++) {
        for (int j = 0; j < H; j++) {
            size_t i = size_t(k) * H + j;
            dh[j] += W2[i] * dz[k];
            adam_update(W2, mW2, vW2, i, dz[k] * h[j], a, c1, c2);
        }
        adam_update(b2, mb2, vb2, k, dz[k], a, c1, c2);
    }
    for (int j = 0; j < H; j++) {
        double d = dh[j] * (1 - h[j] * h[j]);
        for (int i = 0; i < n_in; i++) adam_update(W1, mW1, vW1, size_t(j) * n_in + i, d * x[i], a, c1, c2);
        adam_update(b1, mb1, vb1, j, d, a, c1, c2);
    }
    updates++;
}

int StandardBrain::act(const Example& ex, bool explore) {
    forward(ex.x);
    return explore ? sample(p, r) : pick(z);
}

void StandardBrain::feedback(const Example& ex, int a, double reward, int y_known) {
    lessons++;
    std::vector<double> dz(n_out);
    if (y_known >= 0) {
        // told the answer: cross-entropy
        for (int k = 0; k < n_out; k++) dz[k] = p[k] - (k == y_known ? 1 : 0);
        facts.push_back(ex);
    } else {
        // only told right or wrong: REINFORCE with a running-average baseline
        double adv = reward - baseline;
        baseline += 0.02 * (reward - baseline);
        for (int k = 0; k < n_out; k++) dz[k] = adv * (p[k] - (k == a ? 1 : 0));
        if (reward > 0) { Example f = ex; f.y = a; facts.push_back(f); }
    }
    if (facts.size() > 128) facts.erase(facts.begin());
    train(ex.x, dz);
}

int StandardBrain::answer(const Example& ex) {
    forward(ex.x);
    return pick(z);
}

void StandardBrain::practice(int n) {
    std::vector<double> dz(n_out);
    for (int i = 0; i < n && !facts.empty(); i++) {
        const Example& f = facts[r.below(int(facts.size()))];
        forward(f.x);
        for (int k = 0; k < n_out; k++) dz[k] = p[k] - (k == f.y ? 1 : 0);
        train(f.x, dz);
    }
}

void StandardBrain::view_json(JW& w, const Example& ex) {
    if (!ex.x.empty()) forward(ex.x);
    w.obj();
    w.kv("kind", "standard").kv("hidden", H).kv("lr", current_lr());
    w.key("h").arr();
    for (double v : h) w.num(v);
    w.end_arr();
    w.key("p").arr();
    for (double v : p) w.num(v);
    w.end_arr();
    w.key("W1").arr();
    for (double v : W1) w.num(std::round(v * 1000) / 1000);
    w.end_arr();
    w.key("W2").arr();
    for (double v : W2) w.num(std::round(v * 1000) / 1000);
    w.end_arr();
    w.end_obj();
}

}  // namespace nb
