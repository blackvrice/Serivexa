#include <doctest/doctest.h>

#include <serivexa/binary/LegacyCodec.hpp>

#include <axiontela/serialization/ByteStream.hpp>

using namespace serivexa;
namespace legacy = serivexa::binary::legacy;

namespace {

enum class Diet : u8 { Plant = 1, Meat = 2 };

// Genesyra 컴포넌트 모양의 구조체 (필드 종류만 같다)
struct Creature {
    f32 energy = 0;
    i32 age = 0;
    u16 flags = 0;
    bool alive = false;
    Diet diet = Diet::Plant;
    axiontela::FixedString<16> species;
    std::array<i16, 2> tile{};
    axiontela::SmallVector<u8, 4> genes;
    f64 mass = 0;
    template <class A>
    void serialize(A& a) {
        a.field("energy", energy);
        a.field("age", age);
        a.field("flags", flags);
        a.field("alive", alive);
        a.field("diet", diet);
        a.field("species", species);
        a.field("tile", tile);
        a.field("genes", genes);
        a.field("mass", mass);
    }
    friend bool operator==(const Creature&, const Creature&) = default;
};

Creature sample() {
    Creature c;
    c.energy = 12.5f;
    c.age = -3;
    c.flags = 300;
    c.alive = true;
    c.diet = Diet::Meat;
    (void)c.species.assign("eco.rabbit");
    c.tile = {-1, 64};
    c.genes.push_back(1);
    c.genes.push_back(200);
    c.mass = 0.1;
    return c;
}

// 같은 값을 Axiontela ByteWriter 로 Sandbox BinaryWriteVisitor 규칙대로 직접 쓴 기대 바이트
std::vector<u8> expectedBytes(const Creature& c) {
    std::vector<u8> out;
    axiontela::ByteWriter w(out);
    w.fixed32(std::bit_cast<u32>(c.energy));
    w.varI(c.age);
    w.varU(c.flags);
    w.u8v(c.alive ? 1 : 0);
    w.varU(static_cast<u8>(c.diet));
    w.varU(c.species.size());
    w.bytes(c.species.view().data(), c.species.size());
    w.varI(c.tile[0]);
    w.varI(c.tile[1]);
    w.varU(c.genes.size());
    for (u8 g : c.genes) {
        w.varU(g);
    }
    w.fixed64(std::bit_cast<u64>(c.mass));
    return out;
}

struct Vec2 {
    f32 x = 0;
    f32 y = 0;
    friend bool operator==(const Vec2&, const Vec2&) = default;
};

struct EntityId {
    u64 raw = 0;
};

struct Holder {
    Vec2 pos;
    EntityId target;
    std::string label;
    std::vector<i64> history;
    template <class A>
    void serialize(A& a) {
        a.field("pos", pos);
        a.field("target", target);
        a.field("label", label);
        a.field("history", history);
    }
};

template <class T>
struct Single {
    T v{};
    template <class A>
    void serialize(A& a) {
        a.field("v", v);
    }
};

// 실행 시 문맥 (Genesyra EntityRefCodec 역할)
struct RefCodec {
    u64 offset = 1000;
};

} // namespace

template <>
struct serivexa::TypeAdapter<Vec2> {
    using Surrogate = std::array<f32, 2>; // Sandbox: Vec2 = f32 둘
    static Surrogate toSurrogate(const Vec2& v) { return {v.x, v.y}; }
    static Vec2 fromSurrogate(Surrogate&& s) { return {s[0], s[1]}; }
};

template <>
struct serivexa::CustomSerializer<EntityId> {
    static Status write(legacy::OutputArchive& ar, const EntityId& e) {
        const auto* refs = static_cast<const RefCodec*>(ar.userData());
        return ar.write(refs != nullptr ? e.raw + refs->offset : e.raw);
    }
    static Status read(legacy::InputArchive& ar, EntityId& e) {
        u64 w = 0;
        if (auto s = ar.read(w); !s) {
            return s;
        }
        const auto* refs = static_cast<const RefCodec*>(ar.userData());
        e.raw = refs != nullptr ? w - refs->offset : w;
        return {};
    }
};

