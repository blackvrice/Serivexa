// Quickstart: 구조체 ↔ SVXB 바이너리 (체크섬 · 데이터 버전) 와 Genesyra 호환 legacy 코덱
#include <serivexa/binary/Binary.hpp>
#include <serivexa/binary/LegacyCodec.hpp>

#include <cstdio>
#include <string>
#include <vector>

struct Transform {
    float x = 0;
    float y = 0;
    float angle = 0;
    std::string layer;

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("x", x);
        ar.field("y", y);
        ar.field("angle", angle);
        ar.field("layer", layer);
    }
};

int main() {
    namespace bin = serivexa::binary;
    const Transform t{1.5f, -2.0f, 0.25f, "world"};

    // SVXB: 자기 기술 형식 (필드 이름 · 타입 태그), 헤더 + 선택적 FNV-1a64 체크섬
    bin::WriteOptions w;
    w.checksum = true;
    w.dataVersion = serivexa::DataVersion{2};
    auto frame = bin::serialize(t, w);
    if (!frame) {
        std::fprintf(stderr, "%s\n", frame.error().describe().c_str());
        return 1;
    }
    auto header = bin::readHeader(*frame);
    auto back = bin::deserialize<Transform>(*frame);
    if (!header || !back || back->layer != "world") {
        return 1;
    }
    std::printf("SVXB: %zu bytes, data version %u\n", frame->size(), static_cast<unsigned>(header->dataVersion.value));

    // legacy: Genesyra BinaryCodec 와 같은 바이트 (스키마 없음 · 필드 순서대로 · 이름 없음)
    auto compact = bin::legacy::serialize(t);
    if (!compact) {
        return 1;
    }
    std::printf("legacy: %zu bytes\n", compact->size());

    // 손상된 입력은 예외 없이 오류
    auto corrupted = *frame;
    corrupted[10] ^= 0xFF;
    auto err = bin::deserialize<Transform>(corrupted);
    std::printf("corrupted frame: %s\n", err ? "accepted?!" : err.error().describe().c_str());
    return err ? 1 : 0;
}
