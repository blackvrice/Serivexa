# 설치된 (또는 압축을 푼) Serivexa 바이너리 패키지만으로 빌드되는 외부 소비자 프로젝트. Serivexa 소스 트리를 참조하지 않는다.
cmake_minimum_required(VERSION 3.28)
project(SerivexaConsumer LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SERIVEXA_CONSUMER_MODE "FIND_PACKAGE" CACHE STRING "FIND_PACKAGE | LOCKFILE")
if(SERIVEXA_CONSUMER_MODE STREQUAL "LOCKFILE")
    include("${SERIVEXA_DEPENDENCY_SCRIPT}")
    serivexa_dependency(MODE PACKAGE LOCKFILE "${SERIVEXA_CONSUMER_LOCKFILE}" COMPONENTS Json Binary Cbor Csv C)
else()
    find_package(Serivexa 1.0 CONFIG REQUIRED COMPONENTS Json Binary Cbor Csv OPTIONAL_COMPONENTS C)
    find_package(Serivexa 1.0 CONFIG REQUIRED COMPONENTS C)
endif()

add_executable(consumer_json json_only.cpp)
target_link_libraries(consumer_json PRIVATE Serivexa::Json)

add_executable(consumer_binary binary_only.cpp)
target_link_libraries(consumer_binary PRIVATE Serivexa::Binary)

add_executable(consumer_cbor cbor_only.cpp)
target_link_libraries(consumer_cbor PRIVATE Serivexa::Cbor)

add_executable(consumer_csv csv_only.cpp)
target_link_libraries(consumer_csv PRIVATE Serivexa::Csv)

add_executable(consumer_core core.cpp)
target_link_libraries(consumer_core PRIVATE Serivexa::Core)

add_executable(consumer_c_abi c_abi.c)
set_target_properties(consumer_c_abi PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_options(consumer_c_abi PRIVATE "$<$<C_COMPILER_ID:MSVC>:/utf-8>")
target_link_libraries(consumer_c_abi PRIVATE Serivexa::C)
if(WIN32)
    add_custom_command(TARGET consumer_c_abi POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_RUNTIME_DLLS:consumer_c_abi>"
            "$<TARGET_FILE_DIR:consumer_c_abi>"
        COMMAND_EXPAND_LISTS)
endif()

enable_testing()
add_test(NAME consumer_json COMMAND consumer_json)
add_test(NAME consumer_binary COMMAND consumer_binary)
add_test(NAME consumer_cbor COMMAND consumer_cbor)
add_test(NAME consumer_csv COMMAND consumer_csv)
add_test(NAME consumer_core COMMAND consumer_core)
add_test(NAME consumer_c_abi COMMAND consumer_c_abi)
