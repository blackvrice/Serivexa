# Serivexa 1.0.0 릴리스 추적 문서

- **시작 커밋**: `9886a60` (`Serivexa 0.3.0`, `Axiontela 1.0.0`)
- **목표 버전**: `Serivexa 1.0.0` (`abi_v1`, `SERIVEXA_ABI_TAG="1"`, `SameMajorVersion`, C11 ABI `v1`)
- **적용 의존성**: `Axiontela 1.0.2` (로컬 커밋 `04a526e`, `abi_v1`, `E:/source/Axiontela/out/packages/Axiontela-1.0.2-windows-x64-msvc`)
- **현재 판정**: **검증 대기** (로컬 Windows x64 MSVC 100% 통과; 원격 GitHub Actions Linux/macOS CI 및 `Axiontela 1.0.2` 원격 릴리스 URL 게시 대기)

## 단계별 추적표

| 단계 | 항목 | 상태 | 근거 경로 / 실행 결과 |
|---|---|---|---|
| 0 | 기준선 확보 (`9886a60`, Debug/Release 14/14, golden, Release 벤치마크) | 완료 | `build/windows-msvc`, `tests/data/genesyra/`, `build/bench-baseline` |
| 1 | Axiontela 1.0.2 전환 (`SOURCE` 격리 + `SYSTEM` 로컬 1.0.2 + `SameMajorVersion` ABI 검사) | 완료 (로컬) / 차단 (원격 URL) | `CMakeLists.txt`, `cmake/SerivexaConfig.cmake.in`. 원격 `Axiontela 1.0.2` Release URL 미게시로 `LOCKFILE` 원격 다운로드 및 `axiontela.lock.json` 원격 URL 갱신은 `차단` |
| 2 | v0.3 완결(`FormatCapabilities`, `detectFormat`) + v0.4 스키마(`SchemaRegistry`, `analyzeCompatibility`) + 3종 포맷 예제 | 완료 | `include/serivexa/base/FormatCapabilities.hpp`, `include/serivexa/archive/SchemaRegistry.hpp`, `examples/multi_format_roundtrip.cpp`, `test_format_capabilities.cpp`, `test_schema_batch.cpp` |
| 3 | v0.5 성능 개선 (`BatchCodec` 선택적 `JobSystem*` 주입, 워커 0/1/4 결정론 + Release 벤치마크 비교) | 완료 | `include/serivexa/archive/BatchCodec.hpp`, `build/bench-v100` (1MB JSON Parse 35.0 MB/s, Write 101.1 MB/s, 10MB SVXB Encode 178.8 MB/s) |
| 4 | v0.6 공통 `Value` Delta/Diff/Patch/`IncrementalSnapshot` | 완료 | `include/serivexa/datamodel/Delta.hpp`, `tests/unit/test_delta.cpp` |
| 5 | v0.7 텍스트 포맷 — `Csv` 선택 모듈 (`Serivexa::Csv`) | 완료 | `cmake/SerivexaModuleGraph.cmake`, `include/serivexa/csv/Csv.hpp`, `src/csv/Csv.cpp`, `tests/unit/test_csv.cpp` |
| 6 | v0.8 신뢰성·보안·퍼징·ASan 검증 (Windows MSVC Debug/Release 17/17 + ASan 17/17) | 완료 (Windows) / 미검증 (Linux/macOS) | `windows-msvc` Debug/Release 17/17 PASS, `windows-msvc-asan` (Axiontela 1.0.2 SOURCE+ASan) 17/17 PASS |
| 7 | v0.9 순수 C11 ABI (`Serivexa::C`) + 다언어 FFI 예제 | 완료 (C11, Python) / 구현 후 미검증 (C#, Rust, Nova) | `include/serivexa/serivexa_c.h`, `src/ffi/SerivexaC.cpp`, `tests/c_abi/test_serivexa_c.c`, `examples/ffi/python_ctypes_example.py` (실측 PASS), `csharp`/`rust`/`nova` 예제 작성 |
| 8 | v0.10 패키징·소비자(6종 단독/전체/C11 + 폴더 이동 재빌드) & v1.0.0 문서 동기화 | 완료 (Windows) / 차단 (LOCKFILE 원격 URL, 원격 CI) | `out/packages/Serivexa-1.0.0-windows-x64-msvc[.zip]`, `find_package` 6/6 Debug+Release PASS, 폴더 이동 재빌드 6/6 PASS |
