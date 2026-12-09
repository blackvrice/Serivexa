# API 참조 (v0.1.0)

모든 공개 이름은 `serivexa` 이름공간 (실제로는 ABI 인라인 이름공간 `serivexa::abi_v0_1`) 에 있다. 헤더는
`<serivexa/<module>/…>`. 실패할 수 있는 함수는 예외 대신 `SerializationResult<T>` (= `std::expected<T,
SerializationError>`) 또는 `Status` (= `SerializationResult<void>`) 를 돌려준다.

## Base — `Serivexa::Base`

| 헤더 | 이름 | 설명 |
|---|---|---|
| `base/Error.hpp` | `SerializationErrorCode` | `InvalidArgument` `UnexpectedEnd` `InvalidSyntax` `InvalidUtf8` `InvalidEscape` `InvalidNumber` `TypeMismatch` `OutOfRange` `PrecisionLoss` `NonFiniteNumber` `LimitExceeded` `DuplicateKey` `MissingField` `UnknownField` `InvalidHeader` `ChecksumMismatch` `VersionMismatch` `TrailingData` `InvalidValue` `Unsupported` `NotFound` `TestFailed` |
| | `SerializationError` | `code`, `message`, `fieldPath` (JSON Pointer, 예 `/players/3/name`), `source` (파일 이름 등), `byteOffset` (`kNoOffset` = 없음), `line` · `column` (텍스트, 1부터). `describe()` = `"InvalidSyntax: unexpected character 'x' [cfg.json:3:4, offset 16, at /a/1]"` 꼴, `toAxiontelaError()` |
| | `makeError`, `makeErrorAt`, `errorCodeName`, `toAxiontelaResult` | |
| `base/Options.hpp` | `SerializationLimits` | `maxInputBytes` 64 MiB · `maxDepth` 128 · `maxStringBytes` 16 MiB · `maxBinaryBytes` 16 MiB · `maxArrayElements` 1 Mi · `maxObjectMembers` 1 Mi · `maxTotalAllocation` 256 MiB · `maxOutputBytes` 256 MiB; `trusted()` |
| | `SerializationOptions` | `limits`, `deterministic`, `unknownFields` (`Error` · `Ignore`), `missingFields` (`Error` · `KeepDefault`), `source` |
| | `DataVersion`, `FieldId`, `TypeId::fromName`, `FormatType`, `Endian`, `Encoding` | |
| `base/Context.hpp` | `FieldPath`, `SerializationContext`, `DeserializationContext`, `DepthGuard` | 포맷 구현용 (경로 · 깊이 · 할당 예산) |
| `base/Utf8.hpp` | `findInvalidUtf8`, `isValidUtf8` | 엄격 (과잉 길이 · 서로게이트 · U+10FFFF 초과 거절) |
| `base/Base64.hpp` | `encodeBase64`, `appendBase64`, `decodeBase64` | RFC 4648, 엄격 (패딩 · 남는 비트 0) |
| `base/Version.hpp` (생성) | `kSdkVersion`, `kSdkVersionString`, `kAxiontelaVersionString`, `SERIVEXA_*` 매크로 | |

## DataModel — `Serivexa::DataModel`

`datamodel/Value.hpp`: `Value` — `Null` `Bool` `Int` (i64) `UInt` (u64) `Float` (f64) `String` `Binary` `Array` `Object`.

- 생성: 정수 (부호 있으면 `Int`, 없으면 `UInt`; bool · char 는 제외), `f64`/`f32`, 문자열, `Array{…}`, `Object{{"k", v}, …}`,
  `Value::binary(bytes)`, `Value::array()`, `Value::object()`.
- 검사: `type()`, `isNull()` … `isObject()`, `isInteger()`, `isNumber()`.
- 손실 없는 꺼내기: `asBool()` `asInt()` `asUInt()` `asDouble()` (|정수| ≤ 2^53 만) `asString()` `asBinary()` `as<T>()`
  (정수 범위 검사) → `SerializationResult`. 포인터 접근: `getBool()` … `getObject()` (타입이 다르면 `nullptr`).
- 탐색: `find(key)`, `at(key)` / `at(index)` (→ Result), `operator[]` (없으면 공유 null), `size()`.
- `Object`: 삽입 순서 보존, `find` `contains` `set` `insert` (중복 → `DuplicateKey`) `erase` `sortKeys(recursive)`. 16개
  이상이면 해시 색인. `operator==` 는 키 순서를 보지 않는다.
- `Value::operator==` 는 의미 비교 (`Int 1 == UInt 1`, Float 은 IEEE 비교). `sortKeysRecursive()`, `estimatedMemory()`.

## Archive — `Serivexa::Archive` (헤더 전용)

사용자 타입을 포맷과 무관하게 한 번 기술한다:

```cpp
struct Player {
    template <class Archive> void serialize(Archive& ar) {
        ar.field("id", id);
        ar.field("name", name);
        ar.fieldOr("level", level, 1);                         // 읽을 때 없으면 1
        ar.field("nick", nick, serivexa::FieldOptions{.optional = true});
    }
};
template <class Archive> void serialize(Archive& ar, Team& t);   // 또는 자유 함수 (ADL)
```

