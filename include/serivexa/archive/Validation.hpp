#pragma once
// 필드 및 객체 유효성 검사 (Archive 모듈).
//
// Genesyra FieldMeta.range 대응 및 범용 필드 검증 체계를 제공한다:
//   - NumericRange (최소/최대, 개/폐구간)
//   - StringLengthRange (바이트 길이)
//   - ArrayLengthRange (원소 개수)
//   - EnumValues (허용된 열거형 값 집합)
//   - TypeRule / RequiredRule
//   - CustomValidator (사용자 콜백)
//   - 중첩 객체 / 배열 원소 검증 및 JSON Pointer 오류 경로 보고
//
// 사용 예 1 (Archive 와 함께):
//   auto res = serivexa::validateObject(player, [](auto& v) {
//       v.field("name", player.name, serivexa::validators::stringLength(1, 64));
//       v.field("level", player.level, serivexa::validators::range(1, 100));
//   });
//
// 사용 예 2 (Value 문서 스키마 검증):
//   serivexa::ValueValidator schema;
//   schema.required("name").type("name", serivexa::ValueType::String).stringLength("name", 1, 64);
//   schema.required("level").numericRange("level", 1.0, 100.0);
//   auto report = schema.validate(doc);

#include <algorithm>
#include <cmath>
#include <concepts>
#include <format>
#include <functional>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <serivexa/base/Context.hpp>
#include <serivexa/base/Error.hpp>
#include <serivexa/datamodel/Value.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

struct ValidationIssue {
    std::string fieldPath; // JSON Pointer ("/stats/hp")
    std::string message;
    std::string rule;      // 예: "range", "stringLength", "required", "enum", "custom"
};

struct ValidationReport {
    std::vector<ValidationIssue> issues;

    [[nodiscard]] bool ok() const noexcept { return issues.empty(); }
    [[nodiscard]] explicit operator bool() const noexcept { return ok(); }

    // 첫 번째 실패를 SerializationError (ValidationFailed) 로 변환
    [[nodiscard]] Status toStatus() const {
        if (ok()) {
            return {};
        }
        const auto& first = issues.front();
        SerializationError e;
        e.code = SerializationErrorCode::ValidationFailed;
        e.message = first.message;
        e.fieldPath = first.fieldPath;
        e.context = first.rule;
        return std::unexpected(std::move(e));
    }
};

// --- 타입 안전 필드 검증기 ---------------------------------------------------------

namespace validators {

// 수치 범위 검사 (Genesyra FieldMeta.range 대응)
template <class T>
    requires(std::integral<T> || std::floating_point<T>)
struct NumericRange {
    T min;
    T max;
    bool inclusiveMin = true;
    bool inclusiveMax = true;

    [[nodiscard]] Status operator()(const T& value) const {
        if constexpr (std::floating_point<T>) {
            if (std::isnan(value)) {
                return makeError(SerializationErrorCode::ValidationFailed, "value must not be NaN");
            }
        }
        const bool okMin = inclusiveMin ? (value >= min) : (value > min);
        const bool okMax = inclusiveMax ? (value <= max) : (value < max);
        if (!okMin || !okMax) {
            return makeError(SerializationErrorCode::ValidationFailed,
                             std::format("value {} is outside allowed range {}{}, {}{}", value,
                                         inclusiveMin ? "[" : "(", min, max, inclusiveMax ? "]" : ")"));
        }
        return {};
    }
};

template <class T>
    requires(std::integral<T> || std::floating_point<T>)
[[nodiscard]] constexpr NumericRange<T> range(T min, T max, bool inclusiveMin = true, bool inclusiveMax = true) noexcept {
    return NumericRange<T>{min, max, inclusiveMin, inclusiveMax};
}

struct StringLength {
    usize minBytes = 0;
    usize maxBytes = ~usize{0};

    [[nodiscard]] Status operator()(std::string_view s) const {
        if (s.size() < minBytes || s.size() > maxBytes) {
            return makeError(SerializationErrorCode::ValidationFailed,
                             std::format("string length {} is outside [{}, {}]", s.size(), minBytes, maxBytes));
        }
        return {};
    }
};

[[nodiscard]] constexpr StringLength stringLength(usize minBytes, usize maxBytes = ~usize{0}) noexcept {
    return StringLength{minBytes, maxBytes};
}

[[nodiscard]] constexpr StringLength nonEmptyString() noexcept { return StringLength{1, ~usize{0}}; }

struct ArrayLength {
    usize minElements = 0;
    usize maxElements = ~usize{0};

