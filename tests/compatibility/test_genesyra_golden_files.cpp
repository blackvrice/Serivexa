// Genesyra (Sandbox) 가 커밋한 실제 golden JSON (tests/golden/*.json, nlohmann dump(2) + 줄바꿈) 을 읽고 다시 써서
// 바이트 단위로 같은지 본다. 원본: github.com/blackvrice/Sandbox 1157d83 의 tests/golden/ (tests/data/genesyra/README.md).
#include <doctest/doctest.h>

#include <serivexa/json/Json.hpp>

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace serivexa;
namespace json = serivexa::json;

namespace {

std::string readFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(in, p.string());
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::vector<std::filesystem::path> goldenFiles() {
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(std::filesystem::path(SERIVEXA_TEST_DATA_DIR) / "genesyra")) {
        if (e.path().extension() == ".json") {
            files.push_back(e.path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

} // namespace

TEST_CASE("Genesyra golden files: read and rewrite byte-identically") {
    const auto files = goldenFiles();
    REQUIRE(files.size() == 4);
    for (const auto& path : files) {
        CAPTURE(path.filename().string());
        const std::string original = readFile(path);
        json::ParseOptions opt;
        opt.serialization.source = path.filename().string();
        auto doc = json::parse(original, opt);
        REQUIRE_MESSAGE(doc, doc.error().describe());
        auto rewritten = json::write(*doc, json::WriteOptions{.indent = 2, .sortKeys = true});
        REQUIRE(rewritten);
        CHECK(*rewritten + "\n" == original);
        // 정렬 없이도 같다 (파일이 이미 정렬된 키 순서 — 해석은 입력 순서를 보존한다)
        CHECK(*json::write(*doc, json::WriteOptions{.indent = 2}) + "\n" == original);
        CHECK(nlohmann::json::parse(original).dump(2) + "\n" == original);
    }
}

TEST_CASE("Genesyra golden files: structure is reachable through the DOM") {
    for (const auto& path : goldenFiles()) {
        CAPTURE(path.filename().string());
        auto doc = json::parse(readFile(path));
        REQUIRE(doc);
        const Value* entries = doc->find("entries");
        REQUIRE(entries != nullptr);
        REQUIRE(entries->isObject());
        for (const auto& [platform, entry] : *entries->getObject()) {
            CAPTURE(platform);
            CHECK(entry["hashes"].isObject());
            for (const auto& [tick, hash] : *entry["hashes"].getObject()) {
                CHECK(json::parseArrayIndex(tick).has_value());
                REQUIRE(hash.isString());
                CHECK(hash.asString()->starts_with("0x"));
            }
        }
    }
}
