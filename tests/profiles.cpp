#include "profiles.hpp"
#include "packages.hpp"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace {
using namespace mbf;
using Catch::Matchers::ContainsSubstring;

const std::string group_text = R"({"category":"demo:machine","label":"Machines","capacity":4})";
const std::string module_text = R"({"equipment":"demo:drive","details":"Output +20%."})";

std::string repeat(std::size_t n, char c = 'a') {
    return std::string(n, c);
}
std::string change(std::string text, std::string_view from, std::string_view to) {
    const auto at = text.find(from);
    REQUIRE(at != std::string::npos);
    return text.replace(at, from.size(), to);
}
std::string file(const std::string& groups = group_text, const std::string& modules = module_text,
                 const std::string& asset = "coal_processing") {
    return R"({"version":1,"profiles":[{"asset":")" + asset + R"(","groups":[)" + groups +
           R"(],"modules":[)" + modules + "]}]}";
}
std::vector<BuildingProfile> parse(const std::string& text) {
    return read_profiles("buildings.jsonc", text);
}
void bad(const std::string& text) {
    CAPTURE(text);
    try {
        (void)parse(text);
        FAIL("Invalid profile accepted");
    } catch (const DefinitionError& e) {
        CHECK(e.file == "buildings.jsonc");
        CHECK(e.line >= 1);
        CHECK(e.column >= 1);
    }
}
std::string many_groups(int n) {
    std::string text;
    for (int i = 0; i < n; ++i)
        text += (i ? "," : "") + change(group_text, "demo:machine", "demo:m" + std::to_string(i));
    return text;
}
std::string many_modules(int n) {
    std::string text;
    for (int i = 0; i < n; ++i)
        text += (i ? "," : "") + change(module_text, "demo:drive", "demo:d" + std::to_string(i));
    return text;
}
std::string with_bill(const std::string& bill) {
    return file(group_text, change(module_text, "}", R"(,"bill":)" + bill + "}"));
}
std::string with_initial(const std::string& initial) {
    return file(change(group_text, "}", R"(,"initial":)" + initial + "}"));
}

TEST_CASE("A complete profile keeps its data and locations") {
    const auto result = parse(R"({
        "$schema": "profiles.schema.json",
        "version": 1,
        "profiles": [{
            "asset": "coal_processing", // comment
            "type": 0,
            "groups": [{"category":"demo:machine","label":"Machines","capacity":4,
                        "initial":{"equipment":"demo:drive","count":2}}],
            "modules": [{"equipment":"demo:drive","details":"Fast.","effects":["One","Two"],
                         "bill":{"workdays":4,"materials":{"steel":1.5}}}],
        }, {
            "asset": "123/My building",
            "groups": [{"category":"demo:machine","label":"M","capacity":1}],
            "modules": [{"equipment":"demo:drive","details":"Fast."}],
        }],
    })");
    REQUIRE(result.size() == 2);
    const auto& first = result[0];
    CHECK(first.type == 0u);
    CHECK_FALSE(result[1].type);
    CHECK(first.location == "buildings.jsonc:4:22");
    CHECK(first.modules[0].location.starts_with("buildings.jsonc:9:"));
    REQUIRE(first.groups[0].initial);
    CHECK(first.groups[0].initial->count == 2);
    CHECK(first.modules[0].effects.size() == 2);
    REQUIRE(first.modules[0].bill);
    CHECK(first.modules[0].bill->days == 4);
    CHECK(first.modules[0].bill->materials == std::vector<grid::Material>{{"steel", 1.5F}});
    CHECK_FALSE(result[1].modules[0].bill);
    CHECK_NOTHROW(check_assets(result));
}

