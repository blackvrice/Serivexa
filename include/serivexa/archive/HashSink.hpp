#pragma once
// 결정론적 HashSink (Archive 모듈) — Archive 위의 플랫폼 독립 FNV-1a 64 상태 해시.
//
// 용도: 데이터 변경 감지, 에셋 무결성 비교, 캐시 키, 리플레이 검증, 네트워크/객체 상태 비교.
// 주의: 일반 데이터 해시(FNV-1a 64)이며 암호학적 인증 수단(HMAC/SHA-256)이 아니다.
//
// 결정론 보장:
// - 포인터 주소 · 메모리 패딩 · 플랫폼별 메모리 배치를 해시에 직접 포함하지 않는다.
// - 정수는 수학적 값 기준 정규화 (i32 5 == u64 5 → 같은 해시, 리틀 엔디안 8바이트 고정).
// - 부동소수점은 FloatHashPolicy 에 따라 정규화(-0.0 == +0.0, NaN 정규화, 또는 양자화).
// - unordered_map / unordered_set 은 Archive 가 키/원소 정렬 순으로 기록한다.
// - canonicalFieldOrder=true (기본) 이면 구조체 · 객체 필드를 키 바이트 순으로 정렬해 해시한다.
//
//   auto h = serivexa::hashObject(player);
//   auto hq = serivexa::hashObject(player, {.floatPolicy = serivexa::FloatHashPolicy::Quantized, .quantizeStep = 1e-3});

#include <algorithm>
#include <bit>
#include <cmath>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <axiontela/utility/Fnv1a.hpp>

#include <serivexa/archive/Archive.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

enum class FloatHashPolicy : u8 {
    // IEEE 754 비트 패턴 그대로 (-0.0 과 +0.0 을 구분한다)
    ExactIeee = 0,
    // -0.0 → +0.0, 모든 NaN → 정규 NaN 비트(0x7FF8000000000000) 로 통일 (기본)
    CanonicalZeroAndNaN,
    // quantizeStep 단위로 반올림한 정수 격자 값으로 정규화 (부동소수점 미세 오차 무시)
    Quantized,
};

struct HashOptions {
    SerializationOptions serialization{};
    FloatHashPolicy floatPolicy = FloatHashPolicy::CanonicalZeroAndNaN;
    f64 quantizeStep = 1e-4;      // FloatHashPolicy::Quantized 에서만 사용 (> 0)
    bool canonicalFieldOrder = true; // true: 객체/구조체 필드를 키 정렬 순으로 해시
};

// Archive Sink 프로토콜을 구현하는 결정론적 FNV-1a 64 해시 싱크.
class HashSink {
public:
    static constexpr bool kNeedsFieldCount = false;

    explicit HashSink(SerializationContext& context, const HashOptions& options = {}) noexcept
        : m_ctx(context), m_options(options) {}

    [[nodiscard]] SerializationContext& context() noexcept { return m_ctx; }

    [[nodiscard]] Status writeNull() {
        mixTag(0x00u);
        return {};
    }
    [[nodiscard]] Status writeBool(bool v) {
        mixTag(v ? 0x02u : 0x01u);
        return {};
    }
    [[nodiscard]] Status writeInt(i64 v) {
        if (v >= 0) {
            return writeUInt(static_cast<u64>(v));
        }
        mixTag(0x03u);
        mixU64(static_cast<u64>(-1 - v));
        return {};
    }
    [[nodiscard]] Status writeUInt(u64 v) {
        mixTag(0x04u);
        mixU64(v);
        return {};
    }
    [[nodiscard]] Status writeF32(f32 v) { return writeF64(static_cast<f64>(v)); }
    [[nodiscard]] Status writeF64(f64 v) {
        mixTag(0x05u);
        switch (m_options.floatPolicy) {
        case FloatHashPolicy::ExactIeee:
            mixU64(std::bit_cast<u64>(v));
            break;
        case FloatHashPolicy::CanonicalZeroAndNaN: {
            if (v == 0.0) {
                v = 0.0;
            }
            const u64 bits = std::isnan(v) ? u64{0x7FF8000000000000ULL} : std::bit_cast<u64>(v);
            mixU64(bits);
            break;
        }
        case FloatHashPolicy::Quantized: {
            if (std::isnan(v)) {
                mixTag(0xFEu);
            } else if (std::isinf(v)) {
                mixTag(v > 0.0 ? 0xFDu : 0xFCu);
            } else {
                const f64 step = m_options.quantizeStep > 0.0 ? m_options.quantizeStep : 1e-4;
                const f64 scaled = std::round(v / step);
                const i64 q = static_cast<i64>(scaled);
                mixTag(0x01u);
                mixU64(static_cast<u64>(q));
            }
            break;
        }
        }
        return {};
    }
    [[nodiscard]] Status writeString(std::string_view s) {
        mixTag(0x07u);
        mixU64(static_cast<u64>(s.size()));
        mixBytes(std::span<const u8>(reinterpret_cast<const u8*>(s.data()), s.size()));
        return {};
    }
    [[nodiscard]] Status writeBinary(std::span<const u8> b) {
        mixTag(0x08u);
        mixU64(static_cast<u64>(b.size()));
        mixBytes(b);
        return {};
    }

