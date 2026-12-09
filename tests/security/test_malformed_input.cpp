// 신뢰할 수 없는 입력: 잘린 입력 · 무작위 바이트 · 거대한 길이 주장 · 깊은 중첩이 크래시 · 과다 할당 없이 오류가 되는지
#include <doctest/doctest.h>

#include "support/RandomValue.hpp"

#include <serivexa/binary/Binary.hpp>
#include <serivexa/binary/LegacyCodec.hpp>
#include <serivexa/json/Json.hpp>

using namespace serivexa;
namespace bin = serivexa::binary;
namespace json = serivexa::json;
using serivexa::test::Rng;

namespace {

struct Doc {
    std::string name;
    std::vector<i32> values;
    std::map<std::string, f64> weights;
    std::optional<ByteBuffer> blob;
    template <class A>
    void serialize(A& a) {
        a.field("name", name);
        a.field("values", values);
        a.field("weights", weights);
        a.field("blob", blob);
    }
};

Doc sampleDoc() {
    return Doc{"doc", {1, -2, 3}, {{"a", 0.5}, {"b", -1.0}}, ByteBuffer{{1, 2, 3}}};
}

} // namespace

TEST_CASE("Security: every truncation of a valid SVXB frame is rejected") {
    auto frame = bin::serialize(sampleDoc(), bin::WriteOptions{.checksum = true});
    REQUIRE(frame);
    for (usize n = 0; n < frame->size(); ++n) {
        std::vector<u8> cut(frame->begin(), frame->begin() + static_cast<std::ptrdiff_t>(n));
        CHECK_MESSAGE(!bin::decode(cut), n);
        CHECK(!bin::deserialize<Doc>(cut));
    }
}

TEST_CASE("Security: every truncation of valid JSON is rejected") {
    auto text = json::serialize(sampleDoc(), json::WriteOptions{.indent = 2, .binary = json::BinaryPolicy::Base64String});
    REQUIRE(text);
    for (usize n = 0; n < text->size(); ++n) {
        const std::string_view cut(text->data(), n);
        auto r = json::parse(cut);
        // 앞부분이 우연히 완전한 JSON 이 될 수는 없다 (최상위가 객체)
        CHECK_MESSAGE(!r, n);
    }
}

TEST_CASE("Security: huge length claims fail before allocating") {
    const bin::ReadOptions raw{.header = false};
    // 배열 2^62 개 · 문자열 2^40 바이트 · 객체 2^50 개 주장 — 남은 바이트보다 많으면 즉시 거절
    CHECK(bin::decode(std::vector<u8>{0x09, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x40}, raw).error().code ==
          SerializationErrorCode::LimitExceeded);
    CHECK(bin::decode(std::vector<u8>{0x07, 0x80, 0x80, 0x80, 0x80, 0x80, 0x20}, raw).error().code ==
          SerializationErrorCode::LimitExceeded);
    CHECK(!bin::decode(std::vector<u8>{0x0A, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x01}, raw));
    // 헤더의 payload 길이가 실제보다 크다
    CHECK(bin::decode(std::vector<u8>{'S', 'V', 'X', 'B', 1, 0, 0, 0xFF, 0xFF, 0x03, 0x00}).error().code ==
          SerializationErrorCode::UnexpectedEnd);
}

TEST_CASE("Security: deep nesting is bounded in every decoder") {
    std::vector<u8> deep(100000, 0x09);
    for (usize i = 1; i < deep.size(); i += 2) {
        deep[i] = 0x01;
    }
    auto r = bin::decode(deep, bin::ReadOptions{.header = false});
    REQUIRE(!r);
    CHECK(r.error().code == SerializationErrorCode::LimitExceeded);

    std::string arrays(50000, '[');
    CHECK(json::parse(arrays).error().code == SerializationErrorCode::LimitExceeded);
    std::string objects;
    for (int i = 0; i < 20000; ++i) {
        objects += "{\"a\":";
    }
    CHECK(json::parse(objects).error().code == SerializationErrorCode::LimitExceeded);
}

TEST_CASE("Security: random bytes never crash the decoders") {
    Rng rng(0xBADF00D);
    for (int i = 0; i < 20000; ++i) {
        std::vector<u8> bytes(rng.below(64));
        for (u8& b : bytes) {
            b = static_cast<u8>(rng.below(4) == 0 ? rng.below(12) : rng.next());
        }
        (void)bin::decode(bytes, bin::ReadOptions{.header = false});
        (void)bin::decode(bytes);
        (void)bin::deserialize<Doc>(bytes);
        const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        (void)json::parse(text);
        (void)json::parse(text, json::ParseOptions::jsonc());
        (void)json::deserialize<Doc>(text);
    }
    CHECK(true);
}

TEST_CASE("Security: invalid UTF-8 is rejected everywhere text enters") {
    CHECK(json::parse("\"\xed\xa0\x80\"").error().code == SerializationErrorCode::InvalidUtf8); // 서로게이트
    CHECK(json::parse("\"\xf4\x90\x80\x80\"").error().code == SerializationErrorCode::InvalidUtf8); // > U+10FFFF
    CHECK(json::parse("{\"\xc0\x80\":1}").error().code == SerializationErrorCode::InvalidUtf8);      // overlong NUL
    CHECK(bin::decode(std::vector<u8>{0x07, 0x02, 0xc0, 0x80}, bin::ReadOptions{.header = false}).error().code ==
          SerializationErrorCode::InvalidUtf8);
    CHECK(bin::decode(std::vector<u8>{0x0A, 0x01, 0x01, 0xff, 0x00}, bin::ReadOptions{.header = false}).error().code ==
          SerializationErrorCode::InvalidUtf8);
    CHECK(!json::write(Value(Object{{"\xff", 1}})));
    CHECK(!bin::encode(Value(Object{{"\xff", 1}})));
}