TEST_CASE("Each profile limit accepts its boundary and rejects the next value") {
    CHECK(parse(file(group_text, module_text, repeat(63))).size() == 1);
    bad(file(group_text, module_text, repeat(64)));
    CHECK(parse(file(group_text, module_text, "1/" + repeat(61))).size() == 1);
    bad(file(group_text, module_text, "1/" + repeat(62)));
    for (const auto* asset : {"", "a/b", "1/.hidden", "1/name.", "1/name ", "/a", "1/", "1/a/b", "a b"})
        bad(file(group_text, module_text, asset));
    CHECK(parse(file(many_groups(32)))[0].groups.size() == 32);
    bad(file(many_groups(33)));
    bad(file(""));
    CHECK(parse(file(group_text, many_modules(128)))[0].modules.size() == 128);
    bad(file(group_text, many_modules(129)));
    bad(file(group_text, ""));
    CHECK(parse(file(change(group_text, "4", "128"))).size() == 1);
    for (const auto* capacity : {"129", "0", "-1", "1.5", "\"4\""})
        bad(file(change(group_text, "4", capacity)));
    CHECK(parse(file(change(group_text, "Machines", repeat(31)))).size() == 1);
    for (const auto& label :
         {repeat(32), std::string(), std::string("Ma\xc5\xa1"), std::string("a\\n"), std::string("\\u007f")})
        bad(file(change(group_text, "Machines", label)));
    CHECK(parse(file(group_text, change(module_text, "Output +20%.", repeat(59)))).size() == 1);
    bad(file(group_text, change(module_text, "Output +20%.", repeat(60))));
    bad(file(group_text, change(module_text, "Output +20%.", "\xc3\xa9")));
    const auto effects = [](const std::string& list) {
        return file(group_text, change(module_text, "}", R"(,"effects":)" + list + "}"));
    };
    CHECK(parse(effects("[\"" + repeat(28) + "\",\"b\"]")).size() == 1);
    for (const auto& list : {"[\"" + repeat(29) + "\"]", std::string("[]"), std::string(R"(["a","b","c"])"),
                             std::string(R"([""])"), std::string("[1]"), std::string(R"("a")")})
        bad(effects(list));
    CHECK(parse(with_initial(R"({"equipment":"demo:drive","count":4})")).size() == 1);
    for (const auto* initial : {R"({"equipment":"demo:drive","count":5})",
                                R"({"equipment":"demo:drive","count":0})", R"({"equipment":"demo:drive"})",
                                R"({"count":1})", R"({"equipment":"demo:drive","count":1,"x":1})", "[]"})
        bad(with_initial(initial));
}

TEST_CASE("Custom requirements are optional bounded lines of printable text") {
    const auto with = [](const std::string& list) {
        return file(group_text, change(module_text, "}", R"(,"requirements":)" + list + "}"));
    };
    CHECK(parse(file())[0].modules[0].requirements.empty());
    const std::string lines = R"("A","B","C","D","E","F","G",")" + repeat(160) + "\"";
    const auto profile = parse(with("[" + lines + "]"));
    const auto& notes = profile[0].modules[0].requirements;
    REQUIRE(notes.size() == 8);
    CHECK(notes.front() == "A");
    CHECK(notes.back() == repeat(160));
    bad(with("[" + lines + R"(,"I"])"));
    bad(with("[\"" + repeat(161) + "\"]"));
    for (const auto* invalid : {"[]", "true", "null", R"("note")", "[1]", R"([""])", R"(["   "])",
                                R"(["a\nb"])", R"(["\u007f"])", R"(["\u00e9"])"})
        bad(with(invalid));
    bad(with(R"(["A"],"requirements":["B"])"));
}

TEST_CASE("The base production is a number from 0 to 1 with the default 1") {
    const auto with = [](const std::string& value) {
        return change(file(), R"("asset")", R"("baseProduction":)" + value + R"(,"asset")");
    };
    CHECK(parse(file())[0].baseProduction == 1);
    CHECK(parse(with("0"))[0].baseProduction == 0);
    CHECK(parse(with("1"))[0].baseProduction == 1);
    CHECK(parse(with("0.5"))[0].baseProduction == 0.5);
    for (const auto* value : {"-0.1", "1.1", "1e999", "\"0\"", "true", "null", "[0]"})
        bad(with(value));
    bad(with(R"(0,"baseProduction":0)"));
}