    template <class Container>
        requires requires(const Container& c) { c.size(); }
    [[nodiscard]] Status operator()(const Container& c) const {
        const usize n = c.size();
        if (n < minElements || n > maxElements) {
            return makeError(SerializationErrorCode::ValidationFailed,
                             std::format("array length {} is outside [{}, {}]", n, minElements, maxElements));
        }
        return {};
    }
};

[[nodiscard]] constexpr ArrayLength arrayLength(usize minElements, usize maxElements = ~usize{0}) noexcept {
    return ArrayLength{minElements, maxElements};
}

template <class E>
    requires std::is_enum_v<E>
struct EnumIn {
    std::vector<E> allowed;

    EnumIn(std::initializer_list<E> values) : allowed(values) {}
    explicit EnumIn(std::span<const E> values) : allowed(values.begin(), values.end()) {}

    [[nodiscard]] Status operator()(E value) const {
        if (std::find(allowed.begin(), allowed.end(), value) == allowed.end()) {
            using U = std::underlying_type_t<E>;
            return makeError(SerializationErrorCode::ValidationFailed,
                             std::format("enum value {} is not in the allowed set", static_cast<U>(value)));
        }
        return {};
    }
};

template <class E>
    requires std::is_enum_v<E>
[[nodiscard]] EnumIn<E> enumIn(std::initializer_list<E> values) {
    return EnumIn<E>(values);
}

template <class Fn>
struct Custom {
    std::string ruleName;
    Fn fn;

    template <class T>
    [[nodiscard]] Status operator()(const T& value) const {
        return fn(value);
    }
};

template <class Fn>
[[nodiscard]] Custom<std::decay_t<Fn>> custom(std::string ruleName, Fn&& fn) {
    return Custom<std::decay_t<Fn>>{std::move(ruleName), std::forward<Fn>(fn)};
}

} // namespace validators

// --- 객체 검증 빌더 (중첩 경로 지원) -----------------------------------------------

class ObjectValidator {
public:
    template <class T, class... Validators>
    ObjectValidator& field(std::string_view name, const T& value, const Validators&... rules) {
        m_path.pushKey(name);
        (applyRule(value, rules), ...);
        m_path.pop();
        return *this;
    }

    // 중첩 객체 검증
    template <class Fn>
    ObjectValidator& nested(std::string_view name, Fn&& fn) {
        m_path.pushKey(name);
        fn(*this);
        m_path.pop();
        return *this;
    }

    // 배열 원소별 검증
    template <class Container, class Fn>
    ObjectValidator& each(std::string_view name, const Container& items, Fn&& fn) {
        m_path.pushKey(name);
        usize i = 0;
        for (const auto& item : items) {
            m_path.pushIndex(i++);
            fn(*this, item);
            m_path.pop();
        }
        m_path.pop();
        return *this;
    }

    void addIssue(std::string message, std::string rule = "custom") {
        m_report.issues.push_back(ValidationIssue{m_path.toPointer(), std::move(message), std::move(rule)});
    }

    [[nodiscard]] const ValidationReport& report() const noexcept { return m_report; }
    [[nodiscard]] ValidationReport takeReport() noexcept { return std::move(m_report); }
    [[nodiscard]] Status toStatus() const { return m_report.toStatus(); }

private:
    template <class T, class Rule>
    void applyRule(const T& value, const Rule& rule) {
        Status s = rule(value);
        if (!s) {
            std::string ruleName = s.error().context.empty() ? std::string("validation") : s.error().context;
            std::string path = s.error().fieldPath.empty() ? m_path.toPointer()
                                                           : (m_path.toPointer() + s.error().fieldPath);
            m_report.issues.push_back(ValidationIssue{std::move(path), std::move(s.error().message), std::move(ruleName)});
        }
    }

    FieldPath m_path;
    ValidationReport m_report;
};

template <class Fn>
[[nodiscard]] ValidationReport validate(Fn&& fn) {
    ObjectValidator v;
    fn(v);
    return v.takeReport();
}

// --- Value 문서용 선언적 스키마 검증기 ----------------------------------------------

class ValueValidator {
public:
    ValueValidator& required(std::string fieldName) {
        m_rules.push_back([name = std::move(fieldName)](const Value& doc, FieldPath& path, ValidationReport& rep) {
            const Object* obj = doc.getObject();
            if (obj == nullptr || !obj->contains(name)) {
                path.pushKey(name);
                rep.issues.push_back(ValidationIssue{path.toPointer(), std::format("required field \"{}\" is missing", name), "required"});
                path.pop();
            }
        });
        return *this;
    }

    ValueValidator& fieldType(std::string fieldName, ValueType expected) {
        m_rules.push_back([name = std::move(fieldName), expected](const Value& doc, FieldPath& path, ValidationReport& rep) {
            const Value* v = doc.find(name);
            if (v == nullptr) {
                return; // 존재 여부는 required() 가 담당
            }
            const bool matches = (v->type() == expected) ||
                                 (expected == ValueType::Int && v->isInteger()) ||
                                 (expected == ValueType::Float && v->isNumber());
            if (!matches) {
                path.pushKey(name);
                rep.issues.push_back(ValidationIssue{
                    path.toPointer(),
                    std::format("expected {}, got {}", valueTypeName(expected), valueTypeName(v->type())),
                    "type",
                });
                path.pop();
            }
        });
        return *this;
    }

