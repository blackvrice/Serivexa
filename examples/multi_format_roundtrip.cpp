// Serivexa v1.0.0 예제: 단일 타입 매핑으로 JSON, SVXB, CBOR 3종 포맷 왕복 + JSON Schema + 호환성 분석
#include <cstdio>
#include <string>
#include <vector>

#include <serivexa/archive/SchemaRegistry.hpp>
#include <serivexa/base/FormatCapabilities.hpp>
#include <serivexa/binary/Binary.hpp>
#include <serivexa/cbor/Cbor.hpp>
#include <serivexa/json/Json.hpp>
#include <serivexa/json/JsonSchema.hpp>

struct PlayerProfile {
    std::string name;
    serivexa::i32 level = 1;
    serivexa::f64 score = 0.0;
    std::vector<std::string> tags;

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("name", name, serivexa::FieldOptions{.required = true});
        ar.field("level", level);
        ar.field("score", score);
        ar.field("tags", tags);
    }

    friend bool operator==(const PlayerProfile&, const PlayerProfile&) = default;
};

int main() {
    const PlayerProfile original{"Archer", 42, 1234.5, {"guild", "beta"}};

    // 1. JSON 왕복
    auto jsonText = serivexa::json::serialize(original);
    if (!jsonText) return 1;
    auto fromJson = serivexa::json::deserialize<PlayerProfile>(*jsonText);
    if (!fromJson || *fromJson != original) return 2;

    // 2. SVXB 바이너리 왕복 + 자동 감지
    auto svxbBytes = serivexa::binary::serialize(original);
    if (!svxbBytes) return 3;
    if (serivexa::detectFormat(*svxbBytes) != serivexa::FormatKind::Svxb) return 4;
    auto fromSvxb = serivexa::binary::deserialize<PlayerProfile>(*svxbBytes);
    if (!fromSvxb || *fromSvxb != original) return 5;

    // 3. CBOR 왕복
    auto cborBytes = serivexa::cbor::serialize(original);
    if (!cborBytes) return 6;
    auto fromCbor = serivexa::cbor::deserialize<PlayerProfile>(*cborBytes);
    if (!fromCbor || *fromCbor != original) return 7;

    // 4. SchemaRegistry + JSON Schema 출력
    serivexa::SchemaRegistry reg;
    if (!reg.registerDescribedType<PlayerProfile>("PlayerProfile", 1)) return 8;
    const auto schema = serivexa::json::jsonSchemaForType<PlayerProfile>("PlayerProfile");
    if (!schema.isObject()) return 9;

    std::printf("multi_format_roundtrip OK: json=%zu B, svxb=%zu B, cbor=%zu B\n",
                jsonText->size(), svxbBytes->size(), cborBytes->size());
    return 0;
}
