// Each suite runs as its own CTest case: `tests <suite>`, or `tests` for all.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <numbers>
#include <string>

#include "analysis.hpp"
#include "examples.hpp"

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    ++failures;
    std::cerr << "FAILED: " << what << '\n';
}

void near(double actual, double expected, const std::string& what, double tolerance = 1e-9) {
    if (std::abs(actual - expected) <= tolerance * std::max(1.0, std::abs(expected))) return;
    ++failures;
    std::cerr << "FAILED: " << what << ": got " << actual << ", expected " << expected << '\n';
}

void near(const std::vector<double>& actual, std::vector<double> expected, const std::string& what) {
    std::sort(expected.begin(), expected.end());
    check(actual.size() == expected.size(), what + ": size");
    for (std::size_t i = 0; i < std::min(actual.size(), expected.size()); ++i) {
        near(actual[i], expected[i], what + " [" + std::to_string(i) + "]");
    }
}

gi::Graph parse(const std::string& text) { return gi::parse_edge_list(text, 1000).graph; }
gi::Graph example(const char* id) { return parse(*gi::example_edges(id)); }

struct Random {
    std::uint64_t state;
    double unit() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(state >> 11) * 0x1.0p-53;
    }
};

gi::Graph random_graph(int n, double density, bool weighted, std::uint64_t seed) {
    Random random{seed};
    gi::Graph g;
    for (int i = 0; i < n; ++i) g.labels.push_back(std::to_string(i));
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            if (random.unit() < density) {
                g.edges.push_back({std::size_t(i), std::size_t(j), weighted ? 0.1 + 5 * random.unit() : 1.0});
            }
        }
    }
    g.weighted = weighted;
    return g;
}

gi::Graph complete(int n) { return random_graph(n, 2.0, false, 1); }

gi::Graph path(int n) {
    gi::Graph g;
    for (int i = 0; i < n; ++i) g.labels.push_back(std::to_string(i));
    for (int i = 0; i + 1 < n; ++i) g.edges.push_back({std::size_t(i), std::size_t(i + 1), 1.0});
    return g;
}

void rejects(const std::string& text, const std::string& expected) {
    try {
        gi::parse_edge_list(text, 4);
        check(false, "should reject: " + text);
    } catch (const gi::ParseError& e) {
        check(std::string(e.what()).find(expected) != std::string::npos, std::string("message: ") + e.what());
    }
}

void parser() {
    const auto r = gi::parse_edge_list("\xEF\xBB\xBF# note\r\na b\r\nb,c,2.5\n\nd % alone\nb\ta 9\nc c\nc;d", 10);
    check(r.graph.labels == std::vector<std::string>{"a", "b", "c", "d"}, "labels in order of appearance");
    check(r.graph.edges.size() == 3, "edge count");
    check(r.graph.edges[0].weight == 1.0 && r.graph.edges[1].weight == 2.5, "weights");
    check(r.graph.weighted, "weighted flag");
    check(r.warnings.size() == 2, "warns about the self-loop and the repeat");
    rejects("a b\na b c d", "Line 2");
    rejects("a b x", "not a number");
    rejects("a b 1x", "not a number");
    rejects("a b -1", "weight must be");
    rejects("a b 0", "weight must be");
    rejects("a b inf", "weight must be");
    rejects("a b nan", "weight must be");
    rejects("a b\nc d\ne f", "too many nodes");
    rejects(std::string(65, 'x'), "longer than");
}

/// Checks A v = lambda v, orthonormality and ordering directly.
void verify(const gi::Matrix& m, const std::string& what) {
    const auto s = gi::eigen_symmetric(m);
    const std::size_t n = m.size();
    check(std::is_sorted(s.values.begin(), s.values.end()), what + ": sorted");
    double norm = 1e-300;
    for (double x : s.values) norm = std::max(norm, std::abs(x));
    check(gi::max_residual(m, s) <= 1e-12 * norm, what + ": residual");
    double worst = 0;
    for (std::size_t a = 0; a < n; ++a) {
        for (std::size_t b = a; b < n; ++b) {
            double dot = 0;
            for (std::size_t i = 0; i < n; ++i) dot += s.vectors(a, i) * s.vectors(b, i);
            worst = std::max(worst, std::abs(dot - (a == b)));
        }
    }
    check(worst < 1e-12, what + ": orthonormal");
}

void eigen() {
    for (std::size_t n : {1u, 2u, 3u, 4u, 17u, 60u, 200u}) {
        for (double scale : {1.0, 1e-8, 1e8}) {
            Random random{n * 31 + 7};
            gi::Matrix m(n);
            for (std::size_t i = 0; i < n; ++i) {
                for (std::size_t j = 0; j <= i; ++j) m(i, j) = m(j, i) = scale * (random.unit() * 2 - 1);
            }
            verify(m, "random " + std::to_string(n));
        }
    }
    verify(gi::Matrix(5), "zero matrix");
    gi::Matrix diagonal(4);
    for (std::size_t i = 0; i < 4; ++i) diagonal(i, i) = 3.0 - double(i);
    verify(diagonal, "diagonal");
    gi::Matrix graded(6);  // entries spanning many magnitudes
    for (std::size_t i = 0; i < 6; ++i) {
        for (std::size_t j = 0; j < 6; ++j) graded(i, j) = std::pow(10.0, -double(i + j));
    }
    verify(graded, "graded");
    // Highly repeated eigenvalues are the hard case for orthogonality.
    for (const auto& e : gi::examples()) {
        const auto g = parse(e.edges());
        verify(gi::adjacency_matrix(g), std::string(e.id) + " adjacency");
        verify(gi::laplacian_matrix(g), std::string(e.id) + " Laplacian");
        verify(gi::normalized_laplacian_matrix(g), std::string(e.id) + " normalized");
    }
}

