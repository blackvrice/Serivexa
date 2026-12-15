# 의존성

## 1. Axiontela (유일한 런타임 의존)

| 항목 | 값 |
|---|---|
| 버전 | **0.3.0** — `axiontela.lock.json` 에 고정 (최신 자동 사용 없음) |
| 받는 곳 | 로컬 검증 패키지 (`file:///E:/source/Axiontela/out/packages/Axiontela-0.3.0-windows-x64-msvc.zip`, SHA-256 `fcfab6db…c04761`); GitHub Release 공개 후 HTTPS URL 및 Linux/macOS 패키지 체크섬으로 교체 예정 |
| 검증 | 아카이브 SHA-256 (잠금 파일) → 캐시 `%LOCALAPPDATA%/axiontela/cache/Axiontela/0.3.0/<platform>/` |
| 쓰는 컴포넌트 | Base · Utility · Text · Serialization · Collections · Diagnostics (테스트는 Math, 벤치마크는 Task 도) |
| 연결 | `cmake/AxiontelaDependency.cmake` (Axiontela 가 배포하는 소비자 스크립트 그대로) |

### 모드 (`SERIVEXA_AXIONTELA_MODE`)

- `PACKAGE` (기본): 잠금 파일의 정확한 버전 · 체크섬. 바이너리 패키지 빌드는 이 모드 (또는 SYSTEM) 여야 한다.
- `SYSTEM`: 이미 설치된 Axiontela (`CMAKE_PREFIX_PATH` · `Axiontela_DIR`). 잠금 파일 버전과 다르면 configure 실패.
- `SOURCE`: 로컬 체크아웃 (`SERIVEXA_AXIONTELA_SOURCE_DIR`, 기본 `../Axiontela` 또는 `../CoreSDK`) 을 add_subdirectory —
  Axiontela 를 함께 고칠 때만. 프리셋 `windows-msvc-axiontela-source`, `linux-clang-asan`.

버전을 올리는 방법: 잠금 파일의 version · url · sha256 을 바꾸는 커밋 하나 → CI 전체 통과 → Serivexa MINOR 또는 PATCH
릴리스 (패키지의 `manifest.json` `dependencies` 와 `SerivexaConfig` 의 `find_dependency(Axiontela <ver> EXACT)` 가 함께 바뀐다).
되돌리기 = 잠금 파일을 되돌린다.

### Axiontela 에서 다시 쓰는 것 (중복 구현 금지)

| Serivexa 에서 | Axiontela |
|---|---|
| legacy 코덱 · SVXB 의 varint · zigzag · 고정 폭 LE · f32/f64 | `serialization/ByteStream.hpp` `ByteWriter` / `ByteReader` |
| 체크섬 · `TypeId::fromName` | `utility/Fnv1a.hpp` `fnv1a64` |
| UTF-8 디코드 · 인코드 | `text/Utf8.hpp` `decodeNext` · `append` |
| Genesyra 필드 타입 | `collections/FixedString.hpp`, `SmallVector.hpp` |
| 정수 별칭 · 오류 다리 | `base/Types.hpp`, `base/Error.hpp` (`toAxiontelaError`) |

### Axiontela 개선 요청 (Serivexa 가 대신 만들지 않고 기록만 한 것)

1. **`utf8::validate(std::string_view)`** — 첫 잘못된 바이트 위치를 돌려주는 엄격 검증. 지금 Serivexa 는 `decodeNext`
   를 돌며 "U+FFFD 이면서 3바이트가 아닌 경우" 로 오류를 판별한다 (`base/Utf8.hpp`) — 원본 U+FFFD 와 구분하는 우회.
2. **ByteStream 빅 엔디안 고정 폭** (`fixed32be` 등) 과 **독립 zigzag 함수** — 지금 `binary/Endian.hpp` 에 작은 헬퍼가 있다.
3. **BitWriter/BitReader 의 varint · 문자열 헬퍼** — 비트스트림 형식 (Genesyra 네트워크) 을 SDK 로 옮길 때 필요 (v0.3).
4. **스트림 추상화** (`ByteSink` / `ByteSource` 인터페이스, 파일 · 메모리) — 스트리밍 직렬화 (v0.2) 의 바탕.
5. ByteReader 에 **정규형 varint 모드** (과잉 길이 거절) — SVXB 디코더가 지금 직접 검사한다.

## 2. 빌드 · 테스트 전용 (배포 바이너리에 들어가지 않는다)

| 이름 | 버전 | 라이선스 | 위치 | 용도 |
|---|---|---|---|---|
| doctest | 2.5.0 | MIT | `tests/third_party/doctest` | 테스트 프레임워크 |
| nlohmann/json | 3.12.0 | MIT | `tests/third_party/nlohmann` | 호환성 오라클 (출력 · 해석 비교) |
| Sandbox (Genesyra) | 체크아웃 (선택) | — | `-DSERIVEXA_SANDBOX_DIR` | 실제 BinaryCodec · JsonVisitor 와 바이트 비교 |

## 3. 소스에 포함된 서드파티 코드

`src/json/Grisu2.inl` — nlohmann/json 3.12.0 의 Grisu2 (Florian Loitsch 2009, Niels Lohmann), MIT.
`DoubleFormat::NlohmannCompatible` 에만 쓰인다. 고지는 [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).
