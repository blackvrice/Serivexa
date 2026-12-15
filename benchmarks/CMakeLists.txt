# Serivexa 성능 벤치마크 (Google Benchmark 없이 자체 경량 하네스)
# SERIVEXA_BUILD_BENCHMARKS=ON 으로 빌드. Release 구성에서 실행한다.

add_executable(SerivexaBenchmarks bench_main.cpp)
target_link_libraries(SerivexaBenchmarks PRIVATE Serivexa::Core serivexa_warnings)
target_include_directories(SerivexaBenchmarks SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/tests/third_party")
set_target_properties(SerivexaBenchmarks PROPERTIES FOLDER "Serivexa/Benchmarks")

if(TARGET Axiontela::Task)
    target_link_libraries(SerivexaBenchmarks PRIVATE Axiontela::Task)
    target_compile_definitions(SerivexaBenchmarks PRIVATE SERIVEXA_BENCH_HAS_TASK=1)
endif()
