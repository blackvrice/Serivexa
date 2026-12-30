#pragma once
// 표 데이터 교환용 CSV 선택 모듈 (Csv 모듈, v0.7 / v1.0.0).
//
// - RFC 4180 기반: 헤더 유무, 구분자, 따옴표 이스케이프(""), 필드 내부 줄바꿈, UTF-8 BOM, 빈 값,
//   중복 열 검출, 열 수 불일치 검출, 대용량 행 단위 스트리밍을 지원한다.
// - 기본값(inferTypes=false)은 모든 셀을 문자열로 보존하며, inferTypes=true일 때만 명시적 타입 변환을 수행한다.
// - SerializationLimits와 CancelToken을 준수한다.

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <serivexa/base/Error.hpp>
#include <serivexa/base/Options.hpp>
#include <serivexa/base/Stream.hpp>
#include <serivexa/datamodel/Value.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::csv {

struct ReadOptions {
    SerializationOptions base{};
    char delimiter = ',';
    bool hasHeader = true;
    bool stripBom = true;
    bool strictColumnCount = true;
    bool rejectDuplicateHeaders = true;
    bool inferTypes = false;
};

struct WriteOptions {
    SerializationOptions base{};
    char delimiter = ',';
    bool writeHeader = true;
    std::string_view lineEnding = "\r\n";
};

struct Table {
    std::vector<std::string> headers;
    std::vector<std::vector<std::string>> rows;
};

/// CSV 텍스트를 Table(문자열 보존)로 파싱한다.
[[nodiscard]] SerializationResult<Table> parse(std::string_view text, const ReadOptions& options = {});

/// CSV 텍스트를 공통 DataModel::Value(헤더 있으면 Object 배열, 없으면 String 배열의 배열)로 파싱한다.
[[nodiscard]] SerializationResult<Value> parseToValue(std::string_view text, const ReadOptions& options = {});

/// 대용량 CSV를 행 단위 콜백으로 스트리밍 파싱한다. 콜백이 false를 반환하면 정상 조기 중단한다.
using RowCallback = std::function<bool(usize rowIndex, const std::vector<std::string>& row)>;
[[nodiscard]] Status parseStream(ByteInputStream& stream, RowCallback onRow, const ReadOptions& options = {});

/// Table을 RFC 4180 CSV 텍스트로 직렬화한다.
[[nodiscard]] SerializationResult<std::string> write(const Table& table, const WriteOptions& options = {});

} // namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::csv
