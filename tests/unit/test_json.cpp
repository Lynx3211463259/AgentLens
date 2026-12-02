#include <catch.hpp>
#include "agentlens/utils/StringUtil.h"
#include "agentlens/utils/JsonUtil.h"

using namespace agentlens;

TEST_CASE("String utilities behave correctly", "[string]") {
    SECTION("trim") {
        REQUIRE(trim("  hello  ") == "hello");
        REQUIRE(trim("\t\n hi \r\n") == "hi");
        REQUIRE(trim("") == "");
    }
    SECTION("case conversion") {
        REQUIRE(toLower("HeLLo") == "hello");
        REQUIRE(toUpper("HeLLo") == "HELLO");
    }
    SECTION("prefix/suffix/contains") {
        REQUIRE(startsWith("agentlens", "agent"));
        REQUIRE_FALSE(startsWith("agentlens", "lens"));
        REQUIRE(endsWith("agentlens", "lens"));
        REQUIRE(contains("hello world", "lo wo"));
        REQUIRE_FALSE(contains("hello", "xyz"));
    }
    SECTION("split and join") {
        auto parts = split("a,b,,c", ',');
        REQUIRE(parts.size() == 4);
        REQUIRE(parts[0] == "a");
        REQUIRE(parts[2] == "");
        REQUIRE(join({"x", "y", "z"}, "-") == "x-y-z");
    }
    SECTION("replaceAll") {
        REQUIRE(replaceAll("a.b.c", ".", "/") == "a/b/c");
        REQUIRE(replaceAll("aaa", "aa", "b") == "ba");
    }
    SECTION("maskSecret") {
        std::string masked = maskSecret("sk-1234567890abcdef");
        REQUIRE(masked.find("sk-") == 0);
        REQUIRE(masked.find("cdef") != std::string::npos);
        REQUIRE(masked.find("1234567890") == std::string::npos);
    }
    SECTION("sha256 known vector") {
        // SHA-256 of "abc"
        REQUIRE(sha256Hex("abc") ==
                "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    }
    SECTION("base64 round trip") {
        std::string src = "Hello, AgentLens!";
        REQUIRE(base64Decode(base64Encode(src)) == src);
    }
    SECTION("url encode/decode") {
        std::string enc = urlEncode("a b&c=d");
        REQUIRE(enc.find(' ') == std::string::npos);
        REQUIRE(urlDecode(enc) == "a b&c=d");
    }
    SECTION("toInt64") {
        REQUIRE(toInt64("42") == 42);
        REQUIRE(toInt64("  -7 ") == -7);
        REQUIRE(toInt64("notanumber", 99) == 99);
    }
    SECTION("isProbablyJson") {
        REQUIRE(isProbablyJson("{\"a\":1}"));
        REQUIRE(isProbablyJson("[1,2,3]"));
        REQUIRE_FALSE(isProbablyJson("hello"));
    }
}

TEST_CASE("JSON utilities: parse, path, diff", "[json]") {
    SECTION("tryParseJson valid") {
        Json out;
        REQUIRE(tryParseJson("{\"a\":1,\"b\":[2,3]}", out));
        REQUIRE(out["a"].get<int>() == 1);
        REQUIRE(out["b"].is_array());
    }
    SECTION("tryParseJson invalid") {
        Json out;
        REQUIRE_FALSE(tryParseJson("{bad json", out));
    }
    SECTION("jsonGetPath nested") {
        Json root = Json::parse(R"({"a":{"b":{"c":42}}})");
        Json v;
        REQUIRE(jsonGetPath(root, "a.b.c", v));
        REQUIRE(v.get<int>() == 42);
        REQUIRE_FALSE(jsonGetPath(root, "a.x.y", v));
    }
    SECTION("jsonSetPath creates") {
        Json root = Json::object();
        REQUIRE(jsonSetPath(root, "x.y", Json(5)));
        REQUIRE(root["x"]["y"].get<int>() == 5);
    }
    SECTION("jsonDiff detects change") {
        Json a = Json::parse(R"({"model":"gpt-4","temp":0.5})");
        Json b = Json::parse(R"({"model":"gpt-4o","temp":0.5})");
        auto diffs = jsonDiff(a, b);
        REQUIRE(diffs.size() == 1);
        REQUIRE(diffs[0].kind == "changed");
        REQUIRE(diffs[0].path.find("model") != std::string::npos);
    }
    SECTION("jsonDiff detects add/remove") {
        Json a = Json::parse(R"({"x":1})");
        Json b = Json::parse(R"({"y":2})");
        auto diffs = jsonDiff(a, b);
        REQUIRE(diffs.size() == 2);
    }
    SECTION("jsonDiff identical") {
        Json a = Json::parse(R"({"a":[1,2,3],"b":"x"})");
        auto diffs = jsonDiff(a, a);
        REQUIRE(diffs.empty());
    }
    SECTION("parseJsonOrDefault") {
        Json def = Json::array();
        REQUIRE(parseJsonOrDefault("not json", def).is_array());
        REQUIRE(parseJsonOrDefault("[1]", def).size() == 1);
    }
}