    [[nodiscard]] Status beginArray(usize n, ArrayKind) {
        mixTag(0x09u);
        mixU64(static_cast<u64>(n));
        return {};
    }
    [[nodiscard]] Status endArray() noexcept {
        mixTag(0x9Fu);
        return {};
    }

    [[nodiscard]] Status beginObject(usize n, ObjectKind) {
        if (!m_options.canonicalFieldOrder) {
            mixTag(0x0Au);
            mixU64(static_cast<u64>(n));
            return {};
        }
        // 정규 필드 순서 모드: 각 필드의 독립 해시를 모아 endObject 에서 키 순으로 결합
        m_objectFrames.push_back(ObjectFrame{currentHash(), {}, {}, false});
        return {};
    }

    [[nodiscard]] Status writeKey(std::string_view key) {
        if (!m_options.canonicalFieldOrder) {
            mixU64(static_cast<u64>(key.size()));
            mixBytes(std::span<const u8>(reinterpret_cast<const u8*>(key.data()), key.size()));
            return {};
        }
        if (m_objectFrames.empty()) {
            return m_ctx.fail(SerializationErrorCode::InvalidArgument, "writeKey outside an object");
        }
        auto& frame = m_objectFrames.back();
        if (frame.inField) {
            frame.fields.emplace_back(std::move(frame.currentKey), m_hash);
        }
        frame.currentKey.assign(key);
        frame.inField = true;
        // 각 필드 값 해시를 독립 시드에서 시작
        m_hash = axiontela::kFnv1a64Offset;
        return {};
    }

    [[nodiscard]] Status endObject() {
        if (!m_options.canonicalFieldOrder) {
            mixTag(0xAFu);
            return {};
        }
        if (m_objectFrames.empty()) {
            return m_ctx.fail(SerializationErrorCode::InvalidArgument, "unbalanced endObject");
        }
        auto frame = std::move(m_objectFrames.back());
        m_objectFrames.pop_back();
        if (frame.inField) {
            frame.fields.emplace_back(std::move(frame.currentKey), m_hash);
        }
        // 부모 해시 복원 후 정렬된 필드 (키, 값 해시) 결합
        m_hash = frame.parentHash;
        std::stable_sort(frame.fields.begin(), frame.fields.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        mixTag(0x0Au);
        mixU64(static_cast<u64>(frame.fields.size()));
        for (const auto& [k, vh] : frame.fields) {
            mixU64(static_cast<u64>(k.size()));
            mixBytes(std::span<const u8>(reinterpret_cast<const u8*>(k.data()), k.size()));
            mixU64(vh);
        }
        mixTag(0xAFu);
        return {};
    }

    [[nodiscard]] u64 finish() const noexcept { return m_hash; }

private:
    struct ObjectFrame {
        u64 parentHash = 0;
        std::vector<std::pair<std::string, u64>> fields;
        std::string currentKey;
        bool inField = false;
    };

    [[nodiscard]] u64 currentHash() const noexcept { return m_hash; }

    void mixTag(u8 b) noexcept {
        m_hash ^= static_cast<u64>(b);
        m_hash *= axiontela::kFnv1a64Prime;
    }
    void mixBytes(std::span<const u8> data) noexcept {
        for (const u8 b : data) {
            mixTag(b);
        }
    }
    void mixU64(u64 v) noexcept {
        for (int i = 0; i < 8; ++i) {
            mixTag(static_cast<u8>((v >> (i * 8)) & 0xFFu));
        }
    }

    SerializationContext& m_ctx;
    HashOptions m_options;
    u64 m_hash = axiontela::kFnv1a64Offset;
    std::vector<ObjectFrame> m_objectFrames;
};

// 임의의 직렬화 가능 객체(또는 Value)의 결정론적 64비트 해시 계산
template <class T>
[[nodiscard]] SerializationResult<u64> hashObject(const T& object, const HashOptions& options = {}) {
    SerializationContext ctx(options.serialization);
    HashSink sink(ctx, options);
    if (auto s = writeValue(sink, object); !s) {
        return std::unexpected(std::move(s.error()));
    }
    return sink.finish();
}

} // namespace serivexa
