// Clang libFuzzer 엔트리 포인트 (SERIVEXA_ENABLE_FUZZING=ON).
// 단일 타깃에서 첫 바이트로 디코더를 선택해 JSON, SVXB, Legacy, Incremental JSON, BinaryStream, JSON Patch 를 모두 커버한다.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include <serivexa/binary/Binary.hpp>
#include <serivexa/binary/BinaryStream.hpp>
#include <serivexa/binary/LegacyCodec.hpp>
#include <serivexa/json/Json.hpp>
#include <serivexa/json/JsonStream.hpp>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size < 2) {
        return 0;
    }
    const std::uint8_t mode = data[0] % 6;
    const std::span<const serivexa::u8> payload(data + 1, size - 1);
    const std::string_view text(reinterpret_cast<const char*>(payload.data()), payload.size());

    serivexa::SerializationLimits lim;
    lim.maxDepth = 32;
    lim.maxTotalAllocation = 1 << 20;
    lim.maxInputBytes = 1 << 20;

    switch (mode) {
    case 0: {
        serivexa::json::ParseOptions opts;
        opts.serialization.limits = lim;
        (void)serivexa::json::parse(text, opts);
        break;
    }
    case 1: {
        serivexa::binary::ReadOptions opts;
        opts.serialization.limits = lim;
        (void)serivexa::binary::decode(payload, opts);
        break;
    }
    case 2: {
        serivexa::binary::ReadOptions opts;
        opts.serialization.limits = lim;
        serivexa::MemoryInputStream in(payload);
        (void)serivexa::binary::readStream(in, opts);
        break;
    }
    case 3: {
        serivexa::json::ParseOptions opts;
        opts.serialization.limits = lim;
        serivexa::json::IncrementalJsonParser inc(opts);
        const std::size_t mid = payload.size() / 2;
        if (inc.feed(payload.subspan(0, mid)) && inc.feed(payload.subspan(mid))) {
            (void)inc.finish();
        }
        break;
    }
    case 4: {
        if (auto view = serivexa::binary::BinaryValueView::fromFrame(payload)) {
            (void)view->find("key", 32);
            (void)view->at(0, 32);
        }
        break;
    }
    case 5: {
        serivexa::json::ParseOptions opts;
        opts.serialization.limits = lim;
        if (auto p = serivexa::json::parse(text, opts)) {
            serivexa::Value target = serivexa::Object{{"a", 1}};
            (void)serivexa::json::applyPatch(target, *p);
        }
        break;
    }
    default: break;
    }
    return 0;
}