TEST_CASE("Bills use the installation recipe rules") {
    CHECK(parse(with_bill(R"({"workdays":1000000})")).size() == 1);
    CHECK(parse(with_bill(R"({"workdays":1,"materials":{}})")).size() == 1);
    for (const auto* name : {"steel", "bricks", "boards", "prefabpanels", "concrete", "gravel", "asphalt",
                             "mcomponents", "ecomponents"})
        CHECK(parse(with_bill(std::string(R"({"workdays":1,"materials":{")") + name + R"(":1000000}})"))
                  .size() == 1);
    for (const auto* value : {"0", "-1", "1000000.01", "1e39", "1e-60", "\"1\""}) {
        bad(with_bill(std::string(R"({"workdays":)") + value + "}"));
        bad(with_bill(std::string(R"({"workdays":1,"materials":{"steel":)") + value + "}}"));
    }
    for (const auto* text : {"{}", R"({"materials":{}})", R"({"workdays":1,"materials":{"heat":1}})",
                             R"({"workdays":1,"materials":{"steel":1,"steel":1}})",
                             R"({"workdays":1,"cost":1})", R"({"workdays":1,"materials":[]})"})
        bad(with_bill(text));
}

TEST_CASE("Unknown fields, duplicates, wrong types and missing fields are errors") {
    for (const auto* text :
         {"{}", "[]", R"({"version":1,"profiles":[]})", R"({"version":1})", R"({"version":2,"profiles":[]})"})
        bad(text);
    bad(change(file(), R"("version":1)", R"("version":2)"));
    bad(change(file(), R"("version":1,)", ""));
    bad(change(file(), R"("version":1)", R"("version":1,"version":1)"));
    bad(change(file(), R"("version":1)", R"("version":1,"other":1)"));
    bad(file() + "x");
    for (const auto* field : {R"("other":1,)", R"("asset":"b",)", R"("type":-1,)", R"("type":1.5,)",
                              R"("type":4294967296,)", R"("type":"6",)"})
        bad(change(file(), R"("asset")", std::string(field) + R"("asset")"));
    CHECK(parse(change(file(), R"("asset")", R"("type":4294967295,"asset")"))[0].type == 4294967295u);
    bad(file(change(group_text, "}", R"(,"other":1})")));
    bad(file(change(group_text, R"("label":"Machines",)", "")));
    bad(file(change(group_text, R"("category":"demo:machine",)", "")));
    bad(file(change(group_text, "demo:machine", "machine")));
    bad(file(group_text + "," + group_text));
    bad(file(group_text, change(module_text, "}", R"(,"name":"x"})")));
    bad(file(group_text, change(module_text, R"(,"details":"Output +20%.")", "")));
    bad(file(group_text, module_text + "," + module_text));
    const auto one = file();
    const auto from = one.find(R"({"asset")");
    const auto entry = one.substr(from, one.size() - 2 - from);
    bad(change(one, entry, entry + "," + entry));
    auto twice = parse(one);
    twice.push_back(twice.front());
    CHECK_THROWS_WITH(check_assets(twice), ContainsSubstring("duplicate asset"));
}

Catalog catalog(std::string_view more = "") {
    return read_definitions("equipment.jsonc",
                            std::string(R"({"version":1,"equipment":[
        {"id":"demo:drive","category":"demo:machine","slots":2,"limit":1,"name":"Drive"},
        {"id":"demo:control","category":"demo:machine","slots":1,
         "installation":[{"equipment":"demo:drive","min":1,"message":"Install a drive."}]},
        {"id":"demo:other","category":"demo:tools","slots":1,"exclusiveGroup":"demo:one"},
        {"id":"demo:big","category":"demo:machine","slots":5},
        {"id":"demo:foreign","category":"base:machine","slots":1},
        {"id":"demo:powered","category":"demo:machine","slots":1,
         "installation":[{"property":"demo:power","min":1,"message":"Supply power."}]})") +
                                std::string(more) + "]}",
                            "demo");
}
std::string module_of(const std::string& id) {
    return change(module_text, "demo:drive", id);
}
std::string initial_group(const std::string& id, int count) {
    return change(group_text, "}",
                  R"(,"initial":{"equipment":")" + id + R"(","count":)" + std::to_string(count) + "}}");
}
std::vector<std::string> check(const std::string& text, const Catalog& items = catalog(),
                               const Names& required = {}, const Names& external = {}) {
    return check_profiles(parse(text), items, "demo", required, external);
}
void refused(const std::string& text, const std::string& why, const Catalog& items = catalog(),
             const Names& required = {}) {
    CHECK_THROWS_WITH(check(text, items, required),
                      ContainsSubstring("buildings.jsonc:") && ContainsSubstring(why));
}

TEST_CASE("Cross checks connect the profile with the equipment rules") {
    const auto drive = module_of("demo:drive"), control = module_of("demo:control");
    CHECK(check(file()).empty());
    CHECK(check(file(initial_group("demo:drive", 1), drive + "," + control)).empty());
    refused(file(group_text, module_of("demo:none")), "unknown equipment");
    refused(file(group_text, module_of("demo:other")), "no group has the category");
    refused(file(group_text, module_of("demo:big")), "does not fit");
    refused(file(change(group_text, "demo:machine", "base:machine"), module_of("demo:foreign")),
            "required dependency");
    refused(file(change(group_text, "demo:machine", "base:machine"), module_of("demo:foreign")),
            "namespaces differ", catalog(), {"base"});
    refused(file(initial_group("demo:control", 1), drive), "not in the module list");
    refused(file(initial_group("demo:drive", 2), drive), "limit");
    refused(file(initial_group("demo:drive", 3), drive), "exceed the capacity");
    refused(file(initial_group("demo:control", 1), control), "Install a drive.");
    refused(file(initial_group("demo:powered", 1), module_of("demo:powered")), "Supply power.");
    const auto tools = change(initial_group("demo:drive", 1), "demo:machine", "demo:tools");
    refused(file(tools + "," + group_text, drive), "belongs to the category");
    const auto second = [](const std::string& group) { return change(group, "demo:machine", "demo:tools"); };
    const auto rules = catalog(R"(,{"id":"demo:anti","category":"demo:tools","slots":1,
                                    "excludes":["demo:drive"]})");
    refused(file(initial_group("demo:drive", 1) + "," + second(initial_group("demo:anti", 1)),
                 drive + "," + module_of("demo:anti")),
            "conflict with demo:drive", rules);
}

