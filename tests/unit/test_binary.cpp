#include <doctest/doctest.h>

#include <serivexa/binary/Binary.hpp>

#include <cmath>

using namespace serivexa;
namespace bin = serivexa::binary;

namespace {

struct Player {
    u64 id = 0;
    std::string name;
    i32 level = 0;
    template <class A>
    void serialize(A& a) {
        a.field("id", id);
        a.field("name", name);
        a.field("level", level);
    }
    friend bool operator==(const Player&, const Player&) = default;
};

struct Mixed {
    f32 ratio = 0;
    std::optional<std::string> nick;
    ByteBuffer blob;
    std::vector<Player> party;
    template <class A>
    void serialize(A& a) {
        a.field("ratio", ratio);
        a.field("nick", nick);
        a.field("blob", blob);
        a.field("party", party);
    }
    friend bool operator==(const Mixed&, const Mixed&) = default;
};

std::vector<u8> payloadOnly(const Value& v) {
    auto r = bin::encode(v, bin::WriteOptions{.header = false});
    REQUIRE(r);
    return *r;
}

} // namespace

TEST_CASE("Binary: endian helpers and zigzag") {
    u8 buf[8] = {};
    bin::storeBE<u32>(buf, 0x01020304);
    CHECK(buf[0] == 1);
    CHECK(buf[3] == 4);
    CHECK(bin::loadBE<u32>(buf) == 0x01020304u);
    CHECK(bin::loadLE<u32>(buf) == 0x04030201u);
    bin::store<u16>(buf, 0xABCD, Endian::Little);
    CHECK(buf[0] == 0xCD);
    CHECK(bin::load<u16>(buf, Endian::Big) == 0xCDAB);
    CHECK(bin::zigzagEncode(0) == 0);
    CHECK(bin::zigzagEncode(-1) == 1);
    CHECK(bin::zigzagEncode(1) == 2);
    CHECK(bin::zigzagDecode(bin::zigzagEncode(std::numeric_limits<i64>::min())) == std::numeric_limits<i64>::min());
    CHECK(bin::varintSize(0) == 1);
    CHECK(bin::varintSize(127) == 1);
    CHECK(bin::varintSize(128) == 2);
    CHECK(bin::varintSize(~u64{0}) == 10);
}

TEST_CASE("Binary: frozen payload bytes for each tag") {
    CHECK(payloadOnly(Value()) == std::vector<u8>{0x00});
    CHECK(payloadOnly(Value(false)) == std::vector<u8>{0x01});
    CHECK(payloadOnly(Value(true)) == std::vector<u8>{0x02});
    CHECK(payloadOnly(Value(-1)) == std::vector<u8>{0x03, 0x00});
    CHECK(payloadOnly(Value(-129)) == std::vector<u8>{0x03, 0x80, 0x01});
    CHECK(payloadOnly(Value(300)) == std::vector<u8>{0x04, 0xAC, 0x02}); // 0 이상의 Int 도 UInt 태그 (정규형)
    CHECK(payloadOnly(Value(300u)) == std::vector<u8>{0x04, 0xAC, 0x02});
    CHECK(payloadOnly(Value(1.0)) == std::vector<u8>{0x05, 0, 0, 0, 0, 0, 0, 0xF0, 0x3F});
    CHECK(payloadOnly(Value("hi")) == std::vector<u8>{0x07, 0x02, 'h', 'i'});
    CHECK(payloadOnly(Value::binary(std::vector<u8>{9})) == std::vector<u8>{0x08, 0x01, 0x09});
    CHECK(payloadOnly(Value(Array{1, Value()})) == std::vector<u8>{0x09, 0x02, 0x04, 0x01, 0x00});
    CHECK(payloadOnly(Value(Object{{"a", true}})) == std::vector<u8>{0x0A, 0x01, 0x01, 'a', 0x02});
    CHECK(payloadOnly(Value(std::numeric_limits<i64>::min())) ==
          std::vector<u8>{0x03, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F});
}

TEST_CASE("Binary: frozen frame header") {
    auto r = bin::encode(Value(true), bin::WriteOptions{.checksum = true, .dataVersion = DataVersion{3}});
    REQUIRE(r);
    // "SVXB" | v1 | flags 1 | dataVersion 3 | len 1 | 02 | fnv1a64({02}) LE
    const u64 h = axiontela::fnv1a64(std::span<const u8>(std::vector<u8>{0x02}));
    std::vector<u8> expected = {'S', 'V', 'X', 'B', 1, 1, 3, 1, 2};
    for (int i = 0; i < 8; ++i) {
        expected.push_back(static_cast<u8>(h >> (8 * i)));
    }
    CHECK(*r == expected);
    auto hdr = bin::readHeader(*r);
    REQUIRE(hdr);
    CHECK(hdr->dataVersion == DataVersion{3});
    CHECK(hdr->payloadSize == 1);
    auto d = bin::decode(*r);
    REQUIRE(d);
    CHECK(d->value == Value(true));
    CHECK(d->dataVersion == DataVersion{3});
}

