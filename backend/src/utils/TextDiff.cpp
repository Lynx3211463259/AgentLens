#include "agentlens/utils/TextDiff.h"

#include <algorithm>
#include <sstream>

namespace agentlens {

namespace {

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

} // namespace

Json textDiff(const std::string& left, const std::string& right, size_t maxLines) {
    Json out = Json::object();
    auto a = splitLines(left);
    auto b = splitLines(right);
    bool truncatedA = a.size() > maxLines;
    bool truncatedB = b.size() > maxLines;
    if (truncatedA) a.resize(maxLines);
    if (truncatedB) b.resize(maxLines);

    out["truncated"] = truncatedA || truncatedB;
    out["truncatedLeft"] = truncatedA;
    out["truncatedRight"] = truncatedB;
    out["leftLines"] = (int)a.size();
    out["rightLines"] = (int)b.size();

    // Bound the DP table; 2000^2 shorts is manageable for an occasional manual diff.
    const size_t n = a.size(), m = b.size();
    std::vector<std::vector<int>> lcs(n + 1, std::vector<int>(m + 1, 0));
    for (size_t i = n; i-- > 0;) {
        for (size_t j = m; j-- > 0;) {
            lcs[i][j] = a[i] == b[j] ? lcs[i + 1][j + 1] + 1
                                     : std::max(lcs[i + 1][j], lcs[i][j + 1]);
        }
    }

    Json hunks = Json::array();
    Json current = Json::array();
    int oldLine = 1, newLine = 1;
    auto flush = [&]() {
        if (!current.empty()) {
            hunks.push_back({{"lines", current},
                             {"oldStart", current[0].value("oldLine", 0)},
                             {"newStart", current[0].value("newLine", 0)}});
            current = Json::array();
        }
    };
    auto emit = [&](const char* kind, const std::string& text, int ol, int nl) {
        Json line;
        line["kind"] = kind;
        line["text"] = text;
        line["oldLine"] = ol;
        line["newLine"] = nl;
        if (std::string(kind) == "context") {
            current.push_back(line);
        } else {
            flush();
            Json only = Json::array();
            only.push_back(line);
            hunks.push_back({{"lines", only},
                             {"oldStart", ol}, {"newStart", nl}});
        }
    };

    size_t i = 0, j = 0;
    while (i < n && j < m) {
        if (a[i] == b[j]) {
            emit("context", a[i], oldLine, newLine);
            ++i; ++j; ++oldLine; ++newLine;
        } else if (lcs[i + 1][j] >= lcs[i][j + 1]) {
            emit("remove", a[i], oldLine, 0);
            ++i; ++oldLine;
        } else {
            emit("add", b[j], 0, newLine);
            ++j; ++newLine;
        }
    }
    while (i < n) { emit("remove", a[i], oldLine++, 0); ++i; }
    while (j < m) { emit("add", b[j], 0, newLine++); ++j; }
    flush();

    out["hunks"] = hunks;
    int adds = 0, removes = 0;
    for (const auto& h : hunks) {
        for (const auto& l : h["lines"]) {
            std::string k = l.value("kind", "");
            if (k == "add") adds++;
            else if (k == "remove") removes++;
        }
    }
    out["added"] = adds;
    out["removed"] = removes;
    out["identical"] = (adds == 0 && removes == 0 && !truncatedA && !truncatedB && left == right);
    return out;
}

} // namespace agentlens
