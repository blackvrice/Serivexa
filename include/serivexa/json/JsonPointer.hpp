#pragma once
// JSON Pointer (RFC 6901) · JSON Patch (RFC 6902) · JSON Merge Patch (RFC 7396) — Json 모듈. DataModel Value 위에서 동작한다.
//
//   auto p = serivexa::json::JsonPointer::parse("/players/0/name");
//   const serivexa::Value* name = p->resolve(doc);                      // 없으면 nullptr
//   auto s = serivexa::json::applyPatch(doc, *serivexa::json::parse(R"([{"op":"replace","path":"/a","value":1}])"));
//
// - 배열 인덱스 토큰은 "0" 또는 앞의 0 이 없는 10 진수만. "-" 는 배열 끝 (add 에서만).
// - applyPatch 는 원자적이다: 어느 연산이든 실패하면 문서는 그대로다 (복사본에 적용한 뒤 바꾼다).
// - Merge Patch 는 RFC 7396 그대로: null 은 키 삭제, 객체가 아닌 patch 는 대상을 통째로 바꾼다.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <serivexa/datamodel/Value.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::json {

class JsonPointer {
public:
    JsonPointer() = default; // 루트 ("")
    [[nodiscard]] static SerializationResult<JsonPointer> parse(std::string_view text);

    [[nodiscard]] const std::vector<std::string>& tokens() const noexcept { return m_tokens; }
    [[nodiscard]] bool isRoot() const noexcept { return m_tokens.empty(); }
    [[nodiscard]] std::string toString() const;
    [[nodiscard]] JsonPointer parent() const;
    [[nodiscard]] JsonPointer child(std::string_view token) const;

    [[nodiscard]] const Value* resolve(const Value& root) const noexcept;
    [[nodiscard]] Value* resolve(Value& root) const noexcept;
    // 없으면 NotFound (어느 토큰에서 끊겼는지 포함)
    [[nodiscard]] SerializationResult<const Value*> get(const Value& root) const;

private:
    std::vector<std::string> m_tokens;
};

// 배열 인덱스 토큰 → 인덱스 (형식이 틀리면 nullopt)
[[nodiscard]] std::optional<usize> parseArrayIndex(std::string_view token) noexcept;

[[nodiscard]] Status applyPatch(Value& document, const Value& patch);
void applyMergePatch(Value& target, const Value& patch);
// from 을 to 로 만드는 Merge Patch (Binary · null 값이 있는 to 는 RFC 7396 이 표현할 수 없다 — 그 경우 Unsupported)
[[nodiscard]] SerializationResult<Value> createMergePatch(const Value& from, const Value& to);

} // namespace serivexa::json
