#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gi {

struct Example {
    std::string_view id;
    std::string_view name;
    std::string (*edges)();
};

const std::vector<Example>& examples();

/// Edge list for an example id, or nothing if the id is unknown.
std::optional<std::string> example_edges(std::string_view id);

}  // namespace gi
