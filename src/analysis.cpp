#include "analysis.hpp"

#include <algorithm>
#include <cmath>
#include <future>
#include <numeric>

namespace gi {
namespace {

using Adjacency = std::vector<std::vector<std::pair<std::size_t, double>>>;

Adjacency neighbours(const Graph& graph) {
    Adjacency result(graph.size());
    for (const Edge& e : graph.edges) {
        result[e.u].push_back({e.v, e.weight});
        result[e.v].push_back({e.u, e.weight});
    }
    return result;
}

/// Labels components and tests for a proper two-colouring in one sweep.
void explore(const Adjacency& adj, Analysis& out) {
    const std::size_t n = adj.size();
    out.component.assign(n, -1);
    out.bipartite = true;
    std::vector<int> colour(n, 0);
    std::vector<std::size_t> queue;
    for (std::size_t start = 0; start < n; ++start) {
        if (out.component[start] >= 0) continue;
        const int id = static_cast<int>(out.components++);
        out.component[start] = id;
        queue.assign(1, start);
        for (std::size_t head = 0; head < queue.size(); ++head) {
            const std::size_t u = queue[head];
            for (const auto& [v, w] : adj[u]) {
                if (out.component[v] < 0) {
                    out.component[v] = id;
                    colour[v] = 1 - colour[u];
                    queue.push_back(v);
                } else if (colour[v] == colour[u]) {
                    out.bipartite = false;
                }
            }
        }
    }
}

std::size_t hop_diameter(const Adjacency& adj) {
    std::size_t widest = 0;
    std::vector<std::size_t> distance;
    std::vector<std::size_t> queue;
    for (std::size_t start = 0; start < adj.size(); ++start) {
        distance.assign(adj.size(), SIZE_MAX);
        distance[start] = 0;
        queue.assign(1, start);
        for (std::size_t head = 0; head < queue.size(); ++head) {
            for (const auto& [v, w] : adj[queue[head]]) {
                if (distance[v] != SIZE_MAX) continue;
                distance[v] = distance[queue[head]] + 1;
                queue.push_back(v);
            }
        }
        widest = std::max(widest, distance[queue.back()]);
    }
    return widest;
}

double scale_of(const EigenSystem& s) {
    if (s.values.empty()) return 1.0;
    return std::max({std::abs(s.values.front()), std::abs(s.values.back()), 1e-300});
}

/// Replaces rounding noise around zero with an exact zero.
void clean(EigenSystem& s) {
    const double tiny = 1e-12 * scale_of(s) * static_cast<double>(s.values.size());
    for (double& x : s.values) {
        if (std::abs(x) < tiny) x = 0.0;
    }
}

/// Best cut among the n-1 prefixes of the nodes ordered by D^-1/2 v2. This is
/// the constructive half of Cheeger's inequality.
Cut sweep_cut(const Graph& graph, const Adjacency& adj, const Analysis& a) {
    const std::size_t n = graph.size();
    const double* v = a.normalized.vectors.row(1);
    std::vector<double> key(n);
    for (std::size_t i = 0; i < n; ++i) key[i] = v[i] / std::sqrt(a.degree[i]);
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t x, std::size_t y) { return key[x] < key[y]; });

    const double total = std::accumulate(a.degree.begin(), a.degree.end(), 0.0);
    std::vector<char> inside(n, 0);
    double volume = 0.0;
    double crossing = 0.0;
    double best = INFINITY;
    std::size_t best_prefix = 1;
    for (std::size_t k = 0; k + 1 < n; ++k) {
        const std::size_t u = order[k];
        for (const auto& [w, weight] : adj[u]) crossing += inside[w] ? -weight : weight;
        inside[u] = 1;
        volume += a.degree[u];
        const double phi = crossing / std::min(volume, total - volume);
        if (phi < best - 1e-12) {
            best = phi;
            best_prefix = k + 1;
        }
    }

    Cut cut{std::vector<int>(n, 1), 0.0, 0.0, 0};
    for (std::size_t k = 0; k < best_prefix; ++k) cut.side[order[k]] = 0;
    // Recomputed from scratch so the reported value carries no running error.
    double side_volume[2] = {0.0, 0.0};
    for (std::size_t i = 0; i < n; ++i) side_volume[cut.side[i]] += a.degree[i];
    for (const Edge& e : graph.edges) {
        if (cut.side[e.u] == cut.side[e.v]) continue;
        cut.cut_weight += e.weight;
        ++cut.cut_edges;
    }
    cut.conductance = cut.cut_weight / std::min(side_volume[0], side_volume[1]);
    return cut;
}

/// Eigengap heuristic: k groups when the largest jump among the smallest
/// normalized Laplacian eigenvalues follows the k-th one.
std::size_t eigengap_clusters(const std::vector<double>& values) {
    const std::size_t limit = std::min<std::size_t>(10, values.size() / 2);
    std::size_t best = 1;
    double widest = -1.0;
    for (std::size_t k = 1; k <= limit; ++k) {
        const double gap = values[k] - values[k - 1];
        if (gap > widest + 1e-9) {
            widest = gap;
            best = k;
        }
    }
    return best;
}

}  // namespace

Matrix adjacency_matrix(const Graph& graph) {
    Matrix m(graph.size());
    for (const Edge& e : graph.edges) m(e.u, e.v) = m(e.v, e.u) = e.weight;
    return m;
}

