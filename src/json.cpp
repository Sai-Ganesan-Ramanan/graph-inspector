#include <charconv>
#include <cmath>
#include <cstdio>

#include "analysis.hpp"

namespace gi {
namespace {

/// Append-only writer: tracks only whether the next item needs a comma.
class Json {
public:
    std::string text;

    void open(char c) {
        separate();
        text += c;
        fresh_ = true;
    }
    void close(char c) {
        text += c;
        fresh_ = false;
    }
    void key(std::string_view name) {
        separate();
        quote(name);
        text += ':';
        fresh_ = true;
    }
    void string(std::string_view s) {
        separate();
        quote(s);
    }
    void number(double x, int digits = 0) {
        separate();
        if (!std::isfinite(x)) {
            text += "null";
            return;
        }
        char buffer[40];
        const auto end = digits ? std::to_chars(buffer, buffer + sizeof buffer, x, std::chars_format::general, digits)
                                : std::to_chars(buffer, buffer + sizeof buffer, x);  // shortest exact form
        text.append(buffer, end.ptr);
    }
    void raw(std::string_view s) {
        separate();
        text += s;
    }

    template <class T>
    void field(std::string_view name, const T& value) {
        key(name);
        put(value);
    }

private:
    bool fresh_ = true;

    void separate() {
        if (!fresh_) text += ',';
        fresh_ = false;
    }
    void quote(std::string_view s) {
        text += '"';
        for (const char c : s) {
            if (c == '"' || c == '\\') {
                text += '\\';
                text += c;
            } else if (static_cast<unsigned char>(c) < 0x20) {
                char buffer[8];
                std::snprintf(buffer, sizeof buffer, "\\u%04x", c);
                text += buffer;
            } else {
                text += c;
            }
        }
        text += '"';
    }
    void put(bool b) { raw(b ? "true" : "false"); }
    void put(double x) { number(x); }
    void put(std::size_t x) { raw(std::to_string(x)); }
    void put(int x) { raw(std::to_string(x)); }
    void put(const std::string& s) { string(s); }
    template <class T>
    void put(const std::optional<T>& x) {
        if (x) put(*x);
        else raw("null");
    }
    template <class T>
    void put(const std::vector<T>& items) {
        open('[');
        for (const T& item : items) put(item);
        close(']');
    }
};

void write_system(Json& json, std::string_view name, const EigenSystem& system) {
    json.key(name);
    json.open('{');
    json.field("values", system.values);
    json.key("vectors");
    json.open('[');
    for (std::size_t k = 0; k < system.values.size(); ++k) {
        json.open('[');
        const double* v = system.vectors.row(k);
        // Six digits are ample for drawing and keep large responses small.
        for (std::size_t i = 0; i < system.values.size(); ++i) {
            json.number(std::abs(v[i]) < 1e-12 ? 0.0 : v[i], 6);
        }
        json.close(']');
    }
    json.close(']');
    json.close('}');
}

}  // namespace

std::string to_json(const ParseResult& input, const Analysis& a) {
    Json json;
    json.open('{');
    json.field("nodes", input.graph.labels);
    json.key("edges");
    json.open('[');
    for (const Edge& e : input.graph.edges) {
        json.open('[');
        json.raw(std::to_string(e.u));
        json.raw(std::to_string(e.v));
        json.number(e.weight);
        json.close(']');
    }
    json.close(']');
    json.field("weighted", input.graph.weighted);
    json.field("warnings", input.warnings);
    json.field("degree", a.degree);
    json.field("component", a.component);
    json.field("components", a.components);
    json.field("bipartite", a.bipartite);
    json.field("regularDegree", a.regular_degree);
    json.field("diameter", a.diameter);
    json.field("algebraicConnectivity", a.algebraic_connectivity);
    json.field("spectralRadius", a.spectral_radius);
    json.field("adjacencyGap", a.adjacency_gap);
    json.field("energy", a.energy);
    json.field("log10Estrada", a.log10_estrada);
    json.field("triangles", a.triangles);
    json.field("log10SpanningTrees", a.log10_spanning_trees);
    json.field("kirchhoffIndex", a.kirchhoff_index);
    json.field("relaxationTime", a.relaxation_time);
    json.field("cheegerLower", a.cheeger_lower);
    json.field("cheegerUpper", a.cheeger_upper);
    json.field("suggestedClusters", a.suggested_clusters);
    json.field("ramanujan", a.ramanujan);
    json.field("distinctAdjacency", a.distinct_adjacency);
    json.field("centrality", a.centrality);
    json.field("residual", a.residual);
    json.key("cut");
    if (a.cut) {
        json.open('{');
        json.field("side", a.cut->side);
        json.field("conductance", a.cut->conductance);
        json.field("weight", a.cut->cut_weight);
        json.field("edges", a.cut->cut_edges);
        json.close('}');
    } else {
        json.raw("null");
    }
    json.key("spectra");
    json.open('{');
    write_system(json, "laplacian", a.laplacian);
    write_system(json, "normalized", a.normalized);
    write_system(json, "adjacency", a.adjacency);
    json.close('}');
    json.close('}');
    return std::move(json.text);
}

std::string error_json(const std::string& message) {
    Json json;
    json.open('{');
    json.field("error", message);
    json.close('}');
    return std::move(json.text);
}

}  // namespace gi
