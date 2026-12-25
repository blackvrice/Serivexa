#include <serivexa/base/Context.hpp>
#include <serivexa/base/Error.hpp>
#include <serivexa/base/Options.hpp>

#include <format>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

std::string_view errorCodeName(SerializationErrorCode code) noexcept {
    switch (code) {
    case SerializationErrorCode::Unknown: return "Unknown";
    case SerializationErrorCode::InvalidArgument: return "InvalidArgument";
    case SerializationErrorCode::UnexpectedEnd: return "UnexpectedEnd";
    case SerializationErrorCode::InvalidSyntax: return "InvalidSyntax";
    case SerializationErrorCode::InvalidUtf8: return "InvalidUtf8";
    case SerializationErrorCode::InvalidEscape: return "InvalidEscape";
    case SerializationErrorCode::InvalidNumber: return "InvalidNumber";
    case SerializationErrorCode::TypeMismatch: return "TypeMismatch";
    case SerializationErrorCode::OutOfRange: return "OutOfRange";
    case SerializationErrorCode::PrecisionLoss: return "PrecisionLoss";
    case SerializationErrorCode::NonFiniteNumber: return "NonFiniteNumber";
    case SerializationErrorCode::LimitExceeded: return "LimitExceeded";
    case SerializationErrorCode::DuplicateKey: return "DuplicateKey";
    case SerializationErrorCode::MissingField: return "MissingField";
    case SerializationErrorCode::UnknownField: return "UnknownField";
    case SerializationErrorCode::InvalidHeader: return "InvalidHeader";
    case SerializationErrorCode::ChecksumMismatch: return "ChecksumMismatch";
    case SerializationErrorCode::VersionMismatch: return "VersionMismatch";
    case SerializationErrorCode::TrailingData: return "TrailingData";
    case SerializationErrorCode::InvalidValue: return "InvalidValue";
    case SerializationErrorCode::Unsupported: return "Unsupported";
    case SerializationErrorCode::NotFound: return "NotFound";
    case SerializationErrorCode::TestFailed: return "TestFailed";
    case SerializationErrorCode::Cancelled: return "Cancelled";
    case SerializationErrorCode::ValidationFailed: return "ValidationFailed";
    case SerializationErrorCode::MigrationFailed: return "MigrationFailed";
    case SerializationErrorCode::IoError: return "IoError";
    }
    return "Unknown";
}

std::string SerializationError::location() const {
    std::string out;
    if (!source.empty() || line != 0) {
        out += source.empty() ? std::string("<input>") : source;
        if (line != 0) {
            out += std::format(":{}:{}", line, column);
        }
    }
    if (byteOffset != kNoOffset) {
        if (!out.empty()) {
            out += ", ";
        }
        out += std::format("offset {}", byteOffset);
    }
    if (!fieldPath.empty()) {
        if (!out.empty()) {
            out += ", ";
        }
        out += "at ";
        out += fieldPath;
    }
    return out;
}

std::string SerializationError::describe() const {
    std::string out(errorCodeName(code));
    out += ": ";
    out += message;
    if (!context.empty()) {
        out += " (";
        out += context;
        out += ")";
    }
    const std::string loc = location();
    if (!loc.empty()) {
        out += " [";
        out += loc;
        out += "]";
    }
    return out;
}