void known_spectra() {
    const double pi = std::numbers::pi;
    {
        const auto a = gi::analyze(complete(7));
        near(a.laplacian.values, {0, 7, 7, 7, 7, 7, 7}, "K7 Laplacian");
        near(a.adjacency.values, {-1, -1, -1, -1, -1, -1, 6}, "K7 adjacency");
        near(std::pow(10, *a.log10_spanning_trees), 16807, "K7 spanning trees (Cayley: 7^5)");
        near(*a.triangles, 35, "K7 triangles");
        near(*a.kirchhoff_index, 6, "K7 Kirchhoff index");
        check(*a.diameter == 1, "K7 diameter");
    }
    {
        const auto a = gi::analyze(path(12));
        std::vector<double> expected;
        for (int k = 0; k < 12; ++k) expected.push_back(2 - 2 * std::cos(pi * k / 12));
        near(a.laplacian.values, expected, "P12 Laplacian");
        near(*a.kirchhoff_index, 12 * (144 - 1) / 6.0, "P12 Kirchhoff index is its Wiener index");
        near(*a.log10_spanning_trees, 0, "a path has one spanning tree");
        check(*a.diameter == 11 && a.bipartite, "P12 structure");
    }
    {
        const auto a = gi::analyze(example("cycle"));
        std::vector<double> expected;
        for (int k = 0; k < 24; ++k) expected.push_back(2 * std::cos(2 * pi * k / 24));
        near(a.adjacency.values, expected, "C24 adjacency");
        near(std::pow(10, *a.log10_spanning_trees), 24, "C24 spanning trees");
        near(a.cut->conductance, 2.0 / 24, "C24 is halved by two edges");
    }
    {
        const auto a = gi::analyze(example("petersen"));
        near(a.adjacency.values, {-2, -2, -2, -2, 1, 1, 1, 1, 1, 3}, "Petersen adjacency");
        near(std::pow(10, *a.log10_spanning_trees), 2000, "Petersen spanning trees");
        near(a.energy, 16, "Petersen energy");
        check(a.ramanujan == true && !a.bipartite && *a.diameter == 2, "Petersen structure");
        check(a.distinct_adjacency == 3, "Petersen has three distinct eigenvalues");
    }
    {
        const auto a = gi::analyze(example("hypercube"));
        const int binomial[] = {1, 5, 10, 10, 5, 1};
        std::vector<double> expected;
        for (int k = 0; k < 6; ++k) expected.insert(expected.end(), binomial[k], 2.0 * k);
        near(a.laplacian.values, expected, "Q5 Laplacian");
        near(a.normalized.values.back(), 2, "a bipartite graph reaches 2");
        check(a.bipartite && *a.diameter == 5, "Q5 structure");
    }
    {
        const auto g = example("karate");
        const auto a = gi::analyze(g);
        check(g.size() == 34 && g.edges.size() == 78, "karate club size");
        near(*a.triangles, 45, "karate club triangles");
        near(*a.algebraic_connectivity, 0.46852, "karate club algebraic connectivity", 1e-5);
        near(a.spectral_radius, 6.72570, "karate club spectral radius", 1e-5);
        check(*a.diameter == 5, "karate club diameter");
    }
}

void invariants() {
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        const bool weighted = seed % 2 == 0;
        const auto g = random_graph(5 + int(seed), 0.05 + 0.02 * double(seed % 10), weighted, seed);
        const auto a = gi::analyze(g);
        const std::string name = "seed " + std::to_string(seed);
        double weight = 0, squares = 0, lap = 0, adj = 0, adj2 = 0;
        for (const auto& e : g.edges) {
            weight += e.weight;
            squares += e.weight * e.weight;
        }
        for (double x : a.laplacian.values) lap += x;
        for (double x : a.adjacency.values) {
            adj += x;
            adj2 += x * x;
        }
        near(lap, 2 * weight, name + ": trace of L");
        near(adj, 0, name + ": trace of A");
        near(adj2, 2 * squares, name + ": trace of A^2");
        std::size_t zeros = 0;
        for (double x : a.laplacian.values) zeros += x < 1e-9;
        check(zeros == a.components, name + ": zero eigenvalues count components");
        check(a.normalized.values.back() <= 2 + 1e-12, name + ": normalized spectrum stays within 2");
        if (!weighted) {
            const auto m = gi::adjacency_matrix(g);
            double triangles = 0;
            for (std::size_t i = 0; i < g.size(); ++i)
                for (std::size_t j = i + 1; j < g.size(); ++j)
                    for (std::size_t k = j + 1; k < g.size(); ++k) triangles += m(i, j) * m(j, k) * m(i, k);
            near(*a.triangles, triangles, name + ": triangles by enumeration");
        }
        if (a.diameter) check(*a.diameter < a.distinct_adjacency, name + ": diameter bound");
    }
}

