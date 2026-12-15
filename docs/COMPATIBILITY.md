# 호환성

## 1. Genesyra (Sandbox) 와의 호환 — 측정 결과

기준: `github.com/blackvrice/Sandbox` 커밋 `1157d83` (Axiontela 통합 판, `SBX_USE_AXIONTELA=1`).
오라클 테스트 `tests/compatibility/test_sandbox_oracle.cpp` 는 Sandbox 의 실제 `BinaryCodec.hpp` · `JsonVisitor.hpp`
(+ Sandbox 가 vendoring 한 nlohmann 3.12) 를 함께 컴파일해 비교한다 (`-DSERIVEXA_SANDBOX_DIR=<체크아웃>`).

| 항목 | 결과 (Windows MSVC 19.44, Debug · Release) |
|---|---|
| 컴포넌트 바이너리 (`componentToBinary` ↔ `legacy::serialize`) | 고정 샘플 2종 + 무작위 4,000개 **바이트 동일**, 양방향 디코드 동일 |
| 변형 입력 2만 개의 수용 / 거절 | **전부 일치** (둘 다 수용 5,213 · 둘 다 거절 14,787), 수용 시 결과 동일 |
| JSON 출력 (`componentToJson(...).dump()` / `dump(2)`) | `sortKeys + DoubleFormat::NlohmannCompatible` 로 무작위 2,000개 + 샘플 **바이트 동일** |
| JSON 읽기 | 서로의 출력을 읽어 같은 값. 없는 키 = 기본값 유지 (`MissingFieldPolicy::KeepDefault`), 모르는 키 = 오류 — Sandbox 규칙과 같다 |
| Sandbox golden JSON 4개 (`tests/golden/*.json`) | 읽고 `indent 2` 로 다시 쓰면 **바이트 동일** (`tests/data/genesyra/`) |

Sandbox 가 없어도 형식이 고정되도록 오라클이 만든 바이트를 `tests/compatibility/test_legacy_golden.cpp` 에 담았다.

### 차이 (의도된 것)

| 항목 | Sandbox | Serivexa | 대응 |
|---|---|---|---|
| double 자릿수 | Grisu2 (드물게 최단보다 1자리 김) | 기본 `Shortest` | 같은 바이트가 필요하면 `DoubleFormat::NlohmannCompatible`. 무작위 20만 개 중 217개 (0.11%) 가 다르고, 다를 때 Serivexa 가 항상 짧으며 둘 다 같은 double 로 돌아온다 |
| JSON 키 순서 | `json` = 정렬, `ordered_json` = 삽입 순 | 기본 삽입 순, `sortKeys` 로 정렬 | 파일마다 맞춰 고른다 |
| 비유한 수 | nlohmann 은 `null` 로 쓴다 | 기본 오류 | `NonFinitePolicy::Null` |
| 잘못된 UTF-8 쓰기 | nlohmann 은 예외 | 오류 값 (`InvalidUtf8`) | — |
| 오류 표현 | `Error{code, message, context "a.b"}` | `SerializationError` (JSON Pointer `/a/b`, 줄:열, 오프셋) | `toAxiontelaError()` |
| 범위 메타 (`FieldMeta.range`) | JsonReader 가 검사 | 없음 (v0.1) | 이전 시 검증 단계에서 (MIGRATION 4장) |

## 2. nlohmann/json 과의 호환

`tests/compatibility/test_nlohmann_interop.cpp` (nlohmann 3.12.0, 테스트 전용 vendoring):

- 무작위 문서 3,000개: `dump()` · `dump(2)` · `dump(-1, ' ', true)` (ensure_ascii) 와 바이트 동일 (`sortKeys` + `NlohmannCompatible`).
- 서로의 출력을 해석해 같은 값. 까다로운 입력 (`-0`, `1E+2`, `5e-324`, 서로게이트 쌍, 64비트 경계 정수) 의 결과 일치,
  잘못된 입력 10종은 둘 다 거절.
- 무작위 double 20만 개: `NlohmannCompatible` 은 **전부 동일**, `Shortest` 는 위 표대로.

## 3. 표준

RFC 8259 (JSON), RFC 6901 (JSON Pointer), RFC 6902 (JSON Patch), RFC 7386 (JSON Merge Patch), RFC 4648 (Base64),
RFC 3629 (UTF-8) — 각 RFC 의 예제가 단위 테스트에 있다.

## 4. 플랫폼

| 플랫폼 | 상태 (v0.2.0) |
|---|---|
| Windows x64, MSVC 19.44 (VS 2022 17.14) | 로컬 빌드 · 전체 테스트 통과 (Debug · Release 14/14), 바이너리 패키지 및 소비자 검증 (find_package + lockfile) 통과 |
| Linux x64 GCC 14 / Clang 19 (+ ASan/UBSan) | CI 구성 — Axiontela v0.3.0 Linux 릴리스 패키지 공개 후 CI 검증 예정 ([DEVELOPMENT_LOG](DEVELOPMENT_LOG.md)) |
| macOS arm64 AppleClang | CI 구성 — Axiontela v0.3.0 macOS 릴리스 패키지 공개 후 CI 검증 예정 |

## 5. 버전 정책

- 0.x: MINOR 가 공개 API · ABI 를 바꿀 수 있다 (ABI 이름공간 `abi_v0_<minor>`). PATCH 는 호환.
- SVXB `formatVersion` 1 과 legacy 바이트는 고정 — 바꾸면 새 버전 번호 (golden 테스트가 지킨다).
- 패키지 하나는 정확히 한 Axiontela 버전과 짝 (`find_dependency(... EXACT)`).
