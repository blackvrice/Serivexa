// Quickstart: 구조체 ↔ JSON (docs/QUICKSTART.md 와 같은 코드)
#include <serivexa/json/Json.hpp>

#include <cstdio>
#include <optional>
#include <string>
#include <vector>

struct Player {
    std::uint64_t id = 0;
    std::string name;
    int level = 1;
    std::optional<std::string> guild; // 없으면 null
    std::vector<std::string> inventory;

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("id", id);
        ar.field("name", name);
        ar.field("level", level);
        ar.field("guild", guild);
        ar.fieldOr("inventory", inventory, std::vector<std::string>{}); // 입력에 없으면 기본값
    }
};

int main() {
    namespace json = serivexa::json;

    const Player player{1, "Player", 10, std::nullopt, {"sword", "potion"}};
    auto text = json::serialize(player, json::WriteOptions{.indent = 2});
    if (!text) {
        std::fprintf(stderr, "%s\n", text.error().describe().c_str());
        return 1;
    }
    std::printf("%s\n", text->c_str());

    auto restored = json::deserialize<Player>(*text);
    if (!restored || restored->name != "Player") {
        return 1;
    }

    // 신뢰할 수 없는 입력: 오류는 위치 (줄:열) 와 필드 경로 (JSON Pointer) 를 담는다
    json::ParseOptions options;
    options.serialization.source = "player.json";
    auto bad = json::deserialize<Player>(R"({"id": 1, "name": "x", "level": "ten", "guild": null})", options);
    if (bad) {
        return 1;
    }
    std::printf("expected error: %s\n", bad.error().describe().c_str());
    return 0;
}
