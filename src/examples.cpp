#include "examples.hpp"

#include <cstdint>
#include <initializer_list>

namespace gi {
namespace {

/// SplitMix64. Used instead of <random> distributions, whose output differs
/// between standard libraries, so examples are identical on every platform.
class Random {
public:
    explicit Random(std::uint64_t seed) : state_(seed) {}
    double unit() {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return static_cast<double>((z ^ (z >> 31)) >> 11) * 0x1.0p-53;
    }
    int below(int n) { return static_cast<int>(unit() * n); }

private:
    std::uint64_t state_;
};

void add(std::string& out, int a, int b) {
    out += std::to_string(a) + ' ' + std::to_string(b) + '\n';
}

std::string karate() {
    // Zachary (1977). Each row lists a member's higher-numbered friends.
    static const std::initializer_list<std::initializer_list<int>> rows = {
        {1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 12, 13, 14, 18, 20, 22, 32},
        {2, 3, 4, 8, 14, 18, 20, 22, 31},
        {3, 4, 8, 9, 10, 14, 28, 29, 33},
        {4, 8, 13, 14},
        {5, 7, 11},
        {6, 7, 11, 17},
        {7, 17},
        {9, 31, 33, 34},
        {10, 34},
        {14, 34},
        {15, 33, 34},
        {16, 33, 34},
        {19, 33, 34},
        {20, 34},
        {21, 33, 34},
        {23, 33, 34},
        {24, 26, 28, 30, 33, 34},
        {25, 26, 28, 32},
        {26, 32},
        {27, 30, 34},
        {28, 34},
        {29, 32, 34},
        {30, 33, 34},
        {31, 33, 34},
        {32, 33, 34},
        {33, 34},
    };
    std::string out = "# Zachary's karate club: friendships in a club that split in two\n";
    for (const auto& row : rows) {
        for (const int* friend_ = row.begin() + 1; friend_ != row.end(); ++friend_) {
            add(out, *row.begin(), *friend_);
        }
    }
    return out;
}

std::string communities() {
    std::string out = "# Three planted communities of 14 nodes\n";
    Random random(11);
    for (int i = 0; i < 42; ++i) {
        for (int j = i + 1; j < 42; ++j) {
            if (random.unit() < (i / 14 == j / 14 ? 0.42 : 0.018)) add(out, i + 1, j + 1);
        }
    }
    return out;
}

std::string barbell() {
    std::string out = "# Two cliques joined by a thin path\n";
    for (int side : {0, 11}) {
        for (int i = 1; i <= 8; ++i) {
            for (int j = i + 1; j <= 8; ++j) add(out, side + i, side + j);
        }
    }
    for (int i = 8; i < 12; ++i) add(out, i, i + 1);
    return out;
}

std::string petersen() {
    std::string out = "# Petersen graph\n";
    for (int i = 0; i < 5; ++i) {
        add(out, i + 1, (i + 1) % 5 + 1);
        add(out, i + 1, i + 6);
        add(out, i + 6, (i + 2) % 5 + 6);
    }
    return out;
}

std::string grid() {
    std::string out = "# 7 x 10 grid\n";
    for (int r = 0; r < 7; ++r) {
        for (int c = 0; c < 10; ++c) {
            const int id = r * 10 + c + 1;
            if (c < 9) add(out, id, id + 1);
            if (r < 6) add(out, id, id + 10);
        }
    }
    return out;
}

std::string cycle() {
    std::string out = "# Cycle of 24 nodes\n";
    for (int i = 0; i < 24; ++i) add(out, i + 1, (i + 1) % 24 + 1);
    return out;
}

std::string hypercube() {
    std::string out = "# 5-dimensional hypercube\n";
    for (int i = 0; i < 32; ++i) {
        for (int bit = 1; bit < 32; bit <<= 1) {
            if (!(i & bit)) add(out, i, i | bit);
        }
    }
    return out;
}

std::string tree() {
    std::string out = "# Complete binary tree with 63 nodes\n";
    for (int i = 2; i <= 63; ++i) add(out, i / 2, i);
    return out;
}

std::string small_world() {
    std::string out = "# Ring of 50 nodes with a few random shortcuts\n";
    for (int i = 0; i < 50; ++i) {
        add(out, i + 1, (i + 1) % 50 + 1);
        add(out, i + 1, (i + 2) % 50 + 1);
    }
    Random random(5);
    for (int added = 0; added < 8;) {
        const int a = random.below(50);
        const int b = random.below(50);
        const int apart = (a - b + 50) % 50;
        if (apart < 6 || apart > 44) continue;
        add(out, a + 1, b + 1);
        ++added;
    }
    return out;
}

std::string scale_free() {
    std::string out = "# Preferential attachment, 80 nodes: a few hubs, many leaves\n";
    Random random(3);
    std::vector<int> ends = {1, 2, 2, 3, 1, 3};
    add(out, 1, 2);
    add(out, 2, 3);
    add(out, 1, 3);
    for (int node = 4; node <= 80; ++node) {
        const int first = ends[random.below(static_cast<int>(ends.size()))];
        int second = first;
        while (second == first) second = ends[random.below(static_cast<int>(ends.size()))];
        for (int target : {first, second}) {
            add(out, node, target);
            ends.push_back(node);
            ends.push_back(target);
        }
    }
    return out;
}

}  // namespace

const std::vector<Example>& examples() {
    static const std::vector<Example> all = {
        {"karate", "Karate club", karate},
        {"communities", "Three communities", communities},
        {"barbell", "Barbell", barbell},
        {"small-world", "Small world", small_world},
        {"scale-free", "Scale-free", scale_free},
        {"grid", "Grid", grid},
        {"tree", "Binary tree", tree},
        {"cycle", "Cycle", cycle},
        {"hypercube", "Hypercube", hypercube},
        {"petersen", "Petersen graph", petersen},
    };
    return all;
}

std::optional<std::string> example_edges(std::string_view id) {
    for (const Example& e : examples()) {
        if (e.id == id) return e.edges();
    }
    return std::nullopt;
}

}  // namespace gi