| 확장점 | 용도 |
|---|---|
| 멤버 `serialize(Archive&)` / 자유 `serialize(Archive&, T&)` | 구조체 (필드 이름 → 객체) |
| `TypeAdapter<T>` { `using Surrogate`; `toSurrogate`; `fromSurrogate` } | 다른 타입으로 표현 (Vec2 → `std::array<f32, 2>` 등) |
| `CustomSerializer<T>` { `static Status write(OutputArchive<Sink>&, const T&)`; `read` } | 완전한 제어 (실행 시 문맥 · 검증) |

지원 타입: `bool`, 모든 정수 (범위 검사), enum (바탕 정수), `f32`/`f64`, `std::string`, `std::string_view` (읽기는 빌린
뷰 — `toValue`/`fromValue` 에서만), `axiontela::FixedString<N>`, `ByteBuffer` (binary), `std::optional`, `std::variant`
(`[index, value]`), `std::monostate` (null), `std::pair` / `std::tuple` / `std::array` (고정 길이 배열), `std::vector`,
`axiontela::SmallVector`, `std::span` (쓰기), `std::set` / `std::unordered_set`,
`std::map` / `std::unordered_map` (문자열 키 → 객체, 그 밖의 키 → `[[k, v], …]`; 해시 컨테이너는 정렬해 쓴다),
`Value`, 중첩 구조체. 지원하지 않는 타입 (포인터, `char`) 은 `static_assert` 로 알린다.

- `OutputArchive<Sink>` / `InputArchive<Source>` — `field` · `fieldOr` · `write` · `read` · `status()` · `ok()`. 첫 오류에서
  멈추고 (이후 호출은 무시) 오류에 필드 경로를 붙인다.
- `archive/ValueArchive.hpp`: `toValue(obj, options)`, `fromValue(value, out, options, ValueReadOptions)`,
  `fromValue<T>(value)`. `ValueReadOptions{allowBorrowedStrings, acceptBase64Binary}`.
- `archive/FieldDescriptor.hpp`: `describeFields<T>()` → 필드 이름 · 순서 · 종류 · optional 여부 (도구 · 스키마 생성용).
- 새 포맷 구현: Sink/Source 프로토콜은 `archive/Archive.hpp` 머리 주석에 있다.

## Binary — `Serivexa::Binary`

`binary/Binary.hpp` (SVXB, [형식](FORMAT_SPECIFICATION.md#1-svxb--serivexa-binary-v1)):

| 함수 | |
|---|---|
| `serialize(obj, WriteOptions)` → `SerializationResult<std::vector<u8>>` | `serializeTo(obj, out, …)` 은 덧붙이고 실패 시 되돌린다 |
| `deserialize<T>(bytes, ReadOptions)` / `deserializeInto(bytes, obj, …)` | |
| `encode(Value, …)` / `decode(bytes, …)` → `Decoded{value, dataVersion}` | 동적 문서 |
| `readHeader(bytes)` → `Header{formatVersion, flags, dataVersion, payloadOffset, payloadSize}` | |

`WriteOptions{serialization, header = true, checksum = false, dataVersion, sortKeys}`,
`ReadOptions{serialization, header = true, requireChecksum = false}`.
`binary/Endian.hpp`: `storeLE/BE`, `loadLE/BE`, `store/load(Endian)`, `zigzagEncode/Decode`, `varintSize`.

`binary/LegacyCodec.hpp` (`serivexa::binary::legacy`, Genesyra 와이어 형식): `serialize` · `serializeTo` · `deserialize<T>` ·
`deserializeInto`, `Options{maxSmallVectorElements = 4096, maxVectorElements, maxStringBytes, maxDepth, userData, source}`.
`userData` 는 `CustomSerializer` 가 `ar.userData()` 로 받는 실행 시 문맥 (예: EntityRefCodec).

## Json — `Serivexa::Json`

| 헤더 | 이름 |
|---|---|
| `json/Json.hpp` | `serialize` · `serializeTo` · `deserialize<T>` · `deserializeInto` (객체 매핑) |
| `json/JsonReader.hpp` | `parse(text, ParseOptions)` → `Value`; `parse(text, JsonHandler&, …)` (SAX); `ParseOptions{serialization, duplicateKeys, bigIntegers, allowComments, allowTrailingCommas, allowByteOrderMark, acceptBase64Binary; jsonc()}` |
| `json/JsonWriter.hpp` | `write(Value, WriteOptions)` · `writeTo`; `WriteOptions{indent = -1, indentChar, sortKeys, ensureAscii, nonFinite, binary, doubleFormat, serialization}`; `appendDouble`, `appendQuoted`; `JsonWriter` (Sink) |
| `json/JsonPointer.hpp` | `JsonPointer::parse/toString/parent/child/resolve/get` (RFC 6901), `parseArrayIndex`, `applyPatch` (RFC 6902, 원자적 — 실패 시 문서 그대로, 오류 경로 `/<연산 번호>`), `applyMergePatch` · `createMergePatch` (RFC 7386) |

## 링크

`Serivexa::Core` = 켜진 모든 모듈. 모듈만 골라 링크해도 된다 (의존 모듈과 Axiontela 는 자동으로 따라온다):
Json → Archive → DataModel → Base, Binary → Archive.
