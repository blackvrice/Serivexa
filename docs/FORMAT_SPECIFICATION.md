# 형식 명세 (v0.1.0)

Serivexa 가 읽고 쓰는 세 가지 바이트 형식. 이 문서의 바이트 예시는 테스트의 golden 값과 같다
(`tests/unit/test_binary.cpp`, `tests/compatibility/test_legacy_golden.cpp`).

## 1. SVXB — Serivexa Binary v1

자기 기술 (self-describing) 태그 형식. 필드 이름과 타입 태그를 싣기 때문에 스키마 없이 `Value` 로 읽을 수 있고,
구조체 필드의 추가 · 순서 변경에 견딘다 (필드 정책은 `UnknownFieldPolicy` · `MissingFieldPolicy`).

### 1.1 프레임

| 필드 | 크기 | 내용 |
|---|---|---|
| magic | 4 | `53 56 58 42` (`"SVXB"`) |
| formatVersion | u8 | `1`. 다른 값 → `VersionMismatch` |
| flags | u8 | bit0 = 체크섬 있음. 정의되지 않은 비트가 켜져 있으면 → `InvalidHeader` |
| dataVersion | varint | 응용의 스키마 버전 (`DataVersion`, u32 범위). SDK 는 해석하지 않는다 |
| payloadLength | varint | payload 바이트 수 |
| payload | payloadLength | 값 하나 (1.2) |
| checksum | 8 (flags bit0 일 때) | payload 의 FNV-1a 64 (리틀 엔디안). 헤더는 포함하지 않는다 |

- 프레임 뒤에 바이트가 남으면 `TrailingData`. 길이가 실제보다 크면 `UnexpectedEnd`.
- `ReadOptions::requireChecksum` 이면 체크섬 없는 프레임은 `InvalidHeader`.
- 체크섬은 우발적 손상 검출용이다 (암호학적 무결성이 아니다 — [SECURITY.md](SECURITY.md)).
- `WriteOptions::header = false` / `ReadOptions::header = false` 는 payload 만 쓰고 읽는다 (상위 프로토콜이 프레임을 갖는 경우).

### 1.2 값

varint = 부호 없는 LEB128 (7비트씩, 이어짐 비트 0x80, 최대 10바이트).

| 태그 | 이름 | 뒤따르는 것 | Value |
|---|---|---|---|
| `00` | Null | — | null |
| `01` | False | — | false |
| `02` | True | — | true |
| `03` | NegInt | varint *n* | 정수 −1 − *n* (음수만) |
| `04` | UInt | varint | 0 이상 정수 |
| `05` | F64 | 8바이트 IEEE 754 LE | double (NaN 비트 보존) |
| `06` | F32 | 4바이트 IEEE 754 LE | double 로 읽는다 (구조체의 `f32` 필드는 F32 로 쓴다) |
| `07` | String | varint 길이 + UTF-8 바이트 | string |
| `08` | Binary | varint 길이 + 바이트 | binary |
| `09` | Array | varint 개수 + 값들 | array |
| `0A` | Object | varint 개수 + (varint 키 길이 + UTF-8 키 + 값) 들 | object (순서 보존) |

예: `-129` → `03 80 01`, `300` → `04 AC 02`, `{"a": true}` → `0A 01 01 61 02`, 프레임 (`true`, 체크섬, dataVersion 3) →
`53 56 58 42 01 01 03 01 02` + FNV-1a64(`02`) LE.

### 1.3 정규형 (canonical)

인코더는 정규형만 쓰고, 디코더는 정규형이 아닌 입력을 거절한다 — 같은 값은 같은 바이트 하나뿐이다
(F32 태그 예외는 아래):

- varint 는 최소 길이 (`80 00` 같은 과잉 길이 → `InvalidValue`), 10번째 바이트가 u64 를 넘으면 `OutOfRange`.
- 0 이상의 정수는 반드시 UInt (`04`), 음수만 NegInt (`03`). NegInt 가 i64 최소값 아래면 `OutOfRange`.
- 객체 키 중복 → `DuplicateKey`. 문자열 · 키의 잘못된 UTF-8 → `InvalidUtf8`. 정의되지 않은 태그 → `InvalidValue`.
- 결정론 모드 (`SerializationOptions::deterministic` 또는 `WriteOptions::sortKeys`) 는 모든 객체 키를 바이트 순으로 정렬한다.
  해시 컨테이너 (`unordered_map` · `unordered_set`) 는 모드와 무관하게 항상 키 · 원소 순서로 쓴다.
