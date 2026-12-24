#include "packages.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <numeric>

namespace {
using namespace mbf;
constexpr std::string_view simple =
    R"({"format":1,"id":"base","version":"2.1.0","definitions":["nested/file.json"]})";
Manifest parse(std::string_view text) {
    return read_manifest("manifest.jsonc", text);
}
Manifest single(std::string id) {
    auto item = parse(simple);
    item.id = id;
    item.file = id + "/manifest.jsonc";
    return item;
}
TEST_CASE("Manifest version checks use the package release independently from the file format") {
    const auto item = parse(R"({
        "$schema":"manifest.schema.json",
        "format":1,
        "id":"a.b",
        "version":"0.0.17",
        "definitions":["parts.json", "more/部品.jsonc",],
        "requires":[{"id":"base","min":"2.1.0","before":"3.0.0"}],
        "optional":[{"id":"extras","min":"2.0.0"}],
        "conflicts":["other"], // comment
    })");
    CHECK(item.version == Version{0, 0, 17});
    REQUIRE(item.files.size() == 2);
    CHECK(item.files.back() == "more/部品.jsonc");
    const auto ok = check_packages({item, parse(simple)});
    CHECK(ok.errors.empty());
    CHECK(ok.order == std::vector<std::string>{"base", "a.b"});
    CHECK(ok.warnings.size() == 1);
    auto base = single("base");
    base.version = {3, 0, 0};
    const auto upper = check_packages({base, item});
    CHECK(upper.errors.size() == 1);
    CHECK(upper.order == std::vector<std::string>{"base"});
    base.version = {2, 0, 99};
    CHECK_FALSE(check_packages({base, item}).errors.empty());
    CHECK_FALSE(check_packages({item}).errors.empty());
}
TEST_CASE("Malformed paths, dependencies and versions have a source location") {
    const auto bad = [](const std::string& data) {
        try {
            (void)parse(data);
            FAIL("Invalid manifest accepted");
        } catch (const DefinitionError& e) {
            CHECK(e.file == "manifest.jsonc");
            CHECK(e.line >= 1);
            CHECK(e.column >= 1);
        }
    };
    for (const auto* name : {"../file.json", "sub/../../file.json", "./file.json", "sub//file.json",
                             "/root.json", "C:/read.json", "file:stream.json", "sub\\\\read.json", "code.dll",
                             "name. /file.json", "sub/./file.json"}) {
        std::string data(simple);
        data.replace(data.find("nested/file.json"), 16, name);
        bad(data);
    }
    for (const auto* value : {"", "2.1", "1.2.3.4", "01.0.0", "1.-1.0", "2.2.", "0..1", "a.1.0", "1.0.0-beta",
                              "4294967296.0.0"}) {
        std::string data(simple);
        data.replace(data.find("2.1.0"), 5, value);
        bad(data);
    }
    for (const auto* field : {R"("requires":[{"id":"base"}])", R"("conflicts":["base"])",
                              R"("definitions":["second.json"])", R"("requires":[{"id":"x"},{"id":"x"}])",
                              R"("requires":[{"id":"x","before":"1.0.0","min":"1.0.0"}])",
                              R"("optional":[{"id":"x"}],"conflicts":["x"])",
                              R"("optional":[{"id":"x"}],"requires":[{"id":"x"}])",
                              R"("requires":[{"id":"x","unexpected":true}])", R"("hidden":["x"])",
                              R"("optional":[{}])", R"("buildings":["nested/file.json"])"}) {
        auto data = std::string(simple.substr(0, simple.size() - 1)) + "," + field + "}";
        bad(data);
    }
    bad("{}");
}
TEST_CASE("Missing, duplicate and conflicting packages leave independent branches usable") {
    auto a = single("a"), b = single("b"), c = single("c"), d = single("d");
    b.dependencies["a"] = {};
    c.dependencies["b"] = {};
    CHECK(check_packages({a, a, b, c, d}).order == std::vector<std::string>{"d"});
    auto duplicate = a;
    duplicate.conflicts.insert("d");
    CHECK(check_packages({duplicate, a, b, c, d}).order == std::vector<std::string>{"d"});
    CHECK(check_packages({a, duplicate, b, c, d}).order == std::vector<std::string>{"d"});
    CHECK(check_packages({b, c, d}).order == std::vector<std::string>{"d"});
    a.conflicts.insert("c");
    CHECK(check_packages({a, b, c, d}).order == std::vector<std::string>{"d"});
    a.conflicts.clear();
    a.dependencies["b"].optional = true;
    d.dependencies["b"].optional = true;
    d.dependencies["b"].minimum = {3, 0, 0};
    const auto result = check_packages({d, c, b, a});
    CHECK(result.errors.empty());
    CHECK(result.warnings.size() == 1);
    CHECK(result.order == std::vector<std::string>{"a", "b", "c", "d"});
}
TEST_CASE("All input orders give the same result for a cycle and a separate dependency chain") {
    std::vector<Manifest> data;
    for (const auto* id : {"a", "b", "c", "d", "e", "f"})
        data.push_back(single(id));
    data[0].dependencies["b"] = {};
    data[1].dependencies["a"] = {};
    data[2].dependencies["b"] = {};
    data[3].dependencies["e"] = {};
    data[4].dependencies["f"] = {};
    data[5].dependencies["c"].optional = true;
    const auto expected = check_packages(data);
    REQUIRE(expected.errors.size() == 3);
    REQUIRE(expected.warnings.size() == 1);
    REQUIRE(expected.order == std::vector<std::string>{"f", "e", "d"});
    unsigned n = 0;
    do {
        auto result = check_packages(data);
        REQUIRE(result.order == expected.order);
        REQUIRE(result.errors == expected.errors);
        REQUIRE(result.warnings == expected.warnings);
        ++n;
    } while (std::next_permutation(data.begin(), data.end(),
                                   [](const auto& a, const auto& b) { return a.id < b.id; }));
    CHECK(n == 720);
}
TEST_CASE("A long mandatory chain needs no recursion") {
    std::vector<Manifest> chain;
    for (int i = 0; i < 4096; ++i) {
        auto next = single("p" + std::to_string(i));
        if (i)
            next.dependencies[chain.back().id] = {};
        chain.push_back(std::move(next));
    }
    auto ok = check_packages(chain);
    REQUIRE(ok.order.size() == chain.size());
    CHECK(ok.order.front() == "p0");
    CHECK(ok.order.back() == "p4095");
    chain.front().dependencies[chain.back().id] = {};
    CHECK(check_packages(chain).order.empty());
}
} // namespace

