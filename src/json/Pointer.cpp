#include <serivexa/base/Context.hpp>
#include <serivexa/json/JsonPointer.hpp>

#include <charconv>
#include <format>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::json {

namespace {

std::unexpected<SerializationError> patchError(SerializationErrorCode code, std::string message, usize opIndex) {
    SerializationError e;
    e.code = code;
    e.message = std::move(message);
    e.fieldPath = std::format("/{}", opIndex);
    return std::unexpected(std::move(e));
}

} // namespace

std::optional<usize> parseArrayIndex(std::string_view token) noexcept {
    if (token.empty() || (token.size() > 1 && token[0] == '0')) {
        return std::nullopt;
    }
    usize v = 0;
    const auto r = std::from_chars(token.data(), token.data() + token.size(), v);
    if (r.ec != std::errc{} || r.ptr != token.data() + token.size()) {
        return std::nullopt;
    }
    return v;
}

SerializationResult<JsonPointer> JsonPointer::parse(std::string_view text) {
    JsonPointer p;
    if (text.empty()) {
        return p;
    }
    if (text[0] != '/') {
        return makeError(SerializationErrorCode::InvalidSyntax, "JSON Pointer must be empty or start with '/'");
    }
    usize pos = 1;
    while (true) {
        const usize end = text.find('/', pos);
        const std::string_view raw = text.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
        std::string token;
        token.reserve(raw.size());
        for (usize i = 0; i < raw.size(); ++i) {
            if (raw[i] == '~') {
                if (i + 1 >= raw.size() || (raw[i + 1] != '0' && raw[i + 1] != '1')) {
                    return makeError(SerializationErrorCode::InvalidEscape, "invalid '~' escape in JSON Pointer");
                }
                token += raw[i + 1] == '0' ? '~' : '/';
                ++i;
            } else {
                token += raw[i];
            }
        }
        p.m_tokens.push_back(std::move(token));
        if (end == std::string_view::npos) {
            break;
        }
        pos = end + 1;
    }
    return p;
}

std::string JsonPointer::toString() const {
    std::string out;
    for (const auto& t : m_tokens) {
        out += '/';
        appendPointerToken(out, t);
    }
    return out;
}

JsonPointer JsonPointer::parent() const {
    JsonPointer p = *this;
    if (!p.m_tokens.empty()) {
        p.m_tokens.pop_back();
    }
    return p;
}

JsonPointer JsonPointer::child(std::string_view token) const {
    JsonPointer p = *this;
    p.m_tokens.emplace_back(token);
    return p;
}

const Value* JsonPointer::resolve(const Value& root) const noexcept {
    const Value* cur = &root;
    for (const auto& t : m_tokens) {
        if (cur->isObject()) {
            cur = cur->find(t);
        } else if (cur->isArray()) {
            const auto idx = parseArrayIndex(t);
            cur = idx ? cur->at(*idx) : nullptr;
        } else {
            cur = nullptr;
        }
        if (cur == nullptr) {
            return nullptr;
        }
    }
    return cur;
}

Value* JsonPointer::resolve(Value& root) const noexcept {
    return const_cast<Value*>(resolve(static_cast<const Value&>(root))); // NOLINT(cppcoreguidelines-pro-type-const-cast)
}

SerializationResult<const Value*> JsonPointer::get(const Value& root) const {
    const Value* cur = &root;
    JsonPointer walked;
    for (const auto& t : m_tokens) {
        walked.m_tokens.push_back(t);
        const Value* next = nullptr;
        if (cur->isObject()) {
            next = cur->find(t);
        } else if (cur->isArray()) {
            const auto idx = parseArrayIndex(t);
            next = idx ? cur->at(*idx) : nullptr;
        }
        if (next == nullptr) {
            SerializationError e;
            e.code = SerializationErrorCode::NotFound;
            e.message = std::format("JSON Pointer target not found at \"{}\"", walked.toString());
            e.fieldPath = walked.toString();
            return std::unexpected(std::move(e));
        }
        cur = next;
    }
    return cur;
}