TEST_CASE("Binary: Value round-trip preserves every type") {
    Value v = Object{{"null", nullptr},
                     {"t", true},
                     {"neg", std::numeric_limits<i64>::min()},
                     {"big", std::numeric_limits<u64>::max()},
                     {"pi", 3.141592653589793},
                     {"nan", std::numeric_limits<f64>::quiet_NaN()},
                     {"text", "\xed\x95\x9c"},
                     {"bytes", Value::binary(std::vector<u8>{0, 255})},
                     {"nested", Array{Array{}, Object{}}}};
    auto bytes = bin::encode(v);
    REQUIRE(bytes);
    auto back = bin::decode(*bytes);
    REQUIRE_MESSAGE(back, back.error().describe());
    CHECK(std::isnan(*back->value["nan"].getFloat()));
    back->value.getObject()->erase("nan");
    v.getObject()->erase("nan");
    CHECK(back->value == v);
}

TEST_CASE("Binary: object serialize/deserialize API") {
    Player p{1, "Player", 10};
    auto data = bin::serialize(p);
    REQUIRE(data);
    auto restored = bin::deserialize<Player>(*data);
    REQUIRE(restored);
    CHECK(*restored == p);

    Mixed m{0.1f, std::string("nick"), ByteBuffer{{1, 2, 3}}, {Player{2, "b", 3}}};
    auto md = bin::serialize(m, bin::WriteOptions{.checksum = true});
    REQUIRE(md);
    auto mb = bin::deserialize<Mixed>(*md, bin::ReadOptions{.requireChecksum = true});
    REQUIRE_MESSAGE(mb, mb.error().describe());
    CHECK(*mb == m); // f32 는 F32 태그로 비트 그대로
}

TEST_CASE("Binary: deterministic mode sorts keys and is byte-stable") {
    Value a = Object{{"b", 1}, {"a", Object{{"z", 1}, {"y", 2}}}};
    Value b = Object{{"a", Object{{"y", 2}, {"z", 1}}}, {"b", 1}};
    bin::WriteOptions det;
    det.serialization.deterministic = true;
    auto ea = bin::encode(a, det);
    auto eb = bin::encode(b, det);
    REQUIRE(ea);
    REQUIRE(eb);
    CHECK(*ea == *eb);
    CHECK(*bin::encode(a) != *bin::encode(b)); // 기본은 삽입 순서
    auto p1 = bin::serialize(Player{1, "x", 2}, det);
    auto p2 = bin::serialize(Player{1, "x", 2}, det);
    CHECK(*p1 == *p2);
}

TEST_CASE("Binary: header validation") {
    auto good = *bin::encode(Value(1));
    CHECK(bin::decode(std::vector<u8>{'X', 'V', 'X', 'B'}).error().code == SerializationErrorCode::InvalidHeader);
    auto badVersion = good;
    badVersion[4] = 2;
    CHECK(bin::decode(badVersion).error().code == SerializationErrorCode::VersionMismatch);
    auto badFlags = good;
    badFlags[5] = 0x80;
    CHECK(bin::decode(badFlags).error().code == SerializationErrorCode::InvalidHeader);
    auto trailing = good;
    trailing.push_back(0);
    CHECK(bin::decode(trailing).error().code == SerializationErrorCode::TrailingData);
    auto truncated = good;
    truncated.pop_back();
    CHECK(bin::decode(truncated).error().code == SerializationErrorCode::UnexpectedEnd);
    CHECK(bin::decode(good, bin::ReadOptions{.requireChecksum = true}).error().code ==
          SerializationErrorCode::InvalidHeader);
    auto withSum = *bin::encode(Value(1), bin::WriteOptions{.checksum = true});
    withSum[8] ^= 1; // payload 의 varint 를 바꾼다
    CHECK(bin::decode(withSum).error().code == SerializationErrorCode::ChecksumMismatch);
}

TEST_CASE("Binary: payload strictness") {
    const bin::ReadOptions raw{.header = false};
    CHECK(bin::decode(std::vector<u8>{0x04, 0x80, 0x00}, raw).error().code == SerializationErrorCode::InvalidValue);
    CHECK(bin::decode(std::vector<u8>{0x0B}, raw).error().code == SerializationErrorCode::InvalidValue);
    CHECK(bin::decode(std::vector<u8>{0x07, 0x01, 0xFF}, raw).error().code == SerializationErrorCode::InvalidUtf8);
    CHECK(bin::decode(std::vector<u8>{0x0A, 0x02, 0x01, 'a', 0x00, 0x01, 'a', 0x00}, raw).error().code ==
          SerializationErrorCode::DuplicateKey);
    CHECK(bin::decode(std::vector<u8>{0x09, 0x05, 0x00}, raw).error().code == SerializationErrorCode::UnexpectedEnd);
    CHECK(bin::decode(std::vector<u8>{0x07, 0x7F}, raw).error().code == SerializationErrorCode::UnexpectedEnd);
    CHECK(bin::decode(std::vector<u8>{0x03, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01}, raw)
              .error()
              .code == SerializationErrorCode::OutOfRange);
    auto err = bin::decode(std::vector<u8>{0x09, 0x02, 0x00, 0x0C}, raw);
    REQUIRE(!err);
    CHECK(err.error().byteOffset == 3);
    CHECK(err.error().fieldPath == "/1");
}

TEST_CASE("Binary: writer validates strings and limits") {
    auto bad = bin::encode(Value(std::string("\xff")));
    CHECK(bad.error().code == SerializationErrorCode::InvalidUtf8);
    bin::WriteOptions tiny;
    tiny.serialization.limits.maxOutputBytes = 4;
    CHECK(bin::encode(Value("a long string"), tiny).error().code == SerializationErrorCode::LimitExceeded);
}
