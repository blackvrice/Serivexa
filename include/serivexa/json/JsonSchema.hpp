#pragma once
// JSON Schema (Draft 2020-12) 생성기 (Json 모듈, v0.3.0).
//
// serivexa::describeFields<T>() 가 수집한 필드 메타데이터를 표준 JSON Schema 문서(Value 또는 JSON 문자열)로 출력한다.
//   auto schemaVal  = serivexa::json::jsonSchemaForType<Player>("Player");
//   auto schemaText = serivexa::json::jsonSchemaStringForType<Player>("Player");

#include <string>
#include <string_view>

#include <serivexa/archive/FieldDescriptor.hpp>
#include <serivexa/datamodel/Value.hpp>
#include <serivexa/json/JsonWriter.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::json {

struct JsonSchemaOptions {
    std::string_view schemaUri = "https://json-schema.org/draft/2020-12/schema";
    bool additionalProperties = false;
    bool includeDeprecated = true;
};

namespace detail {

[[nodiscard]] inline Value schemaForTypeKind(TypeKind kind) {
    Object prop;
    switch (kind) {
    case TypeKind::Bool:
        prop.set("type", "boolean");
        break;
    case TypeKind::Integer:
        prop.set("type", "integer");
        break;
    case TypeKind::Float:
        prop.set("type", "number");
        break;
    case TypeKind::String:
    case TypeKind::StringView:
        prop.set("type", "string");
        break;
    case TypeKind::Binary:
        prop.set("type", "string");
        prop.set("contentEncoding", "base64");
        break;
    case TypeKind::FixedArray:
    case TypeKind::DynamicArray:
    case TypeKind::Set:
    case TypeKind::Tuple:
        prop.set("type", "array");
        break;
    case TypeKind::StringMap:
    case TypeKind::PairMap:
    case TypeKind::Struct:
        prop.set("type", "object");
        break;
    case TypeKind::Enum:
        prop.set("type", Array{Value("string"), Value("integer")});
        break;
    case TypeKind::Optional:
    case TypeKind::Variant:
    case TypeKind::DataValue:
    case TypeKind::Custom:
    case TypeKind::Adapter:
    case TypeKind::Unsupported:
    default:
        break;
    }
    return Value(std::move(prop));
}

} // namespace detail

// FieldDescriptor 목록으로부터 JSON Schema Value 를 생성한다.
[[nodiscard]] inline Value jsonSchemaFromFields(std::span<const FieldDescriptor> fields,
                                                std::string_view title = {},
                                                const JsonSchemaOptions& options = {}) {
    Object root;
    if (!options.schemaUri.empty()) {
        root.set("$schema", std::string(options.schemaUri));
    }
    if (!title.empty()) {
        root.set("title", std::string(title));
    }
    root.set("type", "object");

    Object props;
    Array required;
    for (const auto& f : fields) {
        if (f.deprecated && !options.includeDeprecated) {
            continue;
        }
        Value propVal = detail::schemaForTypeKind(f.kind);
        auto* propObj = propVal.getObject();
        if (propObj != nullptr) {
            if (f.deprecated) {
                propObj->set("deprecated", true);
            }
            if (!f.aliases.empty()) {
                Array aliasArr;
                for (const auto a : f.aliases) {
                    aliasArr.emplace_back(std::string(a));
                }
                propObj->set("x-aliases", std::move(aliasArr));
            }
        }
        props.set(std::string(f.name), std::move(propVal));
        if (f.required || (!f.optional && !f.hasDefault && !f.deprecated)) {
            required.emplace_back(std::string(f.name));
        }
    }

    root.set("properties", std::move(props));
    if (!required.empty()) {
        root.set("required", std::move(required));
    }
    root.set("additionalProperties", options.additionalProperties);
    return Value(std::move(root));
}

// serialize() 를 가진 C++ 타입 T 로부터 JSON Schema Value 를 생성한다.
template <class T>
[[nodiscard]] Value jsonSchemaForType(std::string_view title = {}, const JsonSchemaOptions& options = {}) {
    const auto fields = describeFields<T>();
    return jsonSchemaFromFields(fields, title, options);
}

// serialize() 를 가진 C++ 타입 T 로부터 JSON Schema 문자열을 생성한다.
template <class T>
[[nodiscard]] SerializationResult<std::string> jsonSchemaStringForType(std::string_view title = {},
                                                                       const JsonSchemaOptions& schemaOptions = {},
                                                                       const WriteOptions& writeOptions = {}) {
    const Value schema = jsonSchemaForType<T>(title, schemaOptions);
    std::string out;
    if (auto st = writeTo(out, schema, writeOptions); !st) {
        return std::unexpected(st.error());
    }
    return out;
}

} // namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::json
