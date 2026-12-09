#include <doctest/doctest.h>

#include <serivexa/archive/FieldDescriptor.hpp>
#include <serivexa/archive/ValueArchive.hpp>

#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <variant>

using namespace serivexa;

namespace {

struct Player {
    u64 id = 0;
    std::string name;
    i32 level = 0;

    template <class Archive>
    void serialize(Archive& archive) {
        archive.field("id", id);
        archive.field("name", name);
        archive.field("level", level);
    }
    friend bool operator==(const Player&, const Player&) = default;
};

enum class Color : u8 { Red = 1, Green = 2 };

struct Everything {
    bool flag = false;
    i8 small = 0;
    u16 medium = 0;
    i64 big = 0;
    f32 ratio = 0;
    f64 precise = 0;
    Color color = Color::Red;
    std::string text;
    axiontela::FixedString<8> code;
    std::vector<i32> list;
    axiontela::SmallVector<u8, 4> bytesAsInts;
    std::array<i16, 3> triple{};
    std::map<std::string, i32> scores;
    std::unordered_map<std::string, i32> hashed;
    std::map<i32, std::string> byNumber;
    std::set<std::string> tags;
    std::optional<i32> maybe;
    std::optional<i32> nothing;
    std::variant<i32, std::string> either;
    std::pair<i32, std::string> pair;
    std::tuple<bool, i32, std::string> tuple;
    ByteBuffer blob;
    std::vector<Player> players;

    template <class A>
    void serialize(A& a) {
        a.field("flag", flag);
        a.field("small", small);
        a.field("medium", medium);
        a.field("big", big);
        a.field("ratio", ratio);
        a.field("precise", precise);
        a.field("color", color);
        a.field("text", text);
        a.field("code", code);
        a.field("list", list);
        a.field("bytesAsInts", bytesAsInts);
        a.field("triple", triple);
        a.field("scores", scores);
        a.field("hashed", hashed);
        a.field("byNumber", byNumber);
        a.field("tags", tags);
        a.field("maybe", maybe);
        a.field("nothing", nothing);
        a.field("either", either);
        a.field("pair", pair);
        a.field("tuple", tuple);
        a.field("blob", blob);
        a.field("players", players);
    }
    friend bool operator==(const Everything&, const Everything&) = default;
};

Everything makeEverything() {
    Everything e;
    e.flag = true;
    e.small = -5;
    e.medium = 65535;
    e.big = std::numeric_limits<i64>::min();
    e.ratio = 0.1f;
    e.precise = 3.141592653589793;
    e.color = Color::Green;
    e.text = "\xed\x95\x9c\xea\xb8\x80";
    (void)e.code.assign("eco.rab");
    e.list = {1, -2, 3};
    e.bytesAsInts.push_back(200);
    e.triple = {1, 2, 3};
    e.scores = {{"b", 2}, {"a", 1}};
    e.hashed = {{"z", 26}, {"y", 25}, {"x", 24}};
    e.byNumber = {{3, "three"}, {1, "one"}};
    e.tags = {"t1", "t0"};
    e.maybe = 42;
    e.either = std::string("right");
    e.pair = {7, "seven"};
    e.tuple = {true, 9, "nine"};
    e.blob.bytes = {0, 255, 1};
    e.players = {Player{1, "A", 3}, Player{2, "B", 4}};
    return e;
}

struct Vec2 {
    f32 x = 0;
    f32 y = 0;
    friend bool operator==(const Vec2&, const Vec2&) = default;
};

struct Celsius {
    f64 degrees = 0;
};

struct Shape {
    Vec2 position;
    Celsius temperature;
    template <class A>
    void serialize(A& a) {
        a.field("position", position);
        a.field("temperature", temperature);
    }
};

struct Config {
    i32 width = 640;
    i32 height = 480;
    std::string title = "untitled";
    template <class A>
    void serialize(A& a) {
        a.field("width", width);
        a.field("height", height, FieldOptions{.optional = true});
        a.fieldOr("title", title, "default-title");
    }
};

struct Borrowed {
    std::string_view name;
    template <class A>
    void serialize(A& a) {
        a.field("name", name);
    }
};

struct Team {
    std::vector<Player> players;
    template <class A>
    void serialize(A& a) {
        a.field("players", players);
    }
};

// 자유 함수 serialize (ADL)
struct Free {
    i32 v = 0;
};
template <class A>
void serialize(A& a, Free& f) {
    a.field("v", f.v);
}

} // namespace

// Vec2 = [x, y] (대리 타입)
template <>
struct serivexa::TypeAdapter<Vec2> {
    using Surrogate = std::array<f32, 2>;
    static Surrogate toSurrogate(const Vec2& v) { return {v.x, v.y}; }
    static Vec2 fromSurrogate(Surrogate&& s) { return {s[0], s[1]}; }
};

