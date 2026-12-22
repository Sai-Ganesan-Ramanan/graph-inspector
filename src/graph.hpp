#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace gi {

struct Edge {
    std::size_t u;
    std::size_t v;
    double weight;
};

/// Undirected graph with positive edge weights, no self-loops and no parallel edges.
struct Graph {
    std::vector<std::string> labels;
    std::vector<Edge> edges;
    bool weighted = false;  ///< true when any edge weight differs from 1

    std::size_t size() const { return labels.size(); }
};

struct ParseResult {
    Graph graph;
    std::vector<std::string> warnings;
};

struct ParseError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Reads an edge list: one `a b [weight]` per line, separated by spaces, tabs,
/// commas or semicolons. A line with a single name declares an isolated node.
/// `#` and `%` start comments. Throws ParseError with a line number on bad input.
ParseResult parse_edge_list(std::string_view text, std::size_t max_nodes);

}  // namespace gi
