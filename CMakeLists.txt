cmake_minimum_required(VERSION 3.16)
project(keelson C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(KEELSON_BUILD_TESTS "Build unit tests" ON)
option(KEELSON_BUILD_TOOLS "Build CLI tools" ON)
option(KEELSON_BUILD_FUZZERS "Build libFuzzer harnesses" OFF)
option(KEELSON_BUILD_EXAMPLES "Build examples" ON)

add_library(keelson
  src/util.c
  src/slab.c
  src/options.c
  src/observer.c
  src/stats.c
  src/section_dir.c
  src/strtab.c
  src/endian_codec.c
  src/package_reader.c
  src/decoder.c
  src/parse_sm.c
  src/page_cache.c
  src/rec_cache.c
  src/derived_index.c
  src/xref_resolve.c
  src/validate.c
  src/cursor.c
  src/export.c
  src/checkpoint.c
  src/recover.c
  src/legacy.c
  src/session.c
)

target_include_directories(keelson
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_options(keelson PRIVATE
  -Wall -Wextra -Wpedantic
  $<$<CONFIG:Debug>:-O0 -g>
  $<$<CONFIG:Release>:-O2>
)

if(KEELSON_BUILD_TOOLS)
  add_executable(kmrpctl tools/kmrpctl.c)
  target_link_libraries(kmrpctl PRIVATE keelson)

  add_executable(write_seeds
    tools/write_seeds.c
    tests/kmrp_fixture.c
  )
  target_link_libraries(write_seeds PRIVATE keelson)
  target_include_directories(write_seeds PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
endif()

if(KEELSON_BUILD_EXAMPLES)
  add_executable(keelson_inspect examples/inspect_package.c)
  target_link_libraries(keelson_inspect PRIVATE keelson)
endif()

if(KEELSON_BUILD_TESTS)
  enable_testing()
  add_executable(keelson_tests
    tests/test_main.c
    tests/test_parse.c
    tests/test_validate.c
    tests/test_cache.c
    tests/test_export.c
    tests/test_lifecycle.c
    tests/test_slab_contract.c
    tests/kmrp_fixture.c
  )
  target_link_libraries(keelson_tests PRIVATE keelson)
  target_include_directories(keelson_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
  add_test(NAME keelson_tests COMMAND keelson_tests)
endif()

if(KEELSON_BUILD_FUZZERS)
  # Prefer CFLAGS from the ClusterFuzzLite / OSS-Fuzz environment when set.
  if(DEFINED ENV{CFLAGS} AND NOT "$ENV{CFLAGS}" STREQUAL "")
    set(FUZZ_FLAGS "$ENV{CFLAGS}")
  else()
    set(FUZZ_FLAGS "-O1 -g -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer")
  endif()
  separate_arguments(FUZZ_FLAG_LIST NATIVE_COMMAND "${FUZZ_FLAGS}")
  set(FUZZ_TARGETS
    package_session_fuzzer
    meta_query_fuzzer
    stream_cache_fuzzer
    export_rebuild_fuzzer
    repair_reopen_fuzzer
  )
  # Instrument the library the same way as the harnesses.
  target_compile_options(keelson PRIVATE ${FUZZ_FLAG_LIST})
  target_link_options(keelson PRIVATE ${FUZZ_FLAG_LIST})
  foreach(t ${FUZZ_TARGETS})
    add_executable(${t} fuzz/${t}.c)
    target_link_libraries(${t} PRIVATE keelson)
    target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_options(${t} PRIVATE ${FUZZ_FLAG_LIST})
    target_link_options(${t} PRIVATE ${FUZZ_FLAG_LIST})
  endforeach()
endif()
install(TARGETS keelson
  ARCHIVE DESTINATION lib
  LIBRARY DESTINATION lib
)
install(DIRECTORY include/keelson DESTINATION include)