TEST_CASE("Replacement bills name another module of the same category") {
    const auto entry = [](const std::string& old) {
        return R"({"equipment":")" + old + R"(","bill":{"workdays":2,"materials":{"steel":0.5}}})";
    };
    const auto with = [](const std::string& module, const std::string& list) {
        return change(module_of(module), "}", R"(,"replacements":[)" + list + "]}");
    };
    const auto drive = module_of("demo:drive");
    const auto good = file(group_text, drive + "," + with("demo:control", entry("demo:drive")));
    const auto result = parse(good);
    REQUIRE(result[0].modules[1].replacements.size() == 1);
    CHECK(result[0].modules[1].replacements[0].equipment == "demo:drive");
    CHECK(result[0].modules[1].replacements[0].bill->days == 2);
    CHECK(check(good).empty());
    const auto control = [&](const std::string& list) {
        return file(group_text, drive + "," + with("demo:control", list));
    };
    bad(control(""));
    bad(control(entry("demo:control")));
    bad(control(entry("demo:drive") + "," + entry("demo:drive")));
    bad(control(entry("demo:none")));
    bad(control(R"({"equipment":"demo:drive"})"));
    bad(control(R"({"bill":{"workdays":2}})"));
    bad(control(change(entry("demo:drive"), "}}", "},\"other\":1}")));
    const auto tools = change(group_text, "demo:machine", "demo:tools");
    const auto items = catalog(R"(,{"id":"demo:tool","category":"demo:tools","slots":1})");
    refused(file(group_text + "," + tools, drive + "," + with("demo:tool", entry("demo:drive"))),
            "different category", items);
}

TEST_CASE("The module window limits the equipment name") {
    const auto named = [](const std::string& name) {
        return catalog(R"(,{"id":"demo:named","category":"demo:machine","slots":1,"name":")" + name + "\"}");
    };
    CHECK(check(file(group_text, module_of("demo:named")), named(repeat(35))).empty());
    refused(file(group_text, module_of("demo:named")), "35 bytes", named(repeat(36)));
    refused(file(group_text, module_of("demo:named")), "35 bytes", named("\xc3\xa9"));
}

TEST_CASE("Plugin equipment gives warnings and other unknown equipment gives errors") {
    const auto groups = change(initial_group("heat:boiler", 1), "demo:machine", "heat:room");
    const auto text = file(groups, module_of("heat:boiler"));
    const auto warnings = check(text, catalog(), {"heat"}, {"heat"});
    CHECK(warnings.size() == 2);
    refused(text, "unknown equipment", catalog(), {"heat"});
    CHECK_THROWS(check(text, catalog(), {}, {}));
    CHECK_THROWS(check(file(group_text, module_of("heat:boiler")), catalog(), {"heat"}, {"heat"}));
}