/// Compares the sweep cut and Cheeger bounds with the true optimum over all subsets.
void cuts() {
    int tested = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        const auto g = random_graph(4 + int(seed % 9), 0.45, seed % 3 == 0, seed * 977);
        const auto a = gi::analyze(g);
        if (a.components != 1) continue;
        ++tested;
        const std::size_t n = g.size();
        double total = 0;
        for (double d : a.degree) total += d;
        double best = INFINITY;
        for (unsigned mask = 1; mask + 1 < 1u << n; ++mask) {
            double volume = 0, crossing = 0;
            for (std::size_t i = 0; i < n; ++i) volume += mask >> i & 1 ? a.degree[i] : 0;
            for (const auto& e : g.edges) crossing += (mask >> e.u & 1) != (mask >> e.v & 1) ? e.weight : 0;
            best = std::min(best, crossing / std::min(volume, total - volume));
        }
        const std::string name = "seed " + std::to_string(seed);
        check(*a.cheeger_lower <= best + 1e-9, name + ": lower Cheeger bound");
        check(best <= a.cut->conductance + 1e-9, name + ": sweep cut cannot beat the optimum");
        check(a.cut->conductance <= *a.cheeger_upper + 1e-9, name + ": sweep cut meets the upper bound");
        const auto ones = std::count(a.cut->side.begin(), a.cut->side.end(), 1);
        check(ones > 0 && ones < std::ptrdiff_t(n), name + ": both sides are non-empty");
    }
    check(tested >= 30, "enough connected graphs were tested");
    const auto barbell = gi::analyze(example("barbell"));
    check(barbell.cut->cut_edges == 1, "the barbell is cut at one edge");
    check(*barbell.suggested_clusters == 3, "the barbell is two cliques and the path between them");
    check(*gi::analyze(example("communities")).suggested_clusters == 3, "three planted communities are found");
}

void edge_cases() {
    const auto empty = gi::analyze(parse(""));
    check(empty.components == 0 && !empty.algebraic_connectivity, "empty graph");
    const auto one = gi::analyze(parse("a"));
    check(one.components == 1 && !one.cut && !one.algebraic_connectivity, "single node");
    const auto isolated = gi::analyze(parse("a\nb\nc"));
    check(isolated.components == 3 && *isolated.algebraic_connectivity == 0 && !isolated.kirchhoff_index,
          "edgeless graph");
    const auto pair = gi::analyze(parse("a b"));
    near(pair.laplacian.values, {0, 2}, "single edge");
    near(pair.cut->conductance, 1, "single edge conductance");
    const auto split = gi::analyze(parse("a b\nb c\nc a\nd e\ne f\nf d\ng"));
    check(split.components == 3 && !split.cut && !split.diameter && split.centrality.empty(), "disconnected graph");
    near(*split.triangles, 2, "triangles across components");
    // Resistances in series: 1/w1 + 1/w2 + (1/w1 + 1/w2).
    const auto uneven = gi::analyze(parse("a b 0.001\nb c 1000"));
    near(*uneven.kirchhoff_index, 2 * (1000 + 0.001), "uneven weights: Kirchhoff index", 1e-6);
    const auto heavy = gi::analyze(parse("a b 1e9\nb c 1e9"));
    check(std::isfinite(heavy.log10_estrada), "the Estrada index does not overflow");
    try {
        gi::analyze(parse("a b 1e-9\nb c 1e9"));
        check(false, "weights beyond double precision are refused");
    } catch (const gi::AnalysisError&) {
    }
}

void json() {
    const auto input = gi::parse_edge_list("\"q\\ b", 10);
    const auto text = gi::to_json(input, gi::analyze(input.graph));
    check(text.starts_with(R"({"nodes":["\"q\\","b"],"edges":[[0,1,1]],)"), "escaping: " + text.substr(0, 60));
    check(text.find("nan") == std::string::npos && text.find("inf") == std::string::npos, "only valid numbers");
    check(gi::error_json("a\nb") == R"({"error":"a\u000ab"})", "control characters");
}

}  // namespace

int main(int argc, char** argv) {
    const std::map<std::string, std::function<void()>> suites = {
        {"parser", parser}, {"eigen", eigen}, {"known_spectra", known_spectra}, {"invariants", invariants},
        {"cuts", cuts}, {"edge_cases", edge_cases}, {"json", json},
    };
    for (const auto& [name, run] : suites) {
        if (argc > 1 && name != argv[1]) continue;
        const int before = failures;
        run();
        std::cout << name << (failures == before ? ": ok\n" : ": FAILED\n");
    }
    if (argc > 1 && !suites.contains(argv[1])) {
        std::cerr << "unknown suite\n";
        return 2;
    }
    return failures ? 1 : 0;
}