TEST_CASE("Independent reachability checks all four-package mandatory graphs") {
    using namespace mbf;
    const std::vector<Manifest> base{single("a"), single("b"), single("c"), single("d")};
    for (unsigned mask = 0; mask < 4096; ++mask) {
        auto nodes = base;
        std::array<std::array<bool, 4>, 4> reachable{};
        unsigned bit = 1;
        for (std::size_t i = 0; i < 4; i++) {
            for (std::size_t j = 0; j < 4; j++) {
                if (i == j)
                    continue;
                if (mask & bit) {
                    reachable[i][j] = true;
                    nodes[i].dependencies[base[j].id] = {};
                }
                bit <<= 1;
            }
        }
        for (std::size_t k = 0; k < 4; k++)
            for (std::size_t i = 0; i < 4; i++)
                for (std::size_t j = 0; j < 4; j++)
                    reachable[i][j] = reachable[i][j] || (reachable[i][k] && reachable[k][j]);
        const auto result = check_packages(nodes);
        Names seen;
        for (const auto& id : result.order) {
            for (const auto& dep : nodes[static_cast<std::size_t>(id.front() - 'a')].dependencies)
                REQUIRE(seen.contains(dep.first));
            REQUIRE(seen.insert(id).second);
        }
        for (std::size_t i = 0; i < 4; ++i) {
            bool blocked = false;
            for (std::size_t j = 0; j < 4; ++j)
                blocked = blocked || (reachable[i][j] && reachable[j][j]);
            REQUIRE(seen.contains(base[i].id) == !blocked);
        }
        REQUIRE(result.errors.size() + seen.size() == 4);
    }
}
