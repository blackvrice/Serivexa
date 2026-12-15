#include <serivexa/datamodel/Value.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>

#include <axiontela/utility/Fnv1a.hpp>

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

u64 fnvStep(u64 h, u8 b) noexcept {
    h ^= static_cast<u64>(b);
    return h * axiontela::kFnv1a64Prime;
}

u64 fnvBytes(u64 h, std::span<const u8> data) noexcept {
    for (const u8 b : data) {
        h = fnvStep(h, b);
    }
    return h;
}

u64 fnvU64(u64 h, u64 v) noexcept {
    for (int i = 0; i < 8; ++i) {
        h = fnvStep(h, static_cast<u8>((v >> (i * 8)) & 0xFFu));
    }
    return h;
}

u64 hashValueStep(u64 h, const Value& v) noexcept {
    switch (v.type()) {
    case ValueType::Null: return fnvStep(h, 0x00u);
    case ValueType::Bool: return fnvStep(h, *v.getBool() ? 0x02u : 0x01u);
    case ValueType::Int: {
        const i64 x = *v.getInt();
        if (x >= 0) {
            h = fnvStep(h, 0x04u);
            return fnvU64(h, static_cast<u64>(x));
        }
        h = fnvStep(h, 0x03u);
        return fnvU64(h, static_cast<u64>(-1 - x));
    }
    case ValueType::UInt: {
        h = fnvStep(h, 0x04u);
        return fnvU64(h, *v.getUInt());
    }
    case ValueType::Float: {
        f64 d = *v.getFloat();
        if (d == 0.0) {
            d = 0.0; // -0.0 → +0.0 정규화
        }
        u64 bits = std::isnan(d) ? u64{0x7FF8000000000000ULL} : std::bit_cast<u64>(d);
        h = fnvStep(h, 0x05u);
        return fnvU64(h, bits);
    }
    case ValueType::String: {
        const auto& s = *v.getString();
        h = fnvStep(h, 0x07u);
        h = fnvU64(h, static_cast<u64>(s.size()));
        return fnvBytes(h, std::span<const u8>(reinterpret_cast<const u8*>(s.data()), s.size()));
    }
    case ValueType::Binary: {
        const auto& b = *v.getBinary();
        h = fnvStep(h, 0x08u);
        h = fnvU64(h, static_cast<u64>(b.size()));
        return fnvBytes(h, b);
    }
    case ValueType::Array: {
        const auto& a = *v.getArray();
        h = fnvStep(h, 0x09u);
        h = fnvU64(h, static_cast<u64>(a.size()));
        for (const auto& e : a) {
            h = hashValueStep(h, e);
        }
        return h;
    }
    case ValueType::Object: {
        const auto& o = *v.getObject();
        h = fnvStep(h, 0x0Au);
        h = fnvU64(h, static_cast<u64>(o.size()));
        // 키 순서와 무관한 결정론적 해시: 정렬된 포인터 순으로 결합
        std::vector<const Member*> sorted;
        sorted.reserve(o.size());
        for (const auto& m : o) {
            sorted.push_back(&m);
        }
        std::sort(sorted.begin(), sorted.end(), [](const Member* a, const Member* b) { return a->first < b->first; });
        for (const Member* m : sorted) {
            h = fnvU64(h, static_cast<u64>(m->first.size()));
            h = fnvBytes(h, std::span<const u8>(reinterpret_cast<const u8*>(m->first.data()), m->first.size()));
            h = hashValueStep(h, m->second);
        }
        return h;
    }
    }
    return h;
}