TEST_CASE("Manifest building paths follow the definition path rules") {
    const std::string start = R"({"format":1,"id":"demo","version":"1.0.0",)";
    const auto manifest = [&](const std::string& body) {
        return read_manifest("manifest.jsonc", start + body + "}");
    };
    CHECK(manifest(R"("definitions":[])").files.empty());
    CHECK(manifest(R"("buildings":["a/b.jsonc"],"definitions":[])").buildings ==
          std::vector<std::string>{"a/b.jsonc"});
    CHECK(manifest(R"("definitions":["e.json"],"buildings":[])").buildings.empty());
    for (const auto* body :
         {R"("buildings":["b.jsonc"])", R"("definitions":[],"buildings":["b.json","b.json"])",
          R"("definitions":["b.json"],"buildings":["b.json"])",
          R"("buildings":["b.json"],"definitions":["b.json"])",
          R"("definitions":[],"buildings":["../b.json"])", R"("definitions":[],"buildings":["b.dll"])",
          R"("definitions":[],"buildings":"b.json")"}) {
        CAPTURE(body);
        CHECK_THROWS_AS(manifest(body), DefinitionError);
    }
}

namespace fs = std::filesystem;
void write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}
int validate(const std::string& arguments) {
    // cmd.exe removes the first and the last quote of the command.
    const auto command = "\"\"" MBF_VALIDATOR "\" " + arguments + " >nul 2>nul\"";
    return std::system(command.c_str());
}
std::string quoted(const fs::path& path) {
    return "\"" + path.string() + "\"";
}
std::string manifest_text(const std::string& id, const std::string& body) {
    return R"({"format":1,"id":")" + id + R"(","version":"1.0.0",)" + body + "}";
}

