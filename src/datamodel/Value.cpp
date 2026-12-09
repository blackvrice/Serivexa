#include <serivexa/datamodel/Value.hpp>

#include <algorithm>
#include <format>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

namespace {

constexpr u64 kMaxExactDouble = u64{1} << 53;

std::unexpected<SerializationError> typeError(std::string_view expected, ValueType got) {
    return makeError(SerializationErrorCode::TypeMismatch,
                     std::format("expected {}, got {}", expected, valueTypeName(got)));
}

bool keyLess(const Member& a, const Member& b) noexcept {
    // std::string 비교는 char_traits<char>::lt — unsigned char 기준 (플랫폼과 무관한 바이트 순서)
    return a.first < b.first;
}

} // namespace

std::string_view valueTypeName(ValueType type) noexcept {
    switch (type) {
    case ValueType::Null: return "null";
    case ValueType::Bool: return "bool";
    case ValueType::Int: return "integer";
    case ValueType::UInt: return "unsigned integer";
    case ValueType::Float: return "float";
    case ValueType::String: return "string";
    case ValueType::Binary: return "binary";
    case ValueType::Array: return "array";
    case ValueType::Object: return "object";
    }
    return "unknown";
}

// --- Object --------------------------------------------------------------------

Object::Object(std::initializer_list<Member> members) {
    m_members.reserve(members.size());
    for (const auto& m : members) {
        set(m.first, m.second);
    }
}

const Value* Object::find(std::string_view key) const noexcept {
    for (const auto& m : m_members) {
        if (m.first == key) {
            return &m.second;
        }
    }
    return nullptr;
}

Value* Object::find(std::string_view key) noexcept {
    for (auto& m : m_members) {
        if (m.first == key) {
            return &m.second;
        }
    }
    return nullptr;
}

Value& Object::set(std::string key, Value value) {
    if (Value* existing = find(key)) {
        *existing = std::move(value);
        return *existing;
    }
    return m_members.emplace_back(std::move(key), std::move(value)).second;
}

SerializationResult<Value*> Object::insert(std::string key, Value value) {
    if (find(key) != nullptr) {
        return makeError(SerializationErrorCode::DuplicateKey, std::format("duplicate key \"{}\"", key));
    }
    return &m_members.emplace_back(std::move(key), std::move(value)).second;
}

Value& Object::appendUnchecked(std::string key, Value value) {
    return m_members.emplace_back(std::move(key), std::move(value)).second;
}

bool Object::erase(std::string_view key) {
    const auto it = std::find_if(m_members.begin(), m_members.end(), [&](const Member& m) { return m.first == key; });
    if (it == m_members.end()) {
        return false;
    }
    m_members.erase(it);
    return true;
}

void Object::sortKeys(bool recursive) {
    std::stable_sort(m_members.begin(), m_members.end(), keyLess);
    if (recursive) {
        for (auto& m : m_members) {
            m.second.sortKeysRecursive();
        }
    }
}

void Value::sortKeysRecursive() {
    if (Object* o = getObject()) {
        o->sortKeys(true);
    } else if (Array* a = getArray()) {
        for (auto& e : *a) {
            e.sortKeysRecursive();
        }
    }
}

bool operator==(const Object& a, const Object& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (const auto& m : a) {
        const Value* other = b.find(m.first);
        if (other == nullptr || !(*other == m.second)) {
            return false;
        }
    }
    return true;
}

// --- Value ---------------------------------------------------------------------

const Value& Value::nullValue() noexcept {
    static const Value kNull;
    return kNull;
}

SerializationResult<bool> Value::asBool() const {
    if (const bool* b = getBool()) {
        return *b;
    }
    return typeError("bool", type());
}

SerializationResult<i64> Value::asInt() const {
    if (const i64* i = getInt()) {
        return *i;
    }
    if (const u64* u = getUInt()) {
        if (*u > static_cast<u64>(std::numeric_limits<i64>::max())) {
            return makeError(SerializationErrorCode::OutOfRange, "unsigned integer does not fit in i64");
        }
        return static_cast<i64>(*u);
    }
    return typeError("integer", type());
}

