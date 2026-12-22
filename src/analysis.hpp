#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "eigen.hpp"
#include "graph.hpp"

namespace gi {

struct Cut {
    std::vector<int> side;  ///< 0 or 1 per node
    double conductance;     ///< cut weight / smaller side's volume
    double cut_weight;
    std::size_t cut_edges;
};

/// Everything the inspector reports. Optional fields are empty when the
/// quantity is undefined for the graph (for example, disconnected or edgeless).
struct Analysis {
    EigenSystem laplacian;   ///< L = D - A
    EigenSystem normalized;  ///< I - D^-1/2 A D^-1/2 (zero rows for isolated nodes)
    EigenSystem adjacency;   ///< A
    double residual = 0.0;   ///< worst eigenpair error, relative to each matrix's norm

    std::vector<double> degree;
    std::vector<int> component;
    std::size_t components = 0;
    bool bipartite = false;
    std::optional<double> regular_degree;
    std::optional<std::size_t> diameter;  ///< in hops

    std::optional<double> algebraic_connectivity;
    double spectral_radius = 0.0;
    std::optional<double> adjacency_gap;
    double energy = 0.0;
    double log10_estrada = 0.0;
    std::optional<double> triangles;             ///< unweighted graphs only
    std::optional<double> log10_spanning_trees;  ///< connected graphs only
    std::optional<double> kirchhoff_index;
    std::optional<double> relaxation_time;  ///< lazy random walk, in steps
    std::optional<double> cheeger_lower;
    std::optional<double> cheeger_upper;
    std::optional<Cut> cut;
    std::optional<std::size_t> suggested_clusters;
    std::optional<bool> ramanujan;  ///< unweighted, connected, regular graphs only
    std::vector<double> centrality;  ///< eigenvector centrality, peak 1; empty if disconnected
    std::size_t distinct_adjacency = 0;
};

Matrix adjacency_matrix(const Graph& graph);
Matrix laplacian_matrix(const Graph& graph);
Matrix normalized_laplacian_matrix(const Graph& graph);

/// The graph's weights span more orders of magnitude than doubles can resolve.
struct AnalysisError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Throws AnalysisError rather than report eigenvalues lost to rounding.
Analysis analyze(const Graph& graph);

std::string to_json(const ParseResult& input, const Analysis& analysis);
std::string error_json(const std::string& message);

}  // namespace gi