TEST_CASE("The validator gives exit codes for packages and profile files") {
    const fs::path example(MBF_PACKAGE_EXAMPLE);
    CHECK(validate(quoted(example / "manifest.jsonc")) == 0);
    CHECK(validate("--profiles " + quoted(example / "buildings.jsonc")) == 0);
    CHECK(validate("--profiles") == 2);
    const auto root = fs::path(MBF_FIXTURE_ROOT) / "profile fixtures";
    fs::remove_all(root);
    write(root / "bad.jsonc", "{}");
    write(root / "good.jsonc", file());
    CHECK(validate("--profiles " + quoted(root / "bad.jsonc")) == 1);
    CHECK(validate("--profiles " + quoted(root / "good.jsonc")) == 0);
    // An unknown material name gives a warning only. A mod can supply it.
    write(
        root / "modded.jsonc",
        R"({"version":1,"profiles":[{"asset":"a","groups":[{"category":"a:b","label":"B","capacity":1}],)"
        R"("modules":[{"equipment":"a:c","details":"C","bill":{"workdays":1,"materials":{"modstuff":1}}}]}]})");
    CHECK(validate("--profiles " + quoted(root / "modded.jsonc")) == 0);
    CHECK(validate("--profiles " + quoted(root / "good.jsonc") + " " + quoted(root / "good.jsonc")) == 1);

    const auto package = [&](const std::string& id, const std::string& body) {
        write(root / id / "manifest.jsonc", manifest_text(id, body));
        return quoted(root / id / "manifest.jsonc");
    };
    const auto plugin = package("heat", R"("definitions":[])");
    CHECK(validate(plugin) == 0);
    const auto uses = package("demo", R"("definitions":["e.json"],"buildings":["b.json"],
                                         "requires":[{"id":"heat"}])");
    const std::string equipment = R"({"version":1,"equipment":[{"id":"demo:drive","category":"demo:machine",
        "slots":1,"effects":[{"id":"demo:x","property":"heat:capacity","group":"heat:bonus","value":1}]}]})";
    write(root / "demo/e.json", equipment);
    write(root / "demo/b.json", file());
    CHECK(validate(uses + " " + plugin) == 0);
    const auto room = change(group_text, "demo:machine", "heat:room");
    write(root / "demo/b.json", file(group_text + "," + room, module_text + "," + module_of("heat:boiler")));
    CHECK(validate(uses + " " + plugin) == 0);
    write(root / "demo/b.json", file(group_text, module_of("demo:none")));
    CHECK(validate(uses + " " + plugin) == 1);

    // A package with equipment is not a plugin. Its unknown IDs stay errors.
    write(root / "demo/b.json", file());
    write(root / "heat/e.json",
          R"({"version":1,"equipment":[{"id":"heat:tank","category":"heat:room","slots":1}]})");
    const auto data = package("heat", R"("definitions":["e.json"])");
    CHECK(validate(uses + " " + data) == 1);
    (void)package("heat", R"("definitions":[])");

    // Two packages cannot use the same asset.
    write(root / "demo/b.json", file());
    write(root / "more/b.json", file());
    const auto more =
        package("more", R"("definitions":[],"buildings":["b.json"],"requires":[{"id":"demo"}])");
    CHECK(validate(uses + " " + plugin + " " + more) == 1);
    write(root / "more/b.json", file(group_text, module_text, "gravel_processing"));
    CHECK(validate(uses + " " + plugin + " " + more) == 0);
}
TEST_CASE("Selectors use original facts, nested logic, qualified references and a bounded capacity") {
    const auto profiles = parse(R"({
        "version":1,"selectors":{"test:metal":{"type":["factory","mine"],"produces":"steel","workers":{"min":100}}},
        "profiles":[{"selector":{"anyOf":["test:metal",{"asset":"other"}],"exclude":{"asset":"excluded"}},
        "groups":[{"category":"test:motor","label":"Motors","shared":true,
        "capacity":{"basedOn":"workers","per":50,"min":1,"max":8}}],
        "modules":[{"equipment":"test:drive","details":"Drive"}]}]})");
    const auto& p = profiles.front();
    validate_selector(*p.selector, p.selectors, "test", {});
    const auto steel =
        design_facts("plant", "vanilla", "$TYPE_FACTORY\n$WORKERS_NEEDED 175\n$PRODUCTION steel 5\n");
    CHECK(matches(*p.selector, steel, p.selectors));
    CHECK(p.groups.front().formula->evaluate(steel) == 3);
    auto excluded = steel;
    excluded.values["asset"] = {"excluded"};
    CHECK_FALSE(matches(*p.selector, excluded, p.selectors));
    CHECK_FALSE(matches(
        *p.selector,
        design_facts("plant", "vanilla", "$TYPE_FACTORY\n$WORKERS_NEEDED 175\n$CONSUMPTION steel 5\n"),
        p.selectors));
    Selector ref;
    ref.ref = "test:cycle";
    CHECK_THROWS(validate_selector(ref, {{ref.ref, ref}}, "test", {}));
    CHECK_THROWS(validate_selector(ref, {}, "test", {}));
    CHECK_THROWS(validate_selector(*p.selector, p.selectors, "other", {}));
    CHECK(selector_service().registerSelector("dll:factory", [](const MbfBuildingFacts* f) -> uint32_t {
        return f->workers == 175 && std::string_view(f->type) == "factory" ? 1u : 0u;
    }) == MBF_OK);
    ref.ref = "dll:factory";
    validate_selector(ref, {}, "test", {"dll"});
    CHECK(matches(ref, steel, {}));
}
TEST_CASE("Late startup selector registration updates provider eligibility") {
    publish_selectors({}, {{"late", design_facts("late", "vanilla", "$TYPE_FACTORY\n")}});
    CHECK_FALSE(matches_provider("late:match", "late"));
    REQUIRE(selector_service().registerSelector("late:match", [](const MbfBuildingFacts* f) -> uint32_t {
        return std::string_view(f->type) == "factory";
    }) == MBF_OK);
    CHECK(matches_provider("late:match", "late"));
    publish_selectors({}, {});
}
TEST_CASE("Behaviour bindings keep typed parameters separate") {
    const auto data = read_definitions("motor",
                                       "{\"version\":1,\"equipment\":["
                                       R"({"id":"test:a","category":"test:motor","slots":1,"behaviours":[
        {"id":"test:charge","binding":"left","parameters":{"rate":2,"enabled":true,"unit":"kWh"}},
        {"id":"test:charge","binding":"right"}]}]})",
                                       "test");
    const auto& rules = data.find("test:a")->rules;
    REQUIRE(rules.behaviours.size() == 2);
    CHECK(std::get<double>(rules.behaviours.front().parameters.at("rate")) == 2);
    CHECK(std::get<bool>(rules.behaviours.front().parameters.at("enabled")));
    CHECK(std::get<std::string>(rules.behaviours.front().parameters.at("unit")) == "kWh");
    CHECK(rules.behaviours.back().parameters.empty());
}
TEST_CASE("Footprint uses the horizontal rectangle of all model nodes") {
    std::string bounds(4 + 540, '\0');
    bounds[0] = 1;
    const float box[]{-4, -3, 1, 6, 12, 8};
    std::memcpy(bounds.data() + 4 + 516, box, sizeof(box));
    REQUIRE(design_footprint(bounds).has_value());
    CHECK(*design_footprint(bounds) == 70);
    bounds.pop_back();
    CHECK_FALSE(design_footprint(bounds));
}
} // namespace
