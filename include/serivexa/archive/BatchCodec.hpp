#pragma once
// 선택적 JobSystem 주입 기반 결정론 배치 직렬화/역직렬화 파이프라인 (Archive 모듈, v0.5 / v1.0.0).
//
// - 전역 스레드 풀을 강제하지 않으며, 호출자가 Axiontela::JobSystem* 등을 선택적으로 주입한다.
// - 작은 입력(count < minParallelCount)이나 workerCount == 0에서는 순차 실행한다.
// - 워커 0·1·다수에서 결과 순서, 최초 오류 인덱스(가장 작은 인덱스), 취소 동작이 100% 결정론적으로 동일하다.

#include <atomic>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include <serivexa/base/Error.hpp>
#include <serivexa/base/Options.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

struct BatchOptions {
    usize minParallelCount = 16;
    usize grainSize = 8;
    CancelToken cancel{};
};

template <class OutT>
struct BatchResult {
    std::vector<OutT> items;
    std::optional<usize> firstErrorIndex;
    std::optional<SerializationError> firstError;

    [[nodiscard]] bool ok() const noexcept { return !firstErrorIndex.has_value(); }
};

/// 순차 배치 처리 (기준 구현)
template <class InT, class Fn>
auto runBatchSequential(std::span<const InT> inputs, Fn&& fn, const BatchOptions& options = {}) {
    using ResT = decltype(fn(inputs[0]));
    using OutT = typename ResT::value_type;

    BatchResult<OutT> out;
    out.items.resize(inputs.size());

    for (usize i = 0; i < inputs.size(); ++i) {
        if (options.cancel.isCancelled()) {
            out.firstErrorIndex = i;
            SerializationError err;
            err.code = SerializationErrorCode::Cancelled;
            err.message = "batch cancelled";
            out.firstError = std::move(err);
            break;
        }
        auto r = fn(inputs[i]);
        if (!r) {
            out.firstErrorIndex = i;
            out.firstError = std::move(r.error());
            break;
        }
        out.items[i] = std::move(*r);
    }
    return out;
}

/// 선택적 JobSystem 주입 배치 처리.
/// JobSystemT는 workerCount()와 axiontela::parallelFor(JobSystemT*, usize, usize, Fn)을 지원해야 한다.
template <class JobSystemT, class InT, class Fn>
auto runBatchParallel(JobSystemT* jobs, std::span<const InT> inputs, Fn&& fn, const BatchOptions& options = {}) {
    using ResT = decltype(fn(inputs[0]));
    using OutT = typename ResT::value_type;

    if (jobs == nullptr || jobs->workerCount() == 0 || inputs.size() < options.minParallelCount) {
        return runBatchSequential(inputs, std::forward<Fn>(fn), options);
    }

    const usize n = inputs.size();
    BatchResult<OutT> out;
    out.items.resize(n);
    std::vector<std::optional<SerializationError>> errors(n);
    std::atomic<usize> earliestErr{std::numeric_limits<usize>::max()};

    const usize grain = options.grainSize > 0 ? options.grainSize : 1u;
    axiontela::parallelFor(jobs, n, grain, [&](usize begin, usize end) {
        for (usize i = begin; i < end; ++i) {
            if (i >= earliestErr.load(std::memory_order_acquire)) {
                return;
            }
            if (options.cancel.isCancelled()) {
                SerializationError err;
                err.code = SerializationErrorCode::Cancelled;
                err.message = "batch cancelled";
                errors[i] = std::move(err);
                usize prev = earliestErr.load(std::memory_order_relaxed);
                while (i < prev && !earliestErr.compare_exchange_weak(prev, i, std::memory_order_acq_rel)) {}
                return;
            }
            auto r = fn(inputs[i]);
            if (!r) {
                errors[i] = std::move(r.error());
                usize prev = earliestErr.load(std::memory_order_relaxed);
                while (i < prev && !earliestErr.compare_exchange_weak(prev, i, std::memory_order_acq_rel)) {}
                return;
            }
            out.items[i] = std::move(*r);
        }
    });

    const usize firstIdx = earliestErr.load(std::memory_order_acquire);
    if (firstIdx < n && errors[firstIdx].has_value()) {
        out.firstErrorIndex = firstIdx;
        out.firstError = std::move(*errors[firstIdx]);
    }
    return out;
}

} // namespace serivexa
