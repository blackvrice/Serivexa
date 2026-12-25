#include <doctest/doctest.h>

#include <serivexa/cbor/Cbor.hpp>

#include <cmath>
#include <limits>
#include <string>
#include <vector>

using namespace serivexa;

namespace {
struct CborSampleEntity {
    std::string id;
    i64 delta = 0;
    f64 ratio = 0.0;
    bool alive = false;
    ByteBuffer payload;

    template <class A>
    void serialize(A& a) {
        a.field("id", id);
        a.field("delta", delta);
        a.field("ratio", ratio);
        a.field("alive", alive);
        a.field("payload", payload);
    }

    friend bool operator==(const CborSampleEntity&, const CborSampleEntity&) = default;
};
} // namespace

TEST_CASE("Cbor: RFC 8949 Value roundtrip across all types") {
    Value root = Object{
        {"nullVal", nullptr},
        {"boolT", true},
        {"boolF", false},
        {"u0", u64{0}},
        {"uSmall", u64{23}},
        {"u8", u64{255}},
        {"u16", u64{65535}},
        {"u32", u64{0x12345678u}},
        {"u64", u64{0x123456789ABCDEF0ull}},
        {"iNeg1", i64{-1}},
        {"iNegLarge", i64{-1000000000000ll}},
        {"iMin", std::numeric_limits<i64>::min()},
        {"dbl", 3.141592653589793},
        {"text", "한글 UTF-8 CBOR"},
        {"bin", Bytes{0x00, 0x01, 0xFE, 0xFF}},
        {"arr", Array{Value(1), Value("two"), Value(true), Value(nullptr)}},
    };

    auto encoded = cbor::encode(root);
    REQUIRE(encoded.has_value());
    auto decoded = cbor::decode(*encoded);
    REQUIRE(decoded.has_value());
    CHECK(*decoded == root);
}

TEST_CASE("Cbor: C++ struct serialize and deserialize roundtrip") {
    CborSampleEntity src;
    src.id = "entity_42";
    src.delta = -987654321;
    src.ratio = 0.75;
    src.alive = true;
    src.payload.bytes = {0xAA, 0xBB, 0xCC};

    auto bytes = cbor::serialize(src);
    REQUIRE(bytes.has_value());
    auto dst = cbor::deserialize<CborSampleEntity>(*bytes);
    REQUIRE(dst.has_value());
    CHECK(*dst == src);
}

TEST_CASE("Cbor: security limits and malformed inputs") {
    // 빈 입력 / 잘린 입력 / 후행 바이트
    CHECK(cbor::decode({}).error().code == SerializationErrorCode::UnexpectedEnd);
    const std::vector<u8> truncated{0x65, 'a', 'b'}; // 길이 5 텍스트인데 2바이트만 있음
    CHECK(cbor::decode(truncated).error().code == SerializationErrorCode::UnexpectedEnd);

    const std::vector<u8> trailing{0x01, 0x02}; // 루트 값 1 뒤에 0x02 잔존
    CHECK(cbor::decode(trailing).error().code == SerializationErrorCode::TrailingData);

    // 깊이 제한 초과
    std::vector<u8> deep(16, 0x81); // 16중 배열
    deep.push_back(0x00);
    cbor::ReadOptions limOpts;
    limOpts.base.limits.maxDepth = 8;
    CHECK(cbor::decode(deep, limOpts).error().code == SerializationErrorCode::LimitExceeded);

    // 잘못된 UTF-8 문자열 거부
    const std::vector<u8> badUtf8{0x62, 0xFF, 0xFE};
    CHECK(cbor::decode(badUtf8).error().code == SerializationErrorCode::InvalidUtf8);

    // Non-finite float 기본 거부
    cbor::WriteOptions wopts;
    wopts.allowNonFinite = false;
    CHECK(cbor::encode(Value(std::numeric_limits<f64>::quiet_NaN()), wopts).error().code ==
          SerializationErrorCode::NonFiniteNumber);
}
