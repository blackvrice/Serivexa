// Serivexa::Core (모든 모듈) 를 링크한 소비자: 같은 객체를 JSON 과 SVXB 로 왕복
#include <serivexa/binary/Binary.hpp>
#include <serivexa/json/Json.hpp>

#include <cstdio>
#include <map>
#include <string>

struct Inventory {
    std::map<std::string, unsigned> items;
    float weight = 0.0f;

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("items", items);
        ar.field("weight", weight);
    }
};

int main() {
    const Inventory in{{{"apple", 3}, {"rope", 1}}, 4.5f};
    auto bytes = serivexa::binary::serialize(in, serivexa::binary::WriteOptions{.checksum = true});
    if (!bytes) {
        return 1;
    }
    auto back = serivexa::binary::deserialize<Inventory>(*bytes);
    if (!back || back->items != in.items || back->weight != in.weight) {
        std::puts("binary round trip failed");
        return 1;
    }
    auto json = serivexa::json::serialize(*back, serivexa::json::WriteOptions{.indent = 2});
    if (!json) {
        return 1;
    }
    auto doc = serivexa::json::parse(*json);
    if (!doc || (*doc)["items"]["apple"].asUInt().value_or(0) != 3) {
        std::puts("json failed");
        return 1;
    }
    std::printf("SVXB %zu bytes, JSON:\n%s\n", bytes->size(), json->c_str());
    return 0;
}