TEST_CASE("Legacy: bytes follow the Sandbox BinaryCodec rules exactly") {
    const Creature c = sample();
    auto bytes = legacy::serialize(c);
    REQUIRE(bytes);
    CHECK(*bytes == expectedBytes(c));
    auto back = legacy::deserialize<Creature>(*bytes);
    REQUIRE_MESSAGE(back, back.error().describe());
    CHECK(*back == c);
}

TEST_CASE("Legacy: serializeTo appends like componentToBinary") {
    std::vector<u8> out = {0xEE};
    REQUIRE(legacy::serializeTo(sample(), out));
    CHECK(out.front() == 0xEE);
    CHECK(out.size() == 1 + expectedBytes(sample()).size());
}

TEST_CASE("Legacy: decode rejects what Sandbox rejects") {
    auto good = *legacy::serialize(sample());
    Creature c;
    // 남는 바이트 (atEnd)
    auto extra = good;
    extra.push_back(0);
    CHECK(legacy::deserializeInto(extra, c).error().code == SerializationErrorCode::TrailingData);
    // 잘림
    auto cut = good;
    cut.pop_back();
    CHECK(legacy::deserializeInto(cut, c).error().code == SerializationErrorCode::UnexpectedEnd);
    // bool 바이트 2
    auto badBool = good;
    badBool[4 + 1 + 2] = 2; // energy(4) age(1) flags(2) 뒤
    auto e = legacy::deserializeInto(badBool, c);
    REQUIRE(!e);
    CHECK(e.error().code == SerializationErrorCode::InvalidValue);
    CHECK(e.error().fieldPath == "/alive");
    CHECK(e.error().byteOffset == 7);
    // FixedString 용량 초과
    using Tiny = Single<axiontela::FixedString<4>>;
    std::vector<u8> longStr = {5, 'a', 'b', 'c', 'd', 'e'};
    Tiny t;
    CHECK(legacy::deserializeInto(longStr, t).error().code == SerializationErrorCode::OutOfRange);
    // SmallVector 개수 > 4096
    using Seq = Single<axiontela::SmallVector<u8, 4>>;
    std::vector<u8> many;
    axiontela::ByteWriter w(many);
    w.varU(4097);
    Seq s;
    CHECK(legacy::deserializeInto(many, s).error().code == SerializationErrorCode::LimitExceeded);
    // 정수 범위
    using Small = Single<i8>;
    std::vector<u8> big;
    axiontela::ByteWriter bw(big);
    bw.varI(200);
    Small sm;
    CHECK(legacy::deserializeInto(big, sm).error().code == SerializationErrorCode::OutOfRange);
}

TEST_CASE("Legacy: accepts overlong varints like Sandbox ByteReader") {
    using One = Single<u32>;
    One o;
    REQUIRE(legacy::deserializeInto(std::vector<u8>{0x81, 0x00}, o));
    CHECK(o.v == 1u);
}

TEST_CASE("Legacy: adapters and user context") {
    Holder h{{1.5f, 2.5f}, {7}, "lbl", {-1, 1}};
    RefCodec refs;
    legacy::Options opt;
    opt.userData = &refs;
    auto bytes = legacy::serialize(h, opt);
    REQUIRE(bytes);
    std::vector<u8> expected;
    axiontela::ByteWriter w(expected);
    w.f32le(1.5f);
    w.f32le(2.5f);
    w.varU(1007);
    w.string("lbl");
    w.varU(2);
    w.varI(-1);
    w.varI(1);
    CHECK(*bytes == expected);
    auto back = legacy::deserialize<Holder>(*bytes, opt);
    REQUIRE(back);
    CHECK(back->target.raw == 7);
    CHECK(back->pos == h.pos);
}
