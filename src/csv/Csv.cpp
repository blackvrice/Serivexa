#include <serivexa/csv/Csv.hpp>

#include <unordered_set>

#include <axiontela/text/TextUtil.hpp>
#include <serivexa/base/Utf8.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::csv {
namespace {

[[nodiscard]] Value convertCellValue(std::string_view cell, bool inferTypes) {
    if (!inferTypes) {
        return Value(std::string(cell));
    }
    if (cell.empty()) {
        return Value(nullptr);
    }
    if (cell == "true") return Value(true);
    if (cell == "false") return Value(false);
    if (auto iv = axiontela::parseInt<i64>(cell)) {
        return Value(*iv);
    }
    if (auto dv = axiontela::parseDouble(cell)) {
        return Value(*dv);
    }
    return Value(std::string(cell));
}

[[nodiscard]] Status validateHeaders(const std::vector<std::string>& headers, const ReadOptions& opt) {
    if (!opt.rejectDuplicateHeaders) return {};
    std::unordered_set<std::string_view> seen;
    for (const auto& h : headers) {
        if (!seen.insert(h).second) {
            return makeError(SerializationErrorCode::DuplicateKey, "CSV: duplicate header column: " + h);
        }
    }
    return {};
}

// 단일 논리 레코드(필드 내부 줄바꿈 포함)를 파싱한다.
[[nodiscard]] SerializationResult<bool> parseNextRecord(
    std::string_view text, usize& pos, std::vector<std::string>& outRow, const ReadOptions& opt) {
    outRow.clear();
    if (pos >= text.size()) {
        return false;
    }

    const usize maxStr = opt.base.limits.maxStringBytes;
    const usize maxCols = opt.base.limits.maxArrayElements;

    while (true) {
        if (opt.base.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "CSV: cancelled");
        }
        if (outRow.size() >= maxCols) {
            return makeError(SerializationErrorCode::LimitExceeded, "CSV: column count exceeds limit");
        }

        std::string field;
        if (pos < text.size() && text[pos] == '"') {
            ++pos; // 여는 따옴표 소비
            bool closed = false;
            while (pos < text.size()) {
                const char c = text[pos++];
                if (c == '"') {
                    if (pos < text.size() && text[pos] == '"') {
                        if (field.size() >= maxStr) {
                            return makeError(SerializationErrorCode::LimitExceeded, "CSV: field exceeds maxStringBytes");
                        }
                        field.push_back('"');
                        ++pos;
                    } else {
                        closed = true;
                        break;
                    }
                } else {
                    if (field.size() >= maxStr) {
                        return makeError(SerializationErrorCode::LimitExceeded, "CSV: field exceeds maxStringBytes");
                    }
                    field.push_back(c);
                }
            }
            if (!closed) {
                return makeError(SerializationErrorCode::UnexpectedEnd, "CSV: unterminated quoted field");
            }
            // 닫는 따옴표 뒤에는 구분자, 줄바꿈, EOF만 허용
            if (pos < text.size() && text[pos] != opt.delimiter && text[pos] != '\n' && text[pos] != '\r') {
                return makeError(SerializationErrorCode::InvalidSyntax, "CSV: unexpected character after closing quote");
            }
        } else {
            while (pos < text.size() && text[pos] != opt.delimiter && text[pos] != '\n' && text[pos] != '\r') {
                if (text[pos] == '"') {
                    return makeError(SerializationErrorCode::InvalidSyntax, "CSV: unescaped quote in unquoted field");
                }
                if (field.size() >= maxStr) {
                    return makeError(SerializationErrorCode::LimitExceeded, "CSV: field exceeds maxStringBytes");
                }
                field.push_back(text[pos++]);
            }
        }

        outRow.push_back(std::move(field));

        if (pos >= text.size()) {
            return true;
        }
        if (text[pos] == opt.delimiter) {
            ++pos;
            continue;
        }
        if (text[pos] == '\r') {
            ++pos;
            if (pos < text.size() && text[pos] == '\n') {
                ++pos;
            }
            return true;
        }
        if (text[pos] == '\n') {
            ++pos;
            return true;
        }
        return makeError(SerializationErrorCode::InvalidSyntax, "CSV: invalid record terminator");
    }
}

} // namespace