    ValueValidator& numericRange(std::string fieldName, f64 minVal, f64 maxVal, bool inclusiveMin = true,
                                 bool inclusiveMax = true) {
        m_rules.push_back([name = std::move(fieldName), minVal, maxVal, inclusiveMin, inclusiveMax](
                              const Value& doc, FieldPath& path, ValidationReport& rep) {
            const Value* v = doc.find(name);
            if (v == nullptr) {
                return;
            }
            auto d = v->asDouble();
            path.pushKey(name);
            if (!d) {
                rep.issues.push_back(ValidationIssue{path.toPointer(), d.error().message, "range"});
            } else {
                auto s = validators::range(minVal, maxVal, inclusiveMin, inclusiveMax)(*d);
                if (!s) {
                    rep.issues.push_back(ValidationIssue{path.toPointer(), s.error().message, "range"});
                }
            }
            path.pop();
        });
        return *this;
    }

    ValueValidator& stringLength(std::string fieldName, usize minBytes, usize maxBytes = ~usize{0}) {
        m_rules.push_back([name = std::move(fieldName), minBytes, maxBytes](
                              const Value& doc, FieldPath& path, ValidationReport& rep) {
            const Value* v = doc.find(name);
            if (v == nullptr) {
                return;
            }
            auto s = v->asString();
            path.pushKey(name);
            if (!s) {
                rep.issues.push_back(ValidationIssue{path.toPointer(), s.error().message, "stringLength"});
            } else if (auto r = validators::stringLength(minBytes, maxBytes)(*s); !r) {
                rep.issues.push_back(ValidationIssue{path.toPointer(), r.error().message, "stringLength"});
            }
            path.pop();
        });
        return *this;
    }

    ValueValidator& arrayLength(std::string fieldName, usize minElements, usize maxElements = ~usize{0}) {
        m_rules.push_back([name = std::move(fieldName), minElements, maxElements](
                              const Value& doc, FieldPath& path, ValidationReport& rep) {
            const Value* v = doc.find(name);
            if (v == nullptr) {
                return;
            }
            const Array* arr = v->getArray();
            path.pushKey(name);
            if (arr == nullptr) {
                rep.issues.push_back(ValidationIssue{path.toPointer(), "expected array", "arrayLength"});
            } else if (arr->size() < minElements || arr->size() > maxElements) {
                rep.issues.push_back(ValidationIssue{
                    path.toPointer(),
                    std::format("array length {} is outside [{}, {}]", arr->size(), minElements, maxElements),
                    "arrayLength",
                });
            }
            path.pop();
        });
        return *this;
    }

    ValueValidator& nested(std::string fieldName, ValueValidator subValidator) {
        m_rules.push_back([name = std::move(fieldName), sub = std::move(subValidator)](
                              const Value& doc, FieldPath& path, ValidationReport& rep) {
            const Value* v = doc.find(name);
            if (v == nullptr) {
                return;
            }
            path.pushKey(name);
            if (!v->isObject()) {
                rep.issues.push_back(ValidationIssue{path.toPointer(), "expected object", "type"});
            } else {
                sub.validateInto(*v, path, rep);
            }
            path.pop();
        });
        return *this;
    }

    ValueValidator& custom(std::string fieldName, std::function<Status(const Value&)> fn) {
        m_rules.push_back([name = std::move(fieldName), fn = std::move(fn)](
                              const Value& doc, FieldPath& path, ValidationReport& rep) {
            const Value* v = doc.find(name);
            if (v == nullptr) {
                return;
            }
            path.pushKey(name);
            if (auto s = fn(*v); !s) {
                rep.issues.push_back(ValidationIssue{path.toPointer(), s.error().message, "custom"});
            }
            path.pop();
        });
        return *this;
    }

    [[nodiscard]] ValidationReport validate(const Value& doc) const {
        ValidationReport rep;
        FieldPath path;
        if (!doc.isObject()) {
            rep.issues.push_back(ValidationIssue{"", "root value must be an object", "type"});
            return rep;
        }
        validateInto(doc, path, rep);
        return rep;
    }

    [[nodiscard]] Status validateStatus(const Value& doc) const { return validate(doc).toStatus(); }

private:
    using RuleFn = std::function<void(const Value&, FieldPath&, ValidationReport&)>;

    void validateInto(const Value& doc, FieldPath& path, ValidationReport& rep) const {
        for (const auto& rule : m_rules) {
            rule(doc, path, rep);
        }
    }

    std::vector<RuleFn> m_rules;
};

} // namespace serivexa