usize nextPowerOfTwo(usize n) noexcept {
    usize cap = 32;
    while (cap < n) {
        cap <<= 1;
    }
    return cap;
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

void Object::rebuildIndex() {
    if (m_members.size() < kHashThreshold) {
        m_index.clear();
        return;
    }
    const usize cap = nextPowerOfTwo(m_members.size() * 2);
    m_index.assign(cap, kEmptySlot);
    const usize mask = cap - 1;
    for (usize i = 0; i < m_members.size(); ++i) {
        usize slot = static_cast<usize>(axiontela::fnv1a64(m_members[i].first)) & mask;
        while (m_index[slot] != kEmptySlot) {
            slot = (slot + 1) & mask;
        }
        m_index[slot] = static_cast<u32>(i);
    }
}

void Object::indexInsert(usize memberIdx) {
    if (m_members.size() < kHashThreshold) {
        return;
    }
    if (m_index.empty() || (m_members.size() * 10 >= m_index.size() * 6)) {
        rebuildIndex();
        return;
    }
    const usize mask = m_index.size() - 1;
    usize slot = static_cast<usize>(axiontela::fnv1a64(m_members[memberIdx].first)) & mask;
    while (m_index[slot] != kEmptySlot) {
        slot = (slot + 1) & mask;
    }
    m_index[slot] = static_cast<u32>(memberIdx);
}

usize Object::findIndex(std::string_view key) const noexcept {
    if (!m_index.empty()) {
        const usize mask = m_index.size() - 1;
        usize slot = static_cast<usize>(axiontela::fnv1a64(key)) & mask;
        while (true) {
            const u32 idx = m_index[slot];
            if (idx == kEmptySlot) {
                return m_members.size();
            }
            if (m_members[idx].first == key) {
                return idx;
            }
            slot = (slot + 1) & mask;
        }
    }
    for (usize i = 0; i < m_members.size(); ++i) {
        if (m_members[i].first == key) {
            return i;
        }
    }
    return m_members.size();
}

const Value* Object::find(std::string_view key) const noexcept {
    const usize idx = findIndex(key);
    return idx < m_members.size() ? &m_members[idx].second : nullptr;
}

Value* Object::find(std::string_view key) noexcept {
    const usize idx = findIndex(key);
    return idx < m_members.size() ? &m_members[idx].second : nullptr;
}

Value& Object::set(std::string key, Value value) {
    if (Value* existing = find(key)) {
        *existing = std::move(value);
        return *existing;
    }
    const usize idx = m_members.size();
    auto& ref = m_members.emplace_back(std::move(key), std::move(value)).second;
    indexInsert(idx);
    return ref;
}

SerializationResult<Value*> Object::insert(std::string key, Value value) {
    if (find(key) != nullptr) {
        return makeError(SerializationErrorCode::DuplicateKey, std::format("duplicate key \"{}\"", key));
    }
    const usize idx = m_members.size();
    Value* ptr = &m_members.emplace_back(std::move(key), std::move(value)).second;
    indexInsert(idx);
    return ptr;
}

Value& Object::appendUnchecked(std::string key, Value value) {
    const usize idx = m_members.size();
    auto& ref = m_members.emplace_back(std::move(key), std::move(value)).second;
    indexInsert(idx);
    return ref;
}

bool Object::erase(std::string_view key) {
    const usize idx = findIndex(key);
    if (idx >= m_members.size()) {
        return false;
    }
    m_members.erase(m_members.begin() + static_cast<std::ptrdiff_t>(idx));
    if (!m_index.empty()) {
        rebuildIndex();
    }
    return true;
}

void Object::sortKeys(bool recursive) {
    std::stable_sort(m_members.begin(), m_members.end(), keyLess);
    if (!m_index.empty()) {
        rebuildIndex();
    }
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

SerializationResult<const Value*> Value::atKey(std::string_view key) const {
    const Object* o = getObject();
    if (o == nullptr) {
        return typeError("object", type());
    }
    const Value* v = o->find(key);
    if (v == nullptr) {
        return makeError(SerializationErrorCode::NotFound, std::format("key \"{}\" not found", key));
    }
    return v;
}

SerializationResult<Value*> Value::atKey(std::string_view key) {
    Object* o = getObject();
    if (o == nullptr) {
        return typeError("object", type());
    }
    Value* v = o->find(key);
    if (v == nullptr) {
        return makeError(SerializationErrorCode::NotFound, std::format("key \"{}\" not found", key));
    }
    return v;
}

SerializationResult<const Value*> Value::atIndex(usize index) const {
    const Array* a = getArray();
    if (a == nullptr) {
        return typeError("array", type());
    }
    if (index >= a->size()) {
        return makeError(SerializationErrorCode::OutOfRange,
                         std::format("array index {} out of range (size {})", index, a->size()));
    }
    return &(*a)[index];
}

SerializationResult<Value*> Value::atIndex(usize index) {
    Array* a = getArray();
    if (a == nullptr) {
        return typeError("array", type());
    }
    if (index >= a->size()) {
        return makeError(SerializationErrorCode::OutOfRange,
                         std::format("array index {} out of range (size {})", index, a->size()));
    }
    return &(*a)[index];
}

Object& Value::ensureObject() {
    if (Object* o = getObject()) {
        return *o;
    }
    m_data = Object{};
    return *getObject();
}

Array& Value::ensureArray() {
    if (Array* a = getArray()) {
        return *a;
    }
    m_data = Array{};
    return *getArray();
}

SerializationResult<Value*> Value::set(std::string key, Value value) {
    Object* o = getObject();
    if (o == nullptr) {
        return typeError("object", type());
    }
    return &o->set(std::move(key), std::move(value));
}

SerializationResult<Value*> Value::pushBack(Value value) {
    Array* a = getArray();
    if (a == nullptr) {
        return typeError("array", type());
    }
    a->push_back(std::move(value));
    return &a->back();
}

bool Value::erase(std::string_view key) {
    Object* o = getObject();
    return o != nullptr && o->erase(key);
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

u64 Value::hash() const noexcept { return hashValueStep(axiontela::kFnv1a64Offset, *this); }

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
