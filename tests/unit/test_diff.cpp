#include <catch.hpp>
#include "agentlens/utils/TextDiff.h"

using namespace agentlens;

TEST_CASE("TextDiff reports identical bodies", "[diff]") {
    auto d = textDiff("line1\nline2\n", "line1\nline2\n");
    REQUIRE(d.value("identical", false));
    REQUIRE(d.value("added", 1) == 0);
    REQUIRE(d.value("removed", 1) == 0);
}

TEST_CASE("TextDiff produces add/remove hunks", "[diff]") {
    auto d = textDiff("a\nb\nc\n", "a\nB\nc\nd\n");
    REQUIRE_FALSE(d.value("identical", true));
    REQUIRE(d.value("added", 0) >= 2);
    REQUIRE(d.value("removed", 0) >= 1);
    bool sawRemoveB = false, sawAddB = false;
    for (const auto& h : d["hunks"]) {
        for (const auto& l : h["lines"]) {
            if (l.value("kind", "") == "remove" && l.value("text", "") == "b") sawRemoveB = true;
            if (l.value("kind", "") == "add" && l.value("text", "") == "B") sawAddB = true;
        }
    }
    REQUIRE(sawRemoveB);
    REQUIRE(sawAddB);
}

TEST_CASE("TextDiff truncates very large bodies", "[diff]") {
    std::string a, b;
    for (int i = 0; i < 30; ++i) { a += "x\n"; b += "y\n"; }
    auto d = textDiff(a, b, 10);
    REQUIRE(d.value("truncated", false));
    REQUIRE(d.value("leftLines", 0) == 10);
}