SerializationResult<u64> Value::asUInt() const {
    if (const u64* u = getUInt()) {
        return *u;
    }
    if (const i64* i = getInt()) {
        if (*i < 0) {
            return makeError(SerializationErrorCode::OutOfRange, "negative integer for an unsigned target");
        }
        return static_cast<u64>(*i);
    }
    return typeError("unsigned integer", type());
}

SerializationResult<f64> Value::asDouble() const {
    if (const f64* d = getFloat()) {
        return *d;
    }
    if (const i64* i = getInt()) {
        const u64 mag = *i < 0 ? static_cast<u64>(0) - static_cast<u64>(*i) : static_cast<u64>(*i);
        if (mag > kMaxExactDouble) {
            return makeError(SerializationErrorCode::PrecisionLoss, "integer is not exactly representable as double");
        }
        return static_cast<f64>(*i);
    }
    if (const u64* u = getUInt()) {
        if (*u > kMaxExactDouble) {
            return makeError(SerializationErrorCode::PrecisionLoss, "integer is not exactly representable as double");
        }
        return static_cast<f64>(*u);
    }
    return typeError("number", type());
}

SerializationResult<std::string_view> Value::asString() const {
    if (const std::string* s = getString()) {
        return std::string_view(*s);
    }
    return typeError("string", type());
}

SerializationResult<std::span<const u8>> Value::asBinary() const {
    if (const Bytes* b = getBinary()) {
        return std::span<const u8>(*b);
    }
    return typeError("binary", type());
}

const Value* Value::find(std::string_view key) const noexcept {
    const Object* o = getObject();
    return o != nullptr ? o->find(key) : nullptr;
}

Value* Value::find(std::string_view key) noexcept {
    Object* o = getObject();
    return o != nullptr ? o->find(key) : nullptr;
}

const Value* Value::at(usize index) const noexcept {
    const Array* a = getArray();
    return a != nullptr && index < a->size() ? &(*a)[index] : nullptr;
}

Value* Value::at(usize index) noexcept {
    Array* a = getArray();
    return a != nullptr && index < a->size() ? &(*a)[index] : nullptr;
}

const Value& Value::operator[](std::string_view key) const noexcept {
    const Value* v = find(key);
    return v != nullptr ? *v : nullValue();
}

const Value& Value::operator[](usize index) const noexcept {
    const Value* v = at(index);
    return v != nullptr ? *v : nullValue();
}

usize Value::size() const noexcept {
    switch (type()) {
    case ValueType::String: return getString()->size();
    case ValueType::Binary: return getBinary()->size();
    case ValueType::Array: return getArray()->size();
    case ValueType::Object: return getObject()->size();
    default: return 0;
    }
}

usize Value::estimatedMemory() const noexcept {
    usize total = sizeof(Value);
    switch (type()) {
    case ValueType::String: total += getString()->capacity(); break;
    case ValueType::Binary: total += getBinary()->capacity(); break;
    case ValueType::Array:
        for (const auto& e : *getArray()) {
            total += e.estimatedMemory();
        }
        break;
    case ValueType::Object:
        for (const auto& m : *getObject()) {
            total += sizeof(std::string) + m.first.capacity() + m.second.estimatedMemory();
        }
        break;
    default: break;
    }
    return total;
}

bool operator==(const Value& a, const Value& b) {
    const ValueType ta = a.type();
    const ValueType tb = b.type();
    if (a.isInteger() && b.isInteger()) {
        if (ta == tb) {
            return ta == ValueType::Int ? *a.getInt() == *b.getInt() : *a.getUInt() == *b.getUInt();
        }
        const i64 s = ta == ValueType::Int ? *a.getInt() : *b.getInt();
        const u64 u = ta == ValueType::UInt ? *a.getUInt() : *b.getUInt();
        return s >= 0 && static_cast<u64>(s) == u;
    }
    if (ta != tb) {
        return false;
    }
    switch (ta) {
    case ValueType::Null: return true;
    case ValueType::Bool: return *a.getBool() == *b.getBool();
    case ValueType::Float: return *a.getFloat() == *b.getFloat();
    case ValueType::String: return *a.getString() == *b.getString();
    case ValueType::Binary: return *a.getBinary() == *b.getBinary();
    case ValueType::Array: return *a.getArray() == *b.getArray();
    case ValueType::Object: return *a.getObject() == *b.getObject();
    default: return false;
    }
}

} // namespace serivexa
