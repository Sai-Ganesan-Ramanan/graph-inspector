#pragma once

#include <span>
#include <string_view>

namespace gi {

struct Asset {
    std::string_view path;
    std::string_view file;
    std::string_view type;
    std::string_view data;
};

/// Interface files compiled into the executable (see cmake/embed.cmake).
std::span<const Asset> assets();

}  // namespace gi