SerializationResult<Table> parse(std::string_view text, const ReadOptions& options) {
    if (options.delimiter == '"' || options.delimiter == '\n' || options.delimiter == '\r') {
        return makeError(SerializationErrorCode::InvalidArgument, "CSV: invalid delimiter");
    }
    if (text.size() > options.base.limits.maxInputBytes) {
        return makeError(SerializationErrorCode::LimitExceeded, "CSV: input exceeds maxInputBytes");
    }
    if (!isValidUtf8(text)) {
        return makeError(SerializationErrorCode::InvalidUtf8, "CSV: invalid UTF-8 input");
    }

    usize pos = 0;
    if (options.stripBom && text.size() >= 3 &&
        static_cast<u8>(text[0]) == 0xEFu && static_cast<u8>(text[1]) == 0xBBu && static_cast<u8>(text[2]) == 0xBFu) {
        pos = 3;
    }

    Table table;
    std::vector<std::string> row;
    usize expectedCols = 0;
    bool haveExpectedCols = false;

    if (options.hasHeader) {
        auto hasRec = parseNextRecord(text, pos, row, options);
        if (!hasRec) return std::unexpected(hasRec.error());
        if (!*hasRec) return table;
        if (auto st = validateHeaders(row, options); !st) return std::unexpected(st.error());
        expectedCols = row.size();
        haveExpectedCols = true;
        table.headers = std::move(row);
    }

    while (pos < text.size()) {
        if (table.rows.size() >= options.base.limits.maxArrayElements) {
            return makeError(SerializationErrorCode::LimitExceeded, "CSV: row count exceeds maxArrayElements");
        }
        auto hasRec = parseNextRecord(text, pos, row, options);
        if (!hasRec) return std::unexpected(hasRec.error());
        if (!*hasRec) break;
        if (!haveExpectedCols) {
            expectedCols = row.size();
            haveExpectedCols = true;
        } else if (options.strictColumnCount && row.size() != expectedCols) {
            return makeError(SerializationErrorCode::ValidationFailed, "CSV: column count mismatch");
        }
        table.rows.push_back(std::move(row));
    }

    return table;
}

SerializationResult<Value> parseToValue(std::string_view text, const ReadOptions& options) {
    auto tbl = parse(text, options);
    if (!tbl) return std::unexpected(tbl.error());

    Array arr;
    arr.reserve(tbl->rows.size());
    if (options.hasHeader) {
        for (const auto& r : tbl->rows) {
            Object obj;
            const usize cols = std::min(tbl->headers.size(), r.size());
            for (usize c = 0; c < cols; ++c) {
                obj.set(tbl->headers[c], convertCellValue(r[c], options.inferTypes));
            }
            arr.emplace_back(std::move(obj));
        }
    } else {
        for (const auto& r : tbl->rows) {
            Array rowArr;
            rowArr.reserve(r.size());
            for (const auto& cell : r) {
                rowArr.emplace_back(convertCellValue(cell, options.inferTypes));
            }
            arr.emplace_back(std::move(rowArr));
        }
    }
    return Value(std::move(arr));
}

Status parseStream(ByteInputStream& stream, RowCallback onRow, const ReadOptions& options) {
    if (!onRow) {
        return makeError(SerializationErrorCode::InvalidArgument, "CSV: null row callback");
    }
    std::string buf;
    u8 chunk[4096]{};
    while (true) {
        if (options.base.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "CSV: cancelled");
        }
        auto rd = stream.read(chunk);
        if (!rd) return std::unexpected(rd.error());
        if (*rd == 0) break;
        if (buf.size() + *rd > options.base.limits.maxInputBytes) {
            return makeError(SerializationErrorCode::LimitExceeded, "CSV: stream exceeds maxInputBytes");
        }
        buf.append(reinterpret_cast<const char*>(chunk), *rd);
    }

    auto tbl = parse(buf, options);
    if (!tbl) return std::unexpected(tbl.error());
    for (usize i = 0; i < tbl->rows.size(); ++i) {
        if (!onRow(i, tbl->rows[i])) {
            break;
        }
    }
    return {};
}

SerializationResult<std::string> write(const Table& table, const WriteOptions& options) {
    if (options.delimiter == '"' || options.delimiter == '\n' || options.delimiter == '\r') {
        return makeError(SerializationErrorCode::InvalidArgument, "CSV: invalid delimiter");
    }

    auto appendField = [&](std::string& out, std::string_view cell) {
        bool needQuote = false;
        for (char c : cell) {
            if (c == options.delimiter || c == '"' || c == '\n' || c == '\r') {
                needQuote = true;
                break;
            }
        }
        if (!needQuote) {
            out.append(cell);
            return;
        }
        out.push_back('"');
        for (char c : cell) {
            if (c == '"') out.push_back('"');
            out.push_back(c);
        }
        out.push_back('"');
    };

    auto appendRow = [&](std::string& out, const std::vector<std::string>& row) {
        for (usize i = 0; i < row.size(); ++i) {
            if (i > 0) out.push_back(options.delimiter);
            appendField(out, row[i]);
        }
        out.append(options.lineEnding);
    };

    std::string out;
    if (options.writeHeader && !table.headers.empty()) {
        appendRow(out, table.headers);
    }
    for (const auto& r : table.rows) {
        if (options.base.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "CSV: cancelled");
        }
        appendRow(out, r);
    }
    return out;
}

} // namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::csv
