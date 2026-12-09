#pragma once
// 테스트 전용: Genesyra 컴포넌트와 같은 "필드 모양" 의 구조체 (Genesyra ECS 데이터 모델 자체는 SDK 에 들이지 않는다).
// Sandbox 의 reflect(V&, T&) 관례를 그대로 쓰고, Serivexa 쪽은 free serialize 가 reflect 를 부른다 —
// Genesyra 이전 시 컴포넌트 코드를 바꾸지 않는 경로 (docs/MIGRATION.md 3장).
//
// SERIVEXA_WITH_SANDBOX=1 이면 Sandbox 의 실제 EntityId 를 쓴다 (오라클 비교), 아니면 같은 모양의 대역.

#include <serivexa/archive/Traits.hpp>

#include <axiontela/collections/FixedString.hpp>
#include <axiontela/collections/SmallVector.hpp>
#include <axiontela/math/Vec2.hpp>

#include <array>
#include <bit>
#include <string_view>

#if SERIVEXA_WITH_SANDBOX
#include "core/ecs/EntityId.hpp"
#endif

namespace genesyra_like {

using serivexa::f32;
using serivexa::f64;
using serivexa::i16;
using serivexa::i32;
using serivexa::i64;
using serivexa::i8;
using serivexa::u16;
using serivexa::u32;
using serivexa::u64;
using serivexa::u8;
using serivexa::usize;

#if SERIVEXA_WITH_SANDBOX
using EntityRef = sbx::ecs::EntityId;
#else
struct EntityRef {
    u64 raw = ~0ull;
    friend bool operator==(const EntityRef&, const EntityRef&) = default;
};
#endif

enum class Diet : u8 { Plant = 0, Meat = 1, Omni = 2 };
enum class Mood : i16 { Calm = -1, Neutral = 0, Angry = 3 };

struct Body {
    axiontela::Vec2 pos;
    axiontela::Vec2 vel;
    f32 radius = 0.5f;
    f64 mass = 1.0;
    axiontela::Vec2i tile;
};

template <class V>
void reflect(V& v, Body& b) {
    v.field("pos", b.pos);
    v.field("vel", b.vel);
    v.field("radius", b.radius);
    v.field("mass", b.mass);
    v.field("tile", b.tile);
}

struct Genome {
    axiontela::FixedString<32> species;
    axiontela::SmallVector<u8, 8> genes;
    std::array<i16, 3> traits{};
    bool fertile = false;
    Diet diet = Diet::Plant;
    Mood mood = Mood::Neutral;
    u64 seed = 0;
    i64 bornTick = 0;
    u32 flags = 0;
    i8 temper = 0;
    u16 generation = 0;
    EntityRef parent;
    axiontela::SmallVector<axiontela::Vec2, 4> path;
};

template <class V>
void reflect(V& v, Genome& g) {
    v.field("species", g.species);
    v.field("genes", g.genes);
    v.field("traits", g.traits);
    v.field("fertile", g.fertile);
    v.field("diet", g.diet);
    v.field("mood", g.mood);
    v.field("seed", g.seed);
    v.field("bornTick", g.bornTick);
    v.field("flags", g.flags);
    v.field("temper", g.temper);
    v.field("generation", g.generation);
    v.field("parent", g.parent);
    v.field("path", g.path);
}

// Serivexa: 같은 reflect 로 직렬화 (OutputArchive / InputArchive 의 field(name, value) 가 Visitor 모양과 같다)
template <class A>
void serialize(A& ar, Body& b) {
    reflect(ar, b);
}
template <class A>
void serialize(A& ar, Genome& g) {
    reflect(ar, g);
}

// 결정적 샘플 (golden 바이트 · 문서 예제의 기준)
inline Body sampleBody() {
    Body b;
    b.pos = {12.5f, -3.25f};
    b.vel = {0.1f, 0.0f};
    b.radius = 0.75f;
    b.mass = 2.0 / 3.0;
    b.tile = {-7, 300};
    return b;
}

inline Genome sampleGenome() {
    Genome g;
    (void)g.species.assign("eco.rabbit");
    g.genes.push_back(3);
    g.genes.push_back(200);
    g.genes.push_back(0);
    g.traits = {-129, 0, 64};
    g.fertile = true;
    g.diet = Diet::Omni;
    g.mood = Mood::Calm;
    g.seed = 0xDEADBEEFCAFEF00Dull;
    g.bornTick = -1;
    g.flags = 0x80000001u;
    g.temper = -128;
    g.generation = 65535;
    g.parent.raw = (u64{5} << 32) | 42u;
    g.path.push_back({1.0f, 2.0f});
    g.path.push_back({-0.5f, 1e-3f});
    return g;
}

} // namespace genesyra_like

// Sandbox 의 와이어 규칙: Vec2 = f32 둘 · Vec2i = 부호 정수 둘 · EntityId = raw u64 (JSON 도 같은 모양)
template <>
struct serivexa::TypeAdapter<axiontela::Vec2> {
    using Surrogate = std::array<f32, 2>;
    static Surrogate toSurrogate(const axiontela::Vec2& v) { return {v.x, v.y}; }
    static axiontela::Vec2 fromSurrogate(Surrogate&& s) { return {s[0], s[1]}; }
};

template <>
struct serivexa::TypeAdapter<axiontela::Vec2i> {
    using Surrogate = std::array<i32, 2>;
    static Surrogate toSurrogate(const axiontela::Vec2i& v) { return {v.x, v.y}; }
    static axiontela::Vec2i fromSurrogate(Surrogate&& s) { return {s[0], s[1]}; }
};

template <>
struct serivexa::TypeAdapter<genesyra_like::EntityRef> {
    using Surrogate = u64;
    static Surrogate toSurrogate(const genesyra_like::EntityRef& e) { return e.raw; }
    static genesyra_like::EntityRef fromSurrogate(Surrogate&& raw) {
        genesyra_like::EntityRef e;
        e.raw = raw;
        return e;
    }
};