// Celsius — 사용자 정의 serializer (값 검증 포함)
template <>
struct serivexa::CustomSerializer<Celsius> {
    template <class Ar>
    static Status write(Ar& ar, const Celsius& c) {
        return ar.write(c.degrees);
    }
    template <class Ar>
    static Status read(Ar& ar, Celsius& c) {
        if (auto s = ar.read(c.degrees); !s) {
            return s;
        }
        if (c.degrees < -273.15) {
            return makeError(SerializationErrorCode::InvalidValue, "below absolute zero");
        }
        return {};
    }
};

TEST_CASE("Archive: struct to Value matches the documented representation") {
    auto v = toValue(Player{1, "Player", 10});
    REQUIRE(v);
    CHECK(*(*v)["id"].asUInt() == 1);
    CHECK(*(*v)["name"].asString() == "Player");
    CHECK(*(*v)["level"].asInt() == 10);
    CHECK(v->getObject()->at(0).first == "id"); // 선언 순서
    auto back = fromValue<Player>(*v);
    REQUIRE(back);
    CHECK(*back == Player{1, "Player", 10});
}

TEST_CASE("Archive: all standard types round-trip through Value") {
    const Everything e = makeEverything();
    auto v = toValue(e);
    REQUIRE(v);
    CHECK((*v)["color"] == Value(2));
    CHECK((*v)["nothing"].isNull());
    CHECK((*v)["either"][0] == Value(1)); // 인덱스
    CHECK((*v)["either"][1] == Value("right"));
    CHECK((*v)["byNumber"][0][1] == Value("one"));
    CHECK((*v)["blob"].isBinary());
    CHECK((*v)["bytesAsInts"].isArray()); // u8 컨테이너는 정수 배열
    const Object* hashed = (*v)["hashed"].getObject();
    REQUIRE(hashed != nullptr);
    CHECK(hashed->at(0).first == "x"); // unordered_map 은 키 정렬
    CHECK(hashed->at(2).first == "z");
    auto back = fromValue<Everything>(*v);
    REQUIRE_MESSAGE(back, back.error().describe());
    CHECK(*back == e);
}

TEST_CASE("Archive: type adapters and custom serializers") {
    Shape s{{1.5f, -2.0f}, {21.5}};
    auto v = toValue(s);
    REQUIRE(v);
    CHECK((*v)["position"][0] == Value(1.5));
    CHECK((*v)["temperature"] == Value(21.5));
    auto back = fromValue<Shape>(*v);
    REQUIRE(back);
    CHECK(back->position == s.position);
    Value bad = Object{{"position", Array{0.0, 0.0}}, {"temperature", -300.0}};
    auto err = fromValue<Shape>(bad);
    REQUIRE(!err);
    CHECK(err.error().code == SerializationErrorCode::InvalidValue);
    CHECK(err.error().fieldPath == "/temperature");
    auto f = fromValue<Free>(Value(Object{{"v", 3}}));
    REQUIRE(f);
    CHECK(f->v == 3);
}

TEST_CASE("Archive: errors carry the field path") {
    Value v = Object{{"players", Array{Value(Object{{"id", 1}, {"name", "a"}, {"level", 1}}),
                                       Value(Object{{"id", 2}, {"name", 5}, {"level", 1}})}}};
    auto r = fromValue<Team>(v);
    REQUIRE(!r);
    CHECK(r.error().code == SerializationErrorCode::TypeMismatch);
    CHECK(r.error().fieldPath == "/players/1/name");
}

TEST_CASE("Archive: integer range and float policies") {
    Value tooBig = Object{{"id", 1}, {"name", "x"}, {"level", u64{1} << 40}};
    auto r = fromValue<Player>(tooBig);
    REQUIRE(!r);
    CHECK(r.error().code == SerializationErrorCode::OutOfRange);
    CHECK(r.error().fieldPath == "/level");
    Value floaty = Object{{"id", 1}, {"name", "x"}, {"level", 10.0}};
    CHECK(fromValue<Player>(floaty).error().code == SerializationErrorCode::TypeMismatch);
    Value negative = Object{{"id", -1}, {"name", "x"}, {"level", 1}};
    CHECK(fromValue<Player>(negative).error().code == SerializationErrorCode::OutOfRange);

    f32 out = 0;
    CHECK(fromValue(Value(1e39), out).error().code == SerializationErrorCode::OutOfRange);
    CHECK(fromValue(Value(i64{16777217}), out).error().code == SerializationErrorCode::PrecisionLoss);
    CHECK(fromValue(Value(16777216), out));
    f64 d = 0;
    CHECK(fromValue(Value(i64{1} << 54), d).error().code == SerializationErrorCode::PrecisionLoss);
    CHECK(fromValue(Value(std::numeric_limits<f64>::infinity()), out));
    CHECK(std::isinf(out));
}

