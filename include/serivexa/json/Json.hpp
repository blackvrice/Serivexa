#pragma once
// JSON (Json 모듈) — 한 번에 include 하는 머리 헤더. docs/API.md "Json", docs/QUICKSTART.md.
//
//   #include <serivexa/json/Json.hpp>
//
//   auto doc = serivexa::json::parse(R"({"name": "Player", "level": 10})");
//   if (!doc) { return doc.error(); }
//   auto name = (*doc)["name"].asString();   // SerializationResult<std::string_view>
//   auto level = (*doc)["level"].asInt();    // SerializationResult<i64>
//
//   Player player{1, "Player", 10};
//   auto text = serivexa::json::serialize(player);                      // SerializationResult<std::string>
//   auto restored = serivexa::json::deserialize<Player>(*text);         // SerializationResult<Player>
//
// serialize 는 구조체를 바로 JSON 으로 쓴다 (중간 Value 없음). sortKeys / deterministic 이면 Value 를 거쳐 키를 정렬한다.
// deserialize 는 파싱 → Value → T (필드 이름으로 찾는다 — 순서 무관, 정책: SerializationOptions).

#include <serivexa/archive/ValueArchive.hpp>
#include <serivexa/json/JsonPointer.hpp>
#include <serivexa/json/JsonReader.hpp>
#include <serivexa/json/JsonWriter.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::json {

template <class T>
[[nodiscard]] Status serializeTo(const T& object, std::string& out, const WriteOptions& options = {}) {
    if (options.sortKeys || options.serialization.deterministic) {
        auto v = toValue(object, options.serialization);
        if (!v) {
            return std::unexpected(std::move(v.error()));
        }
        return writeTo(out, *v, options);
    }
    const usize start = out.size();
    SerializationContext ctx(options.serialization);
    JsonWriter writer(out, ctx, options);
    if (auto s = writeValue(writer, object); !s) {
        out.resize(start);
        return s;
    }
    return {};
}

template <class T>
[[nodiscard]] SerializationResult<std::string> serialize(const T& object, const WriteOptions& options = {}) {
    std::string out;
    if (auto s = serializeTo(object, out, options); !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

template <class T>
[[nodiscard]] Status deserializeInto(std::string_view text, T& out, const ParseOptions& options = {}) {
    auto doc = parse(text, options);
    if (!doc) {
        return std::unexpected(std::move(doc.error()));
    }
    // 임시 DOM 을 쓰므로 빌린 문자열 (string_view 필드) 은 허락하지 않는다 — 필요하면 parse + fromValue 로 DOM 을 보관한다
    return fromValue(*doc, out, options.serialization,
                     ValueReadOptions{.allowBorrowedStrings = false, .acceptBase64Binary = options.acceptBase64Binary});
}

template <class T>
[[nodiscard]] SerializationResult<T> deserialize(std::string_view text, const ParseOptions& options = {}) {
    static_assert(std::is_default_constructible_v<T>, "deserialize<T> needs a default-constructible T");
    T out{};
    if (auto s = deserializeInto(text, out, options); !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

} // namespace serivexa::json
