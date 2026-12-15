# Serivexa v0.2.0 성능 벤치마크 결과

## 측정 환경

- **OS / CPU**: Windows 11 x64
- **컴파일러**: MSVC 19.44.35228 (VS 2022 17.14), C++23 (`/std:c++latest`), Release (`/O2`)
- **의존성**: Axiontela `0.3.0` (`windows-x64-msvc` 정적 패키지)
- **비교 대상**: `nlohmann/json` 3.12.0 (동일 구조화 문서 입력 기준)
- **하네스**: `benchmarks/bench_main.cpp` (워밍업 1회 + 5~50회 반복, 전역 `operator new` 할당 계측)

## 1. 최적화 전후 비교 (v0.2.0 개발 중)

`json::appendDouble` / `appendExponent` 의 임시 `std::string::reserve(20)` 힙 할당을 스택 버퍼(`char[32]`, `std::to_chars`)로 교체하고 `FieldPath::pushKey` 를 비할당 `std::string_view` 로 전환한 결과:

| 항목 | 최적화 전 Avg / 처리량 | 최적화 후 Avg / 처리량 | 최적화 전 Allocs | 최적화 후 Allocs | 개선율 |
|---|---|---|---|---|---|
| JSON Write 1 MB | 11.222 ms (80.7 MB/s) | **5.239 ms (172.9 MB/s)** | 31,107 | **35** | **2.14x 속도, 889x 할당 감소** |
| JSON Write 10 MB | 117.417 ms (80.3 MB/s) | **57.721 ms (163.3 MB/s)** | 310,733 | **41** | **2.03x 속도, 7,579x 할당 감소** |

## 2. 최종 Release 벤치마크 측정치 (Serivexa v0.2.0)