// --- JSON Patch ------------------------------------------------------------------

namespace {

Status addAt(Value& doc, const JsonPointer& path, Value value, usize op) {
    if (path.isRoot()) {
        doc = std::move(value);
        return {};
    }
    Value* parent = path.parent().resolve(doc);
    if (parent == nullptr) {
        return patchError(SerializationErrorCode::NotFound, std::format("parent of \"{}\" not found", path.toString()),
                          op);
    }
    const std::string& last = path.tokens().back();
    if (Object* o = parent->getObject()) {
        o->set(last, std::move(value));
        return {};
    }
    if (Array* a = parent->getArray()) {
        if (last == "-") {
            a->push_back(std::move(value));
            return {};
        }
        const auto idx = parseArrayIndex(last);
        if (!idx || *idx > a->size()) {
            return patchError(SerializationErrorCode::NotFound, std::format("array index \"{}\" out of range", last),
                              op);
        }
        a->insert(a->begin() + static_cast<std::ptrdiff_t>(*idx), std::move(value));
        return {};
    }
    return patchError(SerializationErrorCode::TypeMismatch, "add target parent is not a container", op);
}

SerializationResult<Value> removeAt(Value& doc, const JsonPointer& path, usize op) {
    if (path.isRoot()) {
        return patchError(SerializationErrorCode::InvalidArgument, "cannot remove the document root", op);
    }
    Value* parent = path.parent().resolve(doc);
    const std::string& last = path.tokens().back();
    if (parent != nullptr) {
        if (Object* o = parent->getObject()) {
            if (Value* v = o->find(last)) {
                Value removed = std::move(*v);
                o->erase(last);
                return removed;
            }
        } else if (Array* a = parent->getArray()) {
            const auto idx = parseArrayIndex(last);
            if (idx && *idx < a->size()) {
                Value removed = std::move((*a)[*idx]);
                a->erase(a->begin() + static_cast<std::ptrdiff_t>(*idx));
                return removed;
            }
        }
    }
    return patchError(SerializationErrorCode::NotFound, std::format("\"{}\" not found", path.toString()), op);
}

bool isPrefix(const JsonPointer& prefix, const JsonPointer& path) {
    const auto& a = prefix.tokens();
    const auto& b = path.tokens();
    return a.size() < b.size() && std::equal(a.begin(), a.end(), b.begin());
}

} // namespace