TEST_CASE("Archive: missing and unknown field policies") {
    Value partial = Object{{"width", 800}};
    Config c;
    auto strict = fromValue(partial, c);
    CHECK(strict); // height optional, title fieldOr
    CHECK(c.width == 800);
    CHECK(c.height == 480);
    CHECK(c.title == "default-title");

    auto missing = fromValue<Player>(Value(Object{{"id", 1}, {"name", "x"}}));
    REQUIRE(!missing);
    CHECK(missing.error().code == SerializationErrorCode::MissingField);
    CHECK(missing.error().fieldPath == "/level");

    SerializationOptions keep;
    keep.missingFields = MissingFieldPolicy::KeepDefault;
    auto kept = fromValue<Player>(Value(Object{{"id", 1}, {"name", "x"}}), keep);
    REQUIRE(kept);
    CHECK(kept->level == 0);

    Value extra = Object{{"id", 1}, {"name", "x"}, {"level", 2}, {"bonus", true}};
    auto unknown = fromValue<Player>(extra);
    REQUIRE(!unknown);
    CHECK(unknown.error().code == SerializationErrorCode::UnknownField);
    CHECK(unknown.error().fieldPath == "/bonus");
    SerializationOptions ignore;
    ignore.unknownFields = UnknownFieldPolicy::Ignore;
    CHECK(fromValue<Player>(extra, ignore));
}

TEST_CASE("Archive: containers validate shape") {
    std::array<i32, 3> a{};
    CHECK(fromValue(Value(Array{1, 2}), a).error().code == SerializationErrorCode::TypeMismatch);
    std::variant<i32, bool> var;
    CHECK(fromValue(Value(Array{5, true}), var).error().code == SerializationErrorCode::InvalidValue);
    CHECK(fromValue(Value(Array{1, true}), var));
    CHECK(std::get<bool>(var));
    std::set<i32> s;
    CHECK(fromValue(Value(Array{1, 1}), s).error().code == SerializationErrorCode::InvalidValue);
    axiontela::FixedString<4> fs;
    CHECK(fromValue(Value("toolong"), fs).error().code == SerializationErrorCode::OutOfRange);
    std::vector<i32> big;
    SerializationOptions tiny;
    tiny.limits.maxTotalAllocation = 8;
    CHECK(fromValue(Value(Array{1, 2, 3}), big, tiny).error().code == SerializationErrorCode::LimitExceeded);
}

TEST_CASE("Archive: depth limit protects recursion") {
    Value deep = Value(Array{});
    for (int i = 0; i < 10; ++i) {
        deep = Value(Array{deep});
    }
    SerializationOptions opt;
    opt.limits.maxDepth = 5;
    Value out;
    CHECK(fromValue(deep, out, opt)); // Value 복사는 깊이와 무관 (이미 만들어진 트리)
    std::vector<std::vector<std::vector<std::vector<std::vector<std::vector<i32>>>>>> nested;
    CHECK(fromValue(deep, nested, opt).error().code == SerializationErrorCode::LimitExceeded);
}

TEST_CASE("Archive: string_view needs a borrowing read") {
    Value v = Object{{"name", "kept"}};
    auto ok = fromValue<Borrowed>(v);
    REQUIRE(ok);
    CHECK(ok->name == "kept");
    CHECK(ok->name.data() == v["name"].getString()->data()); // 복사 없음
    auto refused = fromValue<Borrowed>(v, {}, ValueReadOptions{.allowBorrowedStrings = false});
    REQUIRE(!refused);
    CHECK(refused.error().code == SerializationErrorCode::Unsupported);
}

TEST_CASE("Archive: base64 binary policy is explicit") {
    ByteBuffer b;
    CHECK(fromValue(Value("AAH/"), b).error().code == SerializationErrorCode::TypeMismatch);
    CHECK(fromValue(Value("AAH/"), b, {}, ValueReadOptions{.acceptBase64Binary = true}));
    CHECK(b.bytes == std::vector<u8>{0, 1, 255});
}

TEST_CASE("Archive: deterministic toValue sorts keys") {
    SerializationOptions det;
    det.deterministic = true;
    auto v = toValue(Player{1, "x", 2}, det);
    REQUIRE(v);
    CHECK(v->getObject()->at(0).first == "id");
    CHECK(v->getObject()->at(1).first == "level");
    CHECK(v->getObject()->at(2).first == "name");
}

TEST_CASE("Archive: describeFields lists fields in order") {
    auto fields = describeFields<Config>();
    REQUIRE(fields.size() == 3);
    CHECK(fields[0].name == "width");
    CHECK(fields[0].kind == TypeKind::Integer);
    CHECK(!fields[0].optional);
    CHECK(fields[1].optional);
    CHECK(fields[2].hasDefault);
    CHECK(fields[2].kind == TypeKind::String);
    static_assert(SerializationTraits<std::map<i32, i32>>::kind == TypeKind::PairMap);
    static_assert(SerializationTraits<std::vector<std::byte>>::kind == TypeKind::Binary);
    static_assert(!Serializable<int*>);
    static_assert(!Serializable<char>);
}
