# 개발 기록

## v0.2.0 — 2026-12-15

### 환경

Windows 11 x64, Visual Studio 2022 Community (MSVC 19.44.35228), CMake + Ninja Multi-Config, Axiontela **0.3.0**
(로컬 검증 패키지 `Axiontela-0.3.0-windows-x64-msvc.zip`, SHA-256 `fcfab6db…c04761`). Sandbox 오라클: `E:/source/Sandbox-serivexa`.

### 실행한 검증과 결과

| 검증 | 결과 |
|---|---|
| `ctest --preset windows-msvc-debug` | **14/14 통과** (신규 단위 테스트 5개 파일 포함, SandboxOracle · ModuleDependencies 린트 통과) |
| `ctest --preset windows-msvc-release` | **14/14 통과** (전체 2.80초, FuzzSmoke 20,000회 0.12초 위반 0) |
| 경고 | `/W4 /permissive- /WX` 경고 0 |
| `SerivexaBenchmarks` (Release) | 1 MB JSON Parse 64.7 MB/s (nlohmann 55.1 MB/s), 1 MB JSON Write 172.9 MB/s (최적화 전 80.7 MB/s 대비 2.14x, 할당 31,107 → 35회), SVXB Encode 319.0 MB/s, Batch 4T 1,129.8 MB/s ([BENCHMARK_RESULTS](performance/BENCHMARK_RESULTS.md)) |
| `tools/package.cmake` | `Serivexa-0.2.0-windows-x64-msvc.zip` (`a10c76ee…49a68da`) + symbols (`62299483…cc33a3f`), manifest 에 Axiontela 0.3.0 exact 기록 |
| `tools/test_consumer.cmake` | 체크섬 48파일 OK, 소스 유출 0, `find_package` Debug/Release 2/2 통과, `LOCKFILE` (빈 캐시 file:// 다운로드 + SHA-256) Debug/Release 2/2 통과 |

### 실행하지 않은 것 / 보류 사항 (정직하게)

- **Linux (GCC/Clang + ASan/UBSan + libFuzzer) · macOS arm64** 는 로컬 Windows 환경에서 실행하지 않았다. Axiontela v0.3.0 GitHub Release 바이너리 공개 후 `axiontela.lock.json` 에 Linux/macOS HTTPS URL 및 SHA-256 을 등록하고 CI 에서 검증해야 한다.
- Windows MSVC ASan 프리셋(`windows-msvc-asan`)은 Axiontela 정적 패키지가 비-ASan 으로 빌드되어 있어 별도 실행하지 않았다.

---

## v0.1.0 — 2026-12-09

### 환경

Windows 11, Visual Studio 2022 Community (MSVC 19.44.35228), CMake + Ninja Multi-Config, Axiontela 0.1.0
(windows-x64-msvc 릴리스 패키지, SHA-256 `3bf6b08b…1bca` 확인). Sandbox 오라클: `blackvrice/Sandbox` `1157d83`.

### 실행한 검증과 결과

| 검증 | 결과 |
|---|---|
| `ctest --preset windows-msvc-debug` (`-DSERIVEXA_SANDBOX_DIR` 포함) | **14/14 통과** — Base · DataModel · Archive · Binary · Json · Compatibility · Security · Integration · FuzzSmoke · SandboxOracle · ModuleDependencies · ModuleDependenciesSelftest · Example ×2 |
| `ctest --preset windows-msvc-release` | **14/14 통과** |
| `BUILD_SHARED_LIBS=ON` (Windows DLL, Debug, 오라클 제외) | **13/13 통과** |
| 경고 | `/W4 /permissive- /WX` 에서 경고 0 |
| `tools/package.cmake` | `Serivexa-0.1.0-windows-x64-msvc.zip` (+ symbols, .sha256), manifest 에 Axiontela 0.1.0 exact 의존 기록 |
| `tools/test_consumer.cmake` | 체크섬 전체 일치 · 소스 유출 없음 · find_package 모드 Debug/Release 2/2 · 잠금 파일 모드 (file:// 다운로드 → SHA-256 → 빈 캐시 설치) Debug/Release 2/2 |
| Sandbox 오라클 | 바이너리: 샘플 2 + 무작위 4,000 바이트 동일, 변형 2만 개 수용 / 거절 전부 일치 (5,213 / 14,787). JSON: 무작위 2,000 + 샘플 `dump()` · `dump(2)` 바이트 동일 (NlohmannCompatible) |
| nlohmann 상호 운용 | 무작위 문서 3,000 (compact · indent 2 · ensure_ascii) 동일, double 20만 개 NlohmannCompatible 전부 동일 / Shortest 217개 다름 (항상 더 짧고 왕복 동일) |
| Genesyra golden JSON 4개 | 읽고 다시 쓰기 바이트 동일 |
| 퍼저 | 20,000 회, 위반 0 (SVXB 수용 2,127 · JSON 수용 2,196) |

### 실행하지 않은 것 (정직하게)

- **Linux (GCC 14 · Clang 19 · ASan/UBSan) · macOS 빌드는 로컬에서 돌리지 않았다.** CI (`.github/workflows/ci.yml`) 에
  구성했고, 첫 push 의 CI 결과로 확인한다.
- Sandbox 의 전체 테스트 스위트는 다시 돌리지 않았다 (Sandbox 코드를 바꾸지 않았다). Axiontela 문서 기록은 139/140.
- 잠금 파일의 잘못된 체크섬 거절은 Axiontela 와 같은 코드 경로라 따로 음성 테스트를 두지 않았다.
- 성능 측정 (벤치마크) 은 하지 않았다 — v0.2.

### 개발 중 발견하고 고친 것

- `SerializationTraits` 분기 람다가 템플릿이 아니어서 버려진 `if constexpr` 가지가 인스턴스화됨 (MSVC C2039) → 템플릿 람다.
- `Object::sortKeys` 가 배열 안의 객체를 정렬하지 않음 → `Value::sortKeysRecursive`.
- JSON 작성기가 출력 상한을 값을 쓰기 **전에만** 검사 → 매 쓰기 뒤 검사.
- 해석 오류에 필드 경로가 없음 → 성공 경로 비용 없이 (키 위치만 기록) 오류 시 JSON Pointer 생성.
- 짝 없는 서로게이트 이스케이프의 오류 코드 `InvalidUtf8` → `InvalidEscape`.
- `ensureAscii` 가 DEL (0x7F) 을 이스케이프하지 않음 (nlohmann 은 한다) → 상호 운용 테스트로 발견.
- nlohmann Grisu2 와 최단 표기의 자릿수 차이 (0.11%) → 오라클로 발견, `DoubleFormat::NlohmannCompatible` 추가.
- `std::monostate` · `std::unordered_set` 미지원 → 추가 (해시 집합은 정렬해 씀).
- 퍼저가 F32 태그의 비정규 재인코딩을 보고 → 명세에 예외로 명시하고 성질을 정확히 함.
- 소비자 스크립트를 `build.cmd` 로 감쌀 때 cmd 가 `-D…=…` 를 자름 → 따옴표 (AGENTS.md).

### 다음 버전으로 넘긴 것

[ROADMAP](roadmap/ROADMAP.md) v0.2: 마이그레이션 체인, 필드 검증기 (범위), 스트리밍 · JSON Lines, HashSink,
벤치마크, libFuzzer, Linux · macOS 패키지 릴리스.
