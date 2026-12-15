#pragma once
// 직렬화 · 역직렬화 진행 문맥 (Base 모듈): 현재 필드 경로, 중첩 깊이, 메모리 예산.
// 포맷 모듈과 Archive 가 같이 쓴다. 사용자는 보통 직접 만들지 않는다 (json::deserialize 등이 만든다).
//
// 경로는 JSON Pointer (RFC 6901) 형식으로 보고한다: "/players/0/name" — '~' → "~0", '/' → "~1".
// 스레드 안전: 없음 (호출 하나가 문맥 하나를 쓴다).

#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <serivexa/base/Error.hpp>
#include <serivexa/base/Options.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

class FieldPath {
public:
    // 비소유 키 푸시 (힙 할당 없음 — key 뷰는 대응하는 pop() 까지 유효해야 한다)
    void pushKey(std::string_view key) { m_segments.emplace_back(key); }
    // 소유 키 푸시 (임시 문자열이 pop() 전에 사라지는 경우)
    void pushKeyOwned(std::string key) { m_segments.emplace_back(std::move(key)); }
    void pushIndex(usize index) { m_segments.emplace_back(index); }
    void pop() noexcept {
        if (!m_segments.empty()) {
            m_segments.pop_back();
        }
    }
    [[nodiscard]] usize depth() const noexcept { return m_segments.size(); }
    [[nodiscard]] bool empty() const noexcept { return m_segments.empty(); }
    // JSON Pointer 문자열. 루트 = ""
    [[nodiscard]] std::string toPointer() const;

private:
    std::vector<std::variant<std::string_view, std::string, usize>> m_segments;
};

// JSON Pointer 참조 토큰 이스케이프 ('~' → "~0", '/' → "~1")
void appendPointerToken(std::string& out, std::string_view token);

class SerializationContext {
public:
    explicit SerializationContext(const SerializationOptions& options) noexcept : m_options(options) {}

    [[nodiscard]] const SerializationOptions& options() const noexcept { return m_options; }
    [[nodiscard]] const SerializationLimits& limits() const noexcept { return m_options.limits; }
    [[nodiscard]] FieldPath& path() noexcept { return m_path; }

    // 중첩 한 단계 들어간다. 깊이 한도를 넘으면 LimitExceeded (경로 포함)
    [[nodiscard]] Status enter();
    void leave() noexcept {
        if (m_depth > 0) {
            --m_depth;
        }
    }
    [[nodiscard]] usize depth() const noexcept { return m_depth; }
    [[nodiscard]] bool isCancelled() const noexcept { return m_options.cancel.isCancelled(); }
    [[nodiscard]] Status checkCancelled() const;

    // 오류에 경로 · 출처를 채운다 (이미 있으면 그대로)
    [[nodiscard]] SerializationError annotate(SerializationError e) const;
    [[nodiscard]] std::unexpected<SerializationError> fail(SerializationErrorCode code, std::string message) const;

private:
    const SerializationOptions& m_options;
    FieldPath m_path;
    usize m_depth = 0;
};

class DeserializationContext : public SerializationContext {
public:
    using SerializationContext::SerializationContext;

    // 디코딩이 만드는 메모리를 예산에 더한다. maxTotalAllocation 을 넘으면 LimitExceeded
    [[nodiscard]] Status allocate(usize bytes);
    [[nodiscard]] usize allocated() const noexcept { return m_allocated; }

private:
    usize m_allocated = 0;
};

// RAII: enter() 가 성공했을 때만 leave()
class DepthGuard {
public:
    explicit DepthGuard(SerializationContext& ctx) : m_ctx(ctx), m_status(ctx.enter()) {}
    DepthGuard(const DepthGuard&) = delete;
    DepthGuard& operator=(const DepthGuard&) = delete;
    ~DepthGuard() {
        if (m_status) {
            m_ctx.leave();
        }
    }
    [[nodiscard]] const Status& status() const noexcept { return m_status; }

private:
    SerializationContext& m_ctx;
    Status m_status;
};

} // namespace serivexa