- F32 는 디코드하면 double 이 되므로 `Value` 를 거쳐 다시 쓰면 F64 로 바뀐다. 객체 매핑 (`deserialize<T>` →
  `serialize`) 은 F32 를 유지한다.

### 1.4 상한

모든 길이 · 개수는 할당 전에 남은 바이트 수와 `SerializationLimits` (maxDepth · maxStringBytes · maxBinaryBytes ·
maxArrayElements · maxObjectMembers · maxTotalAllocation · maxInputBytes) 로 검사한다.

## 2. JSON

- 해석: RFC 8259 엄격. 주석 · 끝 쉼표 · BOM 은 옵션 (`ParseOptions::jsonc()`, `allowByteOrderMark`). 잘못된 UTF-8,
  짝 없는 서로게이트 (`\uD800`), 제어 문자, 선행 0, `NaN`/`Infinity` 는 오류. 중복 키는 기본 오류 (`FirstWins` ·
  `LastWins` 선택). 64비트를 넘는 정수는 기본 `OutOfRange` (`BigIntegerPolicy::AsDouble` 선택). double 범위를 넘는
  수는 `NonFiniteNumber`, 아래는 ±0.
- 숫자 → Value: 정수 표기 (소수점 · 지수 없음) 는 `Int` (음수) / `UInt`, 그 밖은 `Float`. `-0` 은 정수 0 (nlohmann 과 같다).
- 출력 배치는 `nlohmann::json::dump(indent)` 와 같다: 압축은 공백 없음, 들여쓰기는 `": "` 와 줄바꿈, 빈 컨테이너는
  `[]` · `{}`, 제어 문자는 소문자 `\u00xx`, `ensureAscii` 는 `\uXXXX` (U+10000 이상은 서로게이트 쌍, DEL 도 이스케이프).
- double 표기: 소수점 위 자리 수 *n* 이 −4 < *n* ≤ 15 이면 고정 소수점 (정수 값은 `.0` 을 붙인다), 그 밖은
  `d.ddde±XX` (지수 최소 2자리). 자릿수는 `DoubleFormat::Shortest` (기본, `std::to_chars` 최단 왕복) 또는
  `NlohmannCompatible` (nlohmann 의 Grisu2 — 바이트 단위로 같다, [COMPATIBILITY.md](COMPATIBILITY.md)).
- 비유한 수는 기본 오류 (`NonFinitePolicy::Null` 선택). binary 는 기본 오류 (`BinaryPolicy::Base64String` → RFC 4648
  Base64 문자열; 읽을 때 `acceptBase64Binary`).
- 키 순서: 기본은 입력 · 필드 순서 (nlohmann `ordered_json` 과 같은 결과), `sortKeys` 는 바이트 순 정렬 (nlohmann `json` 과 같은 결과).
- 객체 매핑의 규칙: `std::variant` 는 `[index, value]`, `std::pair` · `std::tuple` · `std::array` 는 배열, 키가 문자열이
  아닌 맵은 `[[key, value], …]`, enum 은 바탕 정수, `std::optional` 의 빈 값은 `null`.

## 3. Genesyra legacy 바이너리 (`serivexa::binary::legacy`)

Sandbox `core/serialization/BinaryCodec.hpp` 의 컴포넌트 와이어 형식과 바이트 단위로 같다 (오라클 테스트로 검증).
스키마 없음 — 필드 이름 · 태그 · 개수 없이 선언 순서대로 값만 쓴다.

| 타입 | 바이트 |
|---|---|
| bool | 1바이트 0/1 (읽을 때 2 이상 → `InvalidValue`) |
| 부호 없는 정수 | varint (과잉 길이 허용 — Sandbox ByteReader 와 같다) |
| 부호 있는 정수 | zigzag varint. 대상 타입 범위 밖 → `OutOfRange` |
| enum | 바탕 타입 규칙 |
| f32 / f64 | IEEE 754 비트 그대로 4 / 8바이트 LE |
| `FixedString<N>` · `std::string` | varint 길이 + 바이트 (용량 초과 → `OutOfRange`) |
| `std::array<T, N>` | 원소 N 개 (개수 없음) |
| `SmallVector<T, N>` · `std::vector<T>` | varint 개수 + 원소 (개수 > 4096 → `LimitExceeded`; 상한은 `legacy::Options`) |
| 사용자 타입 | `serialize` 의 필드 순서. Vec2 · EntityId 같은 Genesyra 타입은 `TypeAdapter` / `CustomSerializer` 로 지정 |

읽기는 입력을 정확히 다 소비해야 한다 (남으면 `TrailingData`). 실패 시 대상 객체는 일부만 바뀌었을 수 있다
(Sandbox 와 같다) — 결과를 버린다.