axiontela::ErrorCode toAxiontelaCode(SerializationErrorCode code) noexcept {
    using A = axiontela::ErrorCode;
    switch (code) {
    case SerializationErrorCode::InvalidArgument: return A::InvalidArgument;
    case SerializationErrorCode::UnexpectedEnd:
    case SerializationErrorCode::InvalidSyntax:
    case SerializationErrorCode::InvalidUtf8:
    case SerializationErrorCode::InvalidEscape:
    case SerializationErrorCode::InvalidNumber:
    case SerializationErrorCode::InvalidHeader:
    case SerializationErrorCode::TrailingData:
    case SerializationErrorCode::DuplicateKey: return A::ParseError;
    case SerializationErrorCode::TypeMismatch:
    case SerializationErrorCode::MissingField:
    case SerializationErrorCode::UnknownField:
    case SerializationErrorCode::InvalidValue:
    case SerializationErrorCode::ChecksumMismatch:
    case SerializationErrorCode::TestFailed:
    case SerializationErrorCode::ValidationFailed:
    case SerializationErrorCode::MigrationFailed: return A::ValidationFailed;
    case SerializationErrorCode::Cancelled: return A::Cancelled;
    case SerializationErrorCode::IoError: return A::IoError;
    case SerializationErrorCode::OutOfRange:
    case SerializationErrorCode::PrecisionLoss:
    case SerializationErrorCode::NonFiniteNumber:
    case SerializationErrorCode::LimitExceeded: return A::OutOfRange;
    case SerializationErrorCode::VersionMismatch: return A::VersionMismatch;
    case SerializationErrorCode::Unsupported: return A::Unsupported;
    case SerializationErrorCode::NotFound: return A::NotFound;
    case SerializationErrorCode::Unknown: return A::Unknown;
    }
    return A::Unknown;
}

axiontela::Error SerializationError::toAxiontelaError() const {
    axiontela::Error e;
    e.code = toAxiontelaCode(code);
    e.message = std::string(errorCodeName(code)) + ": " + message;
    e.context = location();
    return e;
}

std::string_view formatName(FormatType format) noexcept {
    switch (format) {
    case FormatType::Unknown: return "unknown";
    case FormatType::Binary: return "binary";
    case FormatType::LegacyBinary: return "legacy-binary";
    case FormatType::Json: return "json";
    case FormatType::Jsonc: return "jsonc";
    case FormatType::Xml: return "xml";
    case FormatType::Yaml: return "yaml";
    case FormatType::Toml: return "toml";
    case FormatType::Csv: return "csv";
    case FormatType::MessagePack: return "messagepack";
    case FormatType::Cbor: return "cbor";
    case FormatType::BitPack: return "bitpack";
    }
    return "unknown";
}

// --- Context -----------------------------------------------------------------

void appendPointerToken(std::string& out, std::string_view token) {
    for (const char c : token) {
        if (c == '~') {
            out += "~0";
        } else if (c == '/') {
            out += "~1";
        } else {
            out += c;
        }
    }
}

std::string FieldPath::toPointer() const {
    std::string out;
    for (const auto& seg : m_segments) {
        out += '/';
        if (const auto* sv = std::get_if<std::string_view>(&seg)) {
            appendPointerToken(out, *sv);
        } else if (const auto* key = std::get_if<std::string>(&seg)) {
            appendPointerToken(out, *key);
        } else {
            out += std::to_string(std::get<usize>(seg));
        }
    }
    return out;
}

Status SerializationContext::checkCancelled() const {
    if (m_options.cancel.isCancelled()) {
        return fail(SerializationErrorCode::Cancelled, "operation cancelled");
    }
    return {};
}

Status SerializationContext::enter() {
    if (auto c = checkCancelled(); !c) {
        return c;
    }
    if (m_depth >= m_options.limits.maxDepth) {
        return fail(SerializationErrorCode::LimitExceeded,
                    std::format("nesting depth exceeds limit {}", m_options.limits.maxDepth));
    }
    ++m_depth;
    return {};
}

SerializationError SerializationContext::annotate(SerializationError e) const {
    if (e.fieldPath.empty() && !m_path.empty()) {
        e.fieldPath = m_path.toPointer();
    }
    if (e.source.empty() && !m_options.source.empty()) {
        e.source = std::string(m_options.source);
    }
    return e;
}

std::unexpected<SerializationError> SerializationContext::fail(SerializationErrorCode code, std::string message) const {
    SerializationError e;
    e.code = code;
    e.message = std::move(message);
    return std::unexpected<SerializationError>(annotate(std::move(e)));
}

Status DeserializationContext::allocate(usize bytes) {
    if (auto c = checkCancelled(); !c) {
        return c;
    }
    const usize limit = limits().maxTotalAllocation;
    if (bytes > limit || m_allocated > limit - bytes) {
        return fail(SerializationErrorCode::LimitExceeded,
                    std::format("decoded data exceeds the allocation budget of {} bytes", limit));
    }
    m_allocated += bytes;
    return {};
}

} // namespace serivexa