Matrix laplacian_matrix(const Graph& graph) {
    Matrix m(graph.size());
    for (const Edge& e : graph.edges) {
        m(e.u, e.v) = m(e.v, e.u) = -e.weight;
        m(e.u, e.u) += e.weight;
        m(e.v, e.v) += e.weight;
    }
    return m;
}

Matrix normalized_laplacian_matrix(const Graph& graph) {
    Matrix m(graph.size());
    std::vector<double> degree(graph.size(), 0.0);
    for (const Edge& e : graph.edges) {
        degree[e.u] += e.weight;
        degree[e.v] += e.weight;
    }
    for (const Edge& e : graph.edges) {
        m(e.u, e.v) = m(e.v, e.u) = -e.weight / std::sqrt(degree[e.u] * degree[e.v]);
    }
    for (std::size_t i = 0; i < graph.size(); ++i) m(i, i) = degree[i] > 0 ? 1.0 : 0.0;
    return m;
}

Analysis analyze(const Graph& graph) {
    const std::size_t n = graph.size();
    Analysis out;
    if (n == 0) return out;
    const double count = static_cast<double>(n);

    struct Solved {
        EigenSystem system;
        double residual;
    };
    auto solve = [](const Matrix& m) {
        Solved s{eigen_symmetric(m), 0.0};
        s.residual = max_residual(m, s.system) / scale_of(s.system);
        clean(s.system);
        return s;
    };
    auto laplacian = std::async(std::launch::async, [&] { return solve(laplacian_matrix(graph)); });
    auto normalized =
        std::async(std::launch::async, [&] { return solve(normalized_laplacian_matrix(graph)); });
    Solved adjacency = solve(adjacency_matrix(graph));
    Solved lap = laplacian.get();
    Solved norm = normalized.get();
    if (!graph.edges.empty()) {
        out.residual = std::max({adjacency.residual, lap.residual, norm.residual});
    }
    out.laplacian = std::move(lap.system);
    out.normalized = std::move(norm.system);
    out.adjacency = std::move(adjacency.system);

    const Adjacency adj = neighbours(graph);
    out.degree.assign(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        for (const auto& [v, w] : adj[i]) out.degree[i] += w;
    }
    explore(adj, out);
    if (out.components < n &&
        (out.laplacian.values[out.components] <= 0 || out.normalized.values[out.components] <= 0)) {
        throw AnalysisError("The edge weights differ too much in size to analyse this graph accurately.");
    }
    // The multiplicity of zero is exactly the number of components, so those
    // eigenvalues are known without rounding.
    for (std::size_t i = 0; i < out.components; ++i) {
        out.laplacian.values[i] = 0.0;
        out.normalized.values[i] = 0.0;
    }

    const auto& lambda = out.laplacian.values;
    const auto& nu = out.normalized.values;
    const auto& mu = out.adjacency.values;
    const bool connected = out.components == 1;
    const auto [low, high] = std::minmax_element(out.degree.begin(), out.degree.end());
    if (*high - *low <= 1e-12 * std::max(1.0, *high)) out.regular_degree = *high;

    out.spectral_radius = mu.back();
    double cubes = 0.0;
    double estrada = 0.0;
    for (double x : mu) {
        out.energy += std::abs(x);
        cubes += x * x * x;
        estrada += std::exp(x - mu.back());  // factored to avoid overflow
    }
    out.log10_estrada = mu.back() / std::log(10.0) + std::log10(estrada);
    if (!graph.weighted) out.triangles = std::max(0.0, std::round(cubes / 6.0));
    out.distinct_adjacency = 1;
    for (std::size_t i = 1; i < n; ++i) {
        if (mu[i] - mu[i - 1] > 1e-8 * std::max(1.0, scale_of(out.adjacency))) ++out.distinct_adjacency;
    }

    if (n < 2) return out;
    out.algebraic_connectivity = lambda[1];
    out.adjacency_gap = mu[n - 1] - mu[n - 2];

    if (!connected) {
        if (!graph.edges.empty()) out.suggested_clusters = out.components;
        return out;
    }

    out.diameter = hop_diameter(adj);
    double log_product = 0.0;
    double inverse_sum = 0.0;
    for (std::size_t i = 1; i < n; ++i) {
        log_product += std::log10(lambda[i]);
        inverse_sum += 1.0 / lambda[i];
    }
    out.log10_spanning_trees = log_product - std::log10(count);
    if (std::abs(*out.log10_spanning_trees) < 1e-12) out.log10_spanning_trees = 0.0;
    out.kirchhoff_index = count * inverse_sum;
    out.relaxation_time = 2.0 / nu[1];
    out.cheeger_lower = nu[1] / 2.0;
    out.cheeger_upper = std::sqrt(2.0 * nu[1]);
    out.cut = sweep_cut(graph, adj, out);
    if (n >= 4) out.suggested_clusters = eigengap_clusters(nu);

    const double* top = out.adjacency.vectors.row(n - 1);
    const double peak = *std::max_element(top, top + n);
    out.centrality.resize(n);
    for (std::size_t i = 0; i < n; ++i) out.centrality[i] = std::max(0.0, top[i] / peak);

    if (!graph.weighted && out.regular_degree && *out.regular_degree >= 2) {
        const double d = *out.regular_degree;
        double nontrivial = 0.0;
        for (double x : mu) {
            if (std::abs(std::abs(x) - d) > 1e-8 * d) nontrivial = std::max(nontrivial, std::abs(x));
        }
        out.ramanujan = nontrivial <= 2.0 * std::sqrt(d - 1.0) + 1e-9;
    }
    return out;
}

}  // namespace gi