| Benchmark | Data Size | Avg | P95 | P99 | Throughput | Allocs | AllocBytes |
|---|---:|---:|---:|---:|---:|---:|---:|
| Serivexa JSON Parse 1KB | 0.9 KB | 0.016 ms | 0.016 ms | 0.017 ms | 53.5 MB/s | 224 | 30.5 KB |
| nlohmann JSON Parse 1KB | 0.9 KB | 0.015 ms | 0.015 ms | 0.022 ms | 56.6 MB/s | 191 | 9.1 KB |
| Serivexa JSON Write 1KB | 0.9 KB | 0.006 ms | 0.006 ms | 0.006 ms | 146.4 MB/s | 18 | 4.0 KB |
| nlohmann JSON Write 1KB | 0.9 KB | 0.004 ms | 0.004 ms | 0.004 ms | 231.9 MB/s | 12 | 4.0 KB |
| Serivexa SVXB Decode 1KB | 0.8 KB | 0.005 ms | 0.005 ms | 0.005 ms | 175.8 MB/s | 30 | 7.8 KB |
| Serivexa SVXB Encode 1KB | 0.8 KB | 0.003 ms | 0.003 ms | 0.005 ms | 269.1 MB/s | 21 | 4.0 KB |
| Serivexa JSON Parse 100KB | 86.9 KB | 1.433 ms | 1.503 ms | 1.503 ms | 59.2 MB/s | 17,509 | 2,539.7 KB |
| nlohmann JSON Parse 100KB | 86.9 KB | 1.492 ms | 1.555 ms | 1.555 ms | 56.9 MB/s | 15,233 | 800.5 KB |
| Serivexa JSON Write 100KB | 86.9 KB | 0.473 ms | 0.546 ms | 0.546 ms | 179.5 MB/s | 29 | 301.8 KB |
| nlohmann JSON Write 100KB | 86.9 KB | 0.307 ms | 0.368 ms | 0.368 ms | 276.4 MB/s | 23 | 301.8 KB |
| Serivexa SVXB Decode 100KB | 79.9 KB | 0.494 ms | 0.583 ms | 0.583 ms | 157.7 MB/s | 2,283 | 682.5 KB |
| Serivexa SVXB Encode 100KB | 79.9 KB | 0.199 ms | 0.202 ms | 0.202 ms | 391.6 MB/s | 32 | 313.4 KB |
| Serivexa JSON Parse 1MB | 927.4 KB | 13.998 ms | 14.210 ms | 14.210 ms | **64.7 MB/s** | 178,721 | 25,486.4 KB |
| nlohmann JSON Parse 1MB | 927.4 KB | 16.449 ms | 17.656 ms | 17.656 ms | 55.1 MB/s | 155,423 | 7,921.1 KB |
| Serivexa JSON Write 1MB | 927.4 KB | 5.239 ms | 5.416 ms | 5.416 ms | 172.9 MB/s | 35 | 3,429.1 KB |
| nlohmann JSON Write 1MB | 927.4 KB | 3.799 ms | 4.106 ms | 4.106 ms | 238.4 MB/s | 29 | 3,429.1 KB |
| Serivexa SVXB Decode 1MB | 825.7 KB | 6.395 ms | 6.566 ms | 6.566 ms | **126.1 MB/s** | 23,310 | 6,979.7 KB |
| Serivexa SVXB Encode 1MB | 825.7 KB | 2.528 ms | 2.762 ms | 2.762 ms | **319.0 MB/s** | 38 | 3,562.0 KB |
| Serivexa JSON Parse 10MB | 9,651.6 KB | 143.269 ms | 144.692 ms | 144.692 ms | **65.8 MB/s** | 1,786,542 | 256,641.7 KB |
| nlohmann JSON Parse 10MB | 9,651.6 KB | 162.218 ms | 163.986 ms | 163.986 ms | 58.1 MB/s | 1,553,535 | 80,247.6 KB |
| Serivexa JSON Write 10MB | 9,651.6 KB | 57.721 ms | 59.374 ms | 59.374 ms | 163.3 MB/s | 41 | 39,049.3 KB |
| nlohmann JSON Write 10MB | 9,651.6 KB | 44.310 ms | 45.779 ms | 45.779 ms | 212.7 MB/s | 35 | 39,049.3 KB |
| Serivexa SVXB Decode 10MB | 8,392.7 KB | 59.312 ms | 63.982 ms | 63.982 ms | **138.2 MB/s** | 233,025 | 69,784.9 KB |
| Serivexa SVXB Encode 10MB | 8,392.7 KB | 32.003 ms | 34.910 ms | 34.910 ms | **256.1 MB/s** | 43 | 27,042.5 KB |
| Serivexa JSONL Stream 10k | 438.4 KB | 6.850 ms | 6.893 ms | 6.893 ms | 62.5 MB/s | 120,001 | 11,492.4 KB |
| Batch SVXB Sequential (2000×1KB) | 1,697.3 KB | 6.817 ms | 7.380 ms | 7.380 ms | 286.5 MB/s | 42,000 | 8,050.8 KB |
| Batch SVXB Parallel 4T (2000×1KB) | 1,697.3 KB | **1.467 ms** | 1.838 ms | 1.838 ms | **1,129.8 MB/s** | 42,000 | 8,050.8 KB |

## 3. 정적 라이브러리 크기 변화 (Release, Windows x64 MSVC)

| 라이브러리 | v0.1.0 | v0.2.0 | 증감 |
|---|---:|---:|---:|
| `SerivexaBase.lib` | 3,542,786 B | 3,565,392 B | +22,606 B (+0.6%) |
| `SerivexaDataModel.lib` | 3,663,620 B | 4,115,864 B | +452,244 B (+12.3%) |
| `SerivexaBinary.lib` | 4,279,108 B | 4,342,458 B | +63,350 B (+1.5%) |
| `SerivexaJson.lib` | 11,247,034 B | 11,405,264 B | +158,230 B (+1.4%) |
| **합계** | **22,732,548 B** | **23,428,978 B** | **+696,430 B (+3.1%)** |
