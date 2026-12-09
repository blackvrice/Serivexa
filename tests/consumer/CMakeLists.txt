# 설치된 (또는 압축을 푼) Serivexa 바이너리 패키지만으로 빌드되는 외부 소비자 프로젝트. Serivexa 소스 트리를 참조하지 않는다.
#
#   FIND_PACKAGE 모드: cmake -S tests/consumer -B <build> "-DCMAKE_PREFIX_PATH=<Serivexa 패키지>;<Axiontela 패키지>"
#   LOCKFILE 모드:     cmake -S tests/consumer -B <build> -DSERIVEXA_CONSUMER_MODE=LOCKFILE
#                          -DSERIVEXA_DEPENDENCY_SCRIPT=<.../SerivexaDependency.cmake> -DSERIVEXA_CONSUMER_LOCKFILE=<lock.json>
# tools/test_consumer.cmake 가 두 모드를 모두 돌린다.
cmake_minimum_required(VERSION 3.28)
project(SerivexaConsumer LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SERIVEXA_CONSUMER_MODE "FIND_PACKAGE" CACHE STRING "FIND_PACKAGE | LOCKFILE")
if(SERIVEXA_CONSUMER_MODE STREQUAL "LOCKFILE")
    include("${SERIVEXA_DEPENDENCY_SCRIPT}")
    serivexa_dependency(MODE PACKAGE LOCKFILE "${SERIVEXA_CONSUMER_LOCKFILE}" COMPONENTS Json Binary)
else()
    find_package(Serivexa 0.1 CONFIG REQUIRED COMPONENTS Json Binary)
endif()

# 필요한 모듈만: Json (Base · DataModel · Archive 와 Axiontela 는 자동으로 따라온다)
add_executable(consumer_json json_only.cpp)
target_link_libraries(consumer_json PRIVATE Serivexa::Json)

# 전체
add_executable(consumer_core core.cpp)
target_link_libraries(consumer_core PRIVATE Serivexa::Core)

enable_testing()
add_test(NAME consumer_json COMMAND consumer_json)
add_test(NAME consumer_core COMMAND consumer_core)
