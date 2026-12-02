#pragma once
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace agentlens {

using Json = nlohmann::json;

struct DiffLine {
    std::string kind; // context | add | remove
    std::string text;
    int oldLine = 0;
    int newLine = 0;
};

// Line-oriented diff with limited context. Uses an LCS table with a bounded
// input size so a pathological pair of bodies cannot exhaust memory.
Json textDiff(const std::string& left, const std::string& right,
              size_t maxLines = 2000);

} // namespace agentlens
