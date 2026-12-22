#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#endif

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>

#include "analysis.hpp"
#include "assets.hpp"
#include "examples.hpp"
#include "server.hpp"

namespace {

constexpr std::size_t browser_limit = 500;
constexpr std::size_t cli_limit = 3000;

constexpr const char* usage = R"(Graph Inspector - spectral properties of undirected graphs

  graph-inspector [--port N] [--no-browser]   open the inspector in your browser
  graph-inspector analyze FILE [--json]       print a report (FILE may be - for stdin)
  graph-inspector example [NAME]              print an example edge list, or list them

Edge lists have one "a b" or "a b weight" per line.
)";

std::string read_all(std::istream& in) {
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void open_browser(const std::string& url) {
#ifdef _WIN32
    ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
    if (std::system(("open " + url).c_str()) != 0) return;
#else
    if (std::system(("xdg-open " + url + " >/dev/null 2>&1 &").c_str()) != 0) return;
#endif
}

gi::Response handle(const gi::Request& request, const std::string& web_dir) {
    if (request.path == "/api/analyze") {
        if (request.method != "POST") return {405, "text/plain", "Use POST"};
        try {
            const auto parsed = gi::parse_edge_list(request.body, browser_limit);
            return {.body = gi::to_json(parsed, gi::analyze(parsed.graph))};
        } catch (const gi::ParseError& e) {
            return {.status = 400, .body = gi::error_json(e.what())};
        } catch (const gi::AnalysisError& e) {
            return {.status = 400, .body = gi::error_json(e.what())};
        }
    }
    if (request.method != "GET") return {405, "text/plain", "Use GET"};
    if (constexpr std::string_view prefix = "/api/examples/"; request.path.starts_with(prefix)) {
        if (auto edges = gi::example_edges(std::string_view(request.path).substr(prefix.size()))) {
            return {200, "text/plain; charset=utf-8", std::move(*edges)};
        }
        return {404, "text/plain", "Unknown example"};
    }
    for (const gi::Asset& asset : gi::assets()) {
        if (request.path != asset.path) continue;
        const std::string type = std::string(asset.type) + "; charset=utf-8";
        if (!web_dir.empty()) {
            std::ifstream file(web_dir + '/' + std::string(asset.file), std::ios::binary);
            if (file) return {200, type, read_all(file)};
        }
        return {200, type, std::string(asset.data)};
    }
    return {404, "text/plain", "Not found"};
}

void row(const char* name, const std::string& value) { std::printf("  %-28s %s\n", name, value.c_str()); }

std::string show(double x) {
    char buffer[40];
    std::snprintf(buffer, sizeof buffer, "%.6g", x);
    return buffer;
}

std::string show(const std::optional<double>& x) { return x ? show(*x) : "undefined"; }

std::string show_log(const std::optional<double>& log10) {
    if (!log10) return "undefined";
    return *log10 < 15 ? show(std::pow(10.0, *log10)) : "10^" + show(*log10);
}

/// Up to six eigenvalues, from the smallest or from the largest.
std::string first_values(const std::vector<double>& values, bool largest) {
    std::string out;
    for (std::size_t i = 0; i < std::min<std::size_t>(6, values.size()); ++i) {
        out += (i ? "  " : "") + show(values[largest ? values.size() - 1 - i : i]);
    }
    return out;
}

int report(const std::string& path, bool json) {
    std::string text;
    if (path == "-") {
        text = read_all(std::cin);
    } else {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            std::cerr << "Cannot open " << path << '\n';
            return 1;
        }
        text = read_all(file);
    }
    const auto parsed = gi::parse_edge_list(text, cli_limit);
    const auto a = gi::analyze(parsed.graph);
    if (json) {
        std::cout << gi::to_json(parsed, a) << '\n';
        return 0;
    }
    for (const auto& warning : parsed.warnings) std::cerr << "warning: " << warning << '\n';
    std::puts("Structure");
    row("nodes", std::to_string(parsed.graph.size()));
    row("edges", std::to_string(parsed.graph.edges.size()));
    row("components", std::to_string(a.components));
    row("bipartite", a.bipartite ? "yes" : "no");
    row("diameter (hops)", a.diameter ? std::to_string(*a.diameter) : "undefined");
    row("triangles", show(a.triangles));
    row("spanning trees", show_log(a.log10_spanning_trees));
    std::puts("First eigenvalues");
    row("Laplacian, smallest", first_values(a.laplacian.values, false));
    row("normalized, smallest", first_values(a.normalized.values, false));
    row("adjacency, largest", first_values(a.adjacency.values, true));
    std::puts("Connectivity");
    row("algebraic connectivity", show(a.algebraic_connectivity));
    row("Cheeger bounds", show(a.cheeger_lower) + " to " + show(a.cheeger_upper));
    row("spectral cut conductance", a.cut ? show(a.cut->conductance) : "undefined");
    row("suggested clusters", a.suggested_clusters ? std::to_string(*a.suggested_clusters) : "undefined");
    row("relaxation time (steps)", show(a.relaxation_time));
    row("Kirchhoff index", show(a.kirchhoff_index));
    std::puts("Adjacency spectrum");
    row("spectral radius", show(a.spectral_radius));
    row("spectral gap", show(a.adjacency_gap));
    row("graph energy", show(a.energy));
    row("Estrada index", show_log(a.log10_estrada));
    if (a.ramanujan) row("Ramanujan", *a.ramanujan ? "yes" : "no");
    std::puts("Accuracy");
    row("worst relative residual", show(a.residual));
    return 0;
}

int fail_usage() {
    std::cerr << usage;
    return 2;
}

}  // namespace

int main(int argc, char** argv) try {
    const std::vector<std::string> args(argv + 1, argv + argc);
    if (!args.empty() && (args[0] == "--help" || args[0] == "-h")) {
        std::cout << usage;
        return 0;
    }
    if (!args.empty() && args[0] == "analyze") {
        const bool json = args.size() == 3 && args[2] == "--json";
        if (args.size() != 2 && !json) return fail_usage();
        return report(args[1], json);
    }
    if (!args.empty() && args[0] == "example") {
        if (args.size() == 1) {
            for (const auto& e : gi::examples()) std::cout << e.id << '\n';
            return 0;
        }
        const auto edges = gi::example_edges(args[1]);
        if (!edges) {
            std::cerr << "Unknown example: " << args[1] << '\n';
            return 1;
        }
        std::cout << *edges;
        return 0;
    }

    int port = 7420;
    bool browser = true;
    std::string web_dir;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--no-browser") {
            browser = false;
        } else if (args[i] == "--web-dir" && i + 1 < args.size()) {
            web_dir = args[++i];  // development aid: serve the interface from disk
        } else if (args[i] == "--port" && i + 1 < args.size()) {
            const std::string& value = args[++i];
            const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), port);
            if (ec != std::errc{} || end != value.data() + value.size() || port < 1 || port > 65535) {
                return fail_usage();
            }
        } else {
            return fail_usage();
        }
    }
    gi::serve(
        port, [&](const gi::Request& r) { return handle(r, web_dir); },
        [&](int bound) {
            const std::string url = "http://127.0.0.1:" + std::to_string(bound) + "/";
            std::cout << "Graph Inspector is running at " << url << "\nPress Ctrl+C to stop." << std::endl;
            if (browser) open_browser(url);
        });
    return 0;
} catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << '\n';
    return 1;
}