Status applyPatch(Value& document, const Value& patch) {
    const Array* ops = patch.getArray();
    if (ops == nullptr) {
        return makeError(SerializationErrorCode::InvalidArgument, "JSON Patch must be an array of operations");
    }
    Value work = document;
    for (usize i = 0; i < ops->size(); ++i) {
        const Value& op = (*ops)[i];
        if (!op.isObject()) {
            return patchError(SerializationErrorCode::InvalidArgument, "operation must be an object", i);
        }
        auto name = op["op"].asString();
        auto pathText = op["path"].asString();
        if (!name || !pathText) {
            return patchError(SerializationErrorCode::InvalidArgument, "operation needs string \"op\" and \"path\"", i);
        }
        auto path = JsonPointer::parse(*pathText);
        if (!path) {
            return patchError(path.error().code, path.error().message, i);
        }
        const auto needValue = [&]() -> SerializationResult<const Value*> {
            const Value* v = op.find("value");
            if (v == nullptr) {
                return patchError(SerializationErrorCode::InvalidArgument, "operation needs \"value\"", i);
            }
            return v;
        };
        const auto needFrom = [&]() -> SerializationResult<JsonPointer> {
            auto fromText = op["from"].asString();
            if (!fromText) {
                return patchError(SerializationErrorCode::InvalidArgument, "operation needs string \"from\"", i);
            }
            auto from = JsonPointer::parse(*fromText);
            if (!from) {
                return patchError(from.error().code, from.error().message, i);
            }
            return from;
        };

        Status s;
        if (*name == "add") {
            auto v = needValue();
            s = v ? addAt(work, *path, **v, i) : Status(std::unexpected(std::move(v.error())));
        } else if (*name == "remove") {
            auto r = removeAt(work, *path, i);
            s = r ? Status{} : Status(std::unexpected(std::move(r.error())));
        } else if (*name == "replace") {
            auto v = needValue();
            if (!v) {
                return std::unexpected(std::move(v.error()));
            }
            Value* target = path->resolve(work);
            if (target == nullptr) {
                return patchError(SerializationErrorCode::NotFound, std::format("\"{}\" not found", *pathText), i);
            }
            *target = **v;
        } else if (*name == "move" || *name == "copy") {
            auto from = needFrom();
            if (!from) {
                return std::unexpected(std::move(from.error()));
            }
            if (*name == "move") {
                if (isPrefix(*from, *path)) {
                    return patchError(SerializationErrorCode::InvalidArgument, "cannot move a value into itself", i);
                }
                auto removed = removeAt(work, *from, i);
                if (!removed) {
                    return std::unexpected(std::move(removed.error()));
                }
                s = addAt(work, *path, std::move(*removed), i);
            } else {
                const Value* src = from->resolve(work);
                if (src == nullptr) {
                    return patchError(SerializationErrorCode::NotFound, "copy source not found", i);
                }
                s = addAt(work, *path, *src, i);
            }
        } else if (*name == "test") {
            auto v = needValue();
            if (!v) {
                return std::unexpected(std::move(v.error()));
            }
            const Value* target = path->resolve(work);
            if (target == nullptr || !(*target == **v)) {
                return patchError(SerializationErrorCode::TestFailed, std::format("test failed at \"{}\"", *pathText),
                                  i);
            }
        } else {
            return patchError(SerializationErrorCode::InvalidArgument, std::format("unknown op \"{}\"", *name), i);
        }
        if (!s) {
            return s;
        }
    }
    document = std::move(work);
    return {};
}

// --- Merge Patch -----------------------------------------------------------------

void applyMergePatch(Value& target, const Value& patch) {
    const Object* p = patch.getObject();
    if (p == nullptr) {
        target = patch;
        return;
    }
    if (!target.isObject()) {
        target = Value::object();
    }
    Object& t = *target.getObject();
    for (const auto& m : *p) {
        if (m.second.isNull()) {
            t.erase(m.first);
        } else if (Value* existing = t.find(m.first)) {
            applyMergePatch(*existing, m.second);
        } else {
            Value fresh;
            applyMergePatch(fresh, m.second);
            t.set(m.first, std::move(fresh));
        }
    }
}

namespace {
bool containsNullMember(const Value& v) {
    if (const Object* o = v.getObject()) {
        for (const auto& m : *o) {
            if (m.second.isNull() || containsNullMember(m.second)) {
                return true;
            }
        }
    }
    return false;
}
} // namespace

SerializationResult<Value> createMergePatch(const Value& from, const Value& to) {
    const Object* f = from.getObject();
    const Object* t = to.getObject();
    if (f == nullptr || t == nullptr) {
        if (containsNullMember(to)) {
            return makeError(SerializationErrorCode::Unsupported, "merge patch cannot set object members to null");
        }
        return to;
    }
    Object patch;
    for (const auto& m : *f) {
        if (!t->contains(m.first)) {
            patch.set(m.first, Value());
        }
    }
    for (const auto& m : *t) {
        if (m.second.isNull()) {
            return makeError(SerializationErrorCode::Unsupported,
                             std::format("merge patch cannot set member \"{}\" to null", m.first));
        }
        const Value* old = f->find(m.first);
        if (old == nullptr) {
            if (containsNullMember(m.second)) {
                return makeError(SerializationErrorCode::Unsupported, "merge patch cannot set object members to null");
            }
            patch.set(m.first, m.second);
        } else if (!(*old == m.second)) {
            auto sub = createMergePatch(*old, m.second);
            if (!sub) {
                return sub;
            }
            patch.set(m.first, std::move(*sub));
        }
    }
    return Value(std::move(patch));
}

} // namespace serivexa::json
