#include "graph.hpp"

#include <charconv>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace gi {
namespace {

bool is_separator(char c) {
    return c == ' ' || c == '\t' || c == ',' || c == ';' || c == '\r';
}

std::vector<std::string_view> split(std::string_view line) {
    std::vector<std::string_view> tokens;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && is_separator(line[i])) ++i;
        const std::size_t start = i;
        while (i < line.size() && !is_separator(line[i])) ++i;
        if (i > start) tokens.push_back(line.substr(start, i - start));
    }
    return tokens;
}

[[noreturn]] void fail(std::size_t line, const std::string& message) {
    throw ParseError("Line " + std::to_string(line) + ": " + message);
}

}  // namespace

ParseResult parse_edge_list(std::string_view text, std::size_t max_nodes) {
    constexpr std::size_t max_label = 64;
    ParseResult result;
    Graph& graph = result.graph;
    std::unordered_map<std::string, std::size_t> index;
    std::unordered_set<unsigned long long> seen;
    std::size_t self_loops = 0;
    std::size_t duplicates = 0;

    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);

    std::size_t line_number = 0;
    auto node = [&](std::string_view name) {
        if (name.size() > max_label) fail(line_number, "node name is longer than 64 characters");
        const auto [it, inserted] = index.try_emplace(std::string(name), graph.labels.size());
        if (inserted) {
            if (graph.labels.size() == max_nodes) {
                fail(line_number, "too many nodes (the limit is " + std::to_string(max_nodes) + ")");
            }
            graph.labels.emplace_back(name);
        }
        return it->second;
    };

    while (!text.empty()) {
        ++line_number;
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        line = line.substr(0, line.find_first_of("#%"));

        const auto tokens = split(line);
        if (tokens.empty()) continue;
        if (tokens.size() > 3) fail(line_number, "expected \"a b\" or \"a b weight\"");

        const std::size_t u = node(tokens[0]);
        if (tokens.size() == 1) continue;
        const std::size_t v = node(tokens[1]);

        double weight = 1.0;
        if (tokens.size() == 3) {
            const char* first = tokens[2].data();
            const char* last = first + tokens[2].size();
            const auto [ptr, ec] = std::from_chars(first, last, weight);
            if (ec != std::errc{} || ptr != last) {
                fail(line_number, "weight \"" + std::string(tokens[2]) + "\" is not a number");
            }
            // The bounds keep degree sums and their squares well inside double range.
            if (!std::isfinite(weight) || weight < 1e-9 || weight > 1e9) {
                fail(line_number, "weight must be between 1e-9 and 1e9");
            }
        }
        if (u == v) {
            ++self_loops;
            continue;
        }
        const unsigned long long lo = u < v ? u : v;
        const unsigned long long hi = u < v ? v : u;
        if (!seen.insert(lo << 32 | hi).second) {
            ++duplicates;
            continue;
        }
        graph.weighted |= weight != 1.0;
        graph.edges.push_back({u, v, weight});
    }

    if (self_loops) {
        result.warnings.push_back("Ignored " + std::to_string(self_loops) + " self-loop" +
                                  (self_loops == 1 ? "" : "s") + ".");
    }
    if (duplicates) {
        result.warnings.push_back("Ignored " + std::to_string(duplicates) + " repeated edge" +
                                  (duplicates == 1 ? "" : "s") + "; the first weight was kept.");
    }
    return result;
}

}  // namespace gi
