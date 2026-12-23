cmake_minimum_required(VERSION 3.22)
include(cmake/early_globals.cmake)

project(Dobby VERSION 1.1.1 LANGUAGES C CXX ASM)

# CMake >= 4.0 populates CMAKE_SYSTEM_NAME / CMAKE_SYSTEM_PROCESSOR only
# during project(); re-run detection to pick up toolchain-file values.
include(cmake/early_globals.cmake)

include(cmake/util.cmake)
include(cmake/globals.cmake)
include(cmake/macros.cmake)

# C++23 / C23 (modern STL). C++23 requires a recent compiler/NDK (>= r26);
# the project's toolchain and vendored headers are C++17-clean and build
# without warnings under -std=gnu++23.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Handle Option
option(DOBBY_GENERATE_SHARED "Build shared library" OFF)

option(DOBBY_DEBUG "Enable debug logging" OFF)

option(NearBranch "Enable Near Branch Trampoline" ON)

option(DynamicBinaryInstrument "Enable Dynamic Binary Instrument" ON)

option(FullFloatingPointRegisterPack "Save and pack all floating-point registers" ON)

option(EnableObfuscation "Enable llvm obfuscation" OFF)

option(Plugin.SymbolResolver "Resolve symbol by [DobbySymbolResolver] " ON)

option(Plugin.LinkerLoadCallback "Register image load callback " ON)

option(Plugin.Android.BionicLinkerRestriction "Enable android bionic linker restriction" OFF)

# Use native assembly bridge to replace the runtime codegen
# if(CLOSURE_BRIDGE_TEMPLATE)
#   SET(CMAKE_ASM_FLAGS "${CMAKE_C_FLAGS}")
#   enable_language(ASM)
#   add_definitions(-DENABLE_CLOSURE_BRIDGE_TEMPLATE)
# endif()

# Enable debug will log more information
if ((NOT DEFINED CMAKE_BUILD_TYPE) OR (CMAKE_BUILD_TYPE STREQUAL "Debug"))
  message(STATUS "[Dobby] Enabling debug logging because CMAKE_BUILD_TYPE is Debug or undefined")
  set(DOBBY_DEBUG ON)
endif()
if(DOBBY_DEBUG)
  add_definitions(-DDOBBY_DEBUG)
  add_definitions(-DLOGGING_DEBUG)
  message(STATUS "[Dobby] Enable debug logging")
endif()

# Enable full floating point register pack
# for arm64, allow access q8 - q31
if(FullFloatingPointRegisterPack)
  add_definitions(-DFULL_FLOATING_POINT_REGISTER_PACK)
  message(STATUS "[Dobby] Save and pack all floating-point registers")
endif()

# Android is the release target; Linux is accepted only for local smoke tests.
if(SYSTEM.Android)
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fomit-frame-pointer")
  if(NOT DOBBY_DEBUG)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -ffunction-sections -fdata-sections")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -Wl,--gc-sections -Wl,--exclude-libs,ALL")
  endif()
elseif(SYSTEM.Linux)
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fPIC")
else()
  message(FATAL_ERROR "[!] Dobby only supports Android/Linux (got ${CMAKE_SYSTEM_NAME})")
endif()

if(COMPILER.Clang)
  if(NOT DOBBY_DEBUG)
    # set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O3")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fno-rtti -fvisibility=hidden -fvisibility-inlines-hidden")
  endif()
  if(PROCESSOR.ARM)
    set(CMAKE_ASM_FLAGS "${CMAKE_ASM_FLAGS} -arch armv7 -x assembler-with-cpp")
  elseif(PROCESSOR.AARCH64)
    set(CMAKE_ASM_FLAGS "${CMAKE_ASM_FLAGS} -arch arm64 -x assembler-with-cpp")
  endif()
endif()

set(CMAKE_CXX_FLAGS "${CMAKE_C_FLAGS} ${CMAKE_CXX_FLAGS}")

message(STATUS "CMAKE_C_COMPILER: ${CMAKE_C_COMPILER}")
message(STATUS "CMAKE_CXX_COMPILER: ${CMAKE_CXX_COMPILER}")
message(STATUS "CMAKE_C_FLAGS: ${CMAKE_C_FLAGS}")
message(STATUS "CMAKE_CXX_FLAGS: ${CMAKE_CXX_FLAGS}")
message(STATUS "CMAKE_SHARED_LINKER_FLAGS: ${CMAKE_SHARED_LINKER_FLAGS}")

# arch/ABI prefix
include(cmake/architecture.cmake)

# system prefix (Android/Linux only)
if(SYSTEM.Linux OR SYSTEM.Android)
  set(platform1 posix)
  set(platform2 Linux)
else()
  message(FATAL_ERROR "[!] Dobby only supports Android/Linux (got ${CMAKE_SYSTEM_NAME})")
endif()

include_directories(
  .

  ./include

  ./src
  ./src/support

  ./external
  ./external/logging
  ./external/xnucxx

  src/plugins/symbol_resolver
)

set(DOBBY_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(dobby.SOURCE_FILE_LIST ${dobby.SOURCE_FILE_LIST}
  # cpu
  src/architecture/cpu_register.cc

  # assembler
  src/architecture/assembler/assembler.cc
  src/architecture/assembler/assembler_${core_arch}.cc

  # codegen
  src/architecture/codegen/codegen_${core_arch}.cc

  # memory kit
  src/architecture/code_buffer/code_buffer_base.cc
  src/architecture/code_buffer/code_buffer_${arch1}.cc
  src/architecture/assembly_code_builder.cc
  src/memory/memory_arena.cc
  src/memory/memory_stats.cc

  # instruction relocation
  src/architecture/${arch1}/${arch1}_instruction_relocation.cc

  # intercept routing
  src/backend/code_allocator.cc
  src/backend/routing/intercept_routing.cpp

  # intercept routing trampoline
  src/backend/trampoline/inline/${arch1}/trampoline_${arch1}.cc

  # intercept routing plugin (buildin)
  src/backend/routing/function_inline_replace/function_inline_replace.cc
  src/backend/routing/function_inline_replace/function_inline_replace_export.cc

  # plugin register
  src/backend/routing/routing_plugin/routing_plugin.cc

  # platform util
  src/platform/android/process_runtime_utility.cc

  # user mode - platform interface
  src/platform/android/posix/platform_${platform1}.cc

  # user mode - executable memory
  src/memory/exec_memory/code_patch_tool_${platform1}.cc
  src/memory/exec_memory/clear_cache_tool_all.c

  # main
  src/api/modern_api.cpp
  src/core/target_analysis.cpp
  src/runtime/elf_image.cc
  src/runtime/elf_symbols.cc
  src/runtime/linker_environment.cpp
  src/runtime/module_import.cpp
  src/runtime/plugin_support/diagnostics.cpp
  src/runtime/plugin_support/deferred_hooks.cpp
  src/runtime/plugin_support/module_activity.cpp
  src/core/hook_lifecycle.cpp
  src/core/dobby_error.cpp
  src/core/dobby.cpp
  src/core/interceptor.cpp
  )

if(DynamicBinaryInstrument)
  set(dobby.SOURCE_FILE_LIST ${dobby.SOURCE_FILE_LIST}
    # closure trampoline bridge
    src/backend/trampoline/closure_bridge/common_bridge_handler.cc
    src/backend/trampoline/closure_bridge/${arch1}/helper_${arch1}.cc
    src/backend/trampoline/closure_bridge/${arch1}/closure_bridge_${arch1}.cc
    src/backend/trampoline/closure_bridge/${arch1}/${arch1}_assembly_closure_trampoline.cc

    # user mode - multi thread support
    # source/UserMode/MultiThreadSupport/ThreadSupport.cpp
    # source/UserMode/Thread/PlatformThread.cc
    # source/UserMode/Thread/platform-thread-${platform1}.cc
    )
endif()

if(DynamicBinaryInstrument)
  add_definitions(-DDOBBY_HAS_DBI)
  message(STATUS "[Dobby] Enable dynamic binary instrument(hook instruction with register context)")
  set(dobby.SOURCE_FILE_LIST ${dobby.SOURCE_FILE_LIST}
    src/backend/routing/dynamic_binary_instrument/dynamic_binary_instrument.cc
    src/backend/routing/dynamic_binary_instrument/dynamic_binary_instrument_export.cc
    src/backend/routing/dynamic_binary_instrument/intercept_routing_handler.cc
    )
endif()

if(NearBranch)
  add_definitions(-DDOBBY_HAS_NEAR_BRANCH)
  message(STATUS "[Dobby] Enable near branch trampoline(trampoline within single instruction)")
  set(dobby.SOURCE_FILE_LIST ${dobby.SOURCE_FILE_LIST}
    src/backend/routing/near_branch_trampoline/near_branch_trampoline.cc
    src/memory/near_memory_arena.cc)
endif()

# add logging library
add_subdirectory(external/logging)
get_target_property(logging.SOURCE_FILE_LIST logging SOURCES)

# add xnucxx library
add_subdirectory(external/xnucxx)
get_target_property(xnucxx.SOURCE_FILE_LIST xnucxx SOURCES)

if(Plugin.SymbolResolver)
  add_definitions(-DDOBBY_HAS_SYMBOL_RESOLVER)
  message(STATUS "[Dobby] Enable symbol resolver")

  include_directories(builtin-plugin/SymbolResolver)
  add_subdirectory(src/plugins/symbol_resolver)
  get_target_property(symbol_resolver.SOURCE_FILE_LIST symbol_resolver SOURCES)
  set(dobby.plugin.SOURCE_FILE_LIST ${dobby.plugin.SOURCE_FILE_LIST}
    ${symbol_resolver.SOURCE_FILE_LIST}
    )
endif()

if(Plugin.Android.BionicLinkerRestriction)
  if(NOT Plugin.SymbolResolver)
    message(FATAL_ERROR "Plugin.Android.BionicLinkerRestriction requires Plugin.SymbolResolver")
  endif()
  add_definitions(-DDOBBY_HAS_LINKER_BYPASS)
  if(NOT SYSTEM.Android)
    message(FATAL_ERROR "[!] Plugin.Android.BionicLinkerRestriction only works on Android.")
  endif()
  message(STATUS "[Dobby] Enable Plugin.Android.BionicLinkerRestriction")
  set(dobby.plugin.SOURCE_FILE_LIST ${dobby.plugin.SOURCE_FILE_LIST}
    src/plugins/bionic_linker_restriction/bionic_linker_restriction.cc
  )
endif()

if(Plugin.LinkerLoadCallback AND NOT Plugin.SymbolResolver)
  message(FATAL_ERROR "Plugin.LinkerLoadCallback requires Plugin.SymbolResolver")
endif()

if(Plugin.LinkerLoadCallback)
  add_definitions(-DDOBBY_HAS_LINKER_CALLBACK)
  set(dobby.plugin.SOURCE_FILE_LIST ${dobby.plugin.SOURCE_FILE_LIST}
    src/plugins/linker_load_callback/linker_load_callback.cc
    )
endif()

set(dobby.HEADER_FILE_LIST
  include/dobby.h
  )

# add build version
set(DOBBY_BUILD_VERSION "Dobby ${PROJECT_VERSION}")
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
  execute_process(
    COMMAND git rev-parse --short --verify HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE VERSION_COMMIT_HASH
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  if(VERSION_COMMIT_HASH)
    string(APPEND DOBBY_BUILD_VERSION "+${VERSION_COMMIT_HASH}")
  endif()
endif()
add_definitions(-D__DOBBY_BUILD_VERSION__="${DOBBY_BUILD_VERSION}")
message(STATUS "[Dobby] ${DOBBY_BUILD_VERSION}")

if(DOBBY_GENERATE_SHARED)
  message(STATUS "[Dobby] Generate shared library")
  set(DOBBY_LIBRARY_TYPE SHARED)
else()
  message(STATUS "[Dobby] Generate static library")
  set(DOBBY_LIBRARY_TYPE STATIC)
endif()
# Group compiled sources by module directory. Ownership is derived from the
# src/<module>/ layout, so a new file is owned by the module it lives in and
# source organization and build ownership cannot drift apart.
set(dobby.MODULES api core backend architecture memory runtime platform support plugins)
foreach(_module ${dobby.MODULES})
  set(dobby.${_module}_SOURCE_LIST)
endforeach()
foreach(_src ${dobby.SOURCE_FILE_LIST} ${dobby.plugin.SOURCE_FILE_LIST})
  string(REPLACE "${CMAKE_CURRENT_SOURCE_DIR}/" "" _src "${_src}")
  string(REGEX MATCH "^src/([^/]+)/" _match "${_src}")
  set(_module "${CMAKE_MATCH_1}")
  if(NOT _module)
    message(FATAL_ERROR "Source ${_src} is outside the src/<module>/ layout")
  endif()
  list(APPEND dobby.${_module}_SOURCE_LIST ${_src})
endforeach()

option(DOBBY_STRICT_WARNINGS "Enable the curated warning set for library code" ON)
set(dobby.WARNING_FLAGS)
if(DOBBY_STRICT_WARNINGS AND COMPILER.Clang)
  # Keep the set useful on this codebase: the logging macros and third-party
  # headers are known sources of language-extension noise, and the
  # non-virtual destructors in external/xnucxx are documented in modern-cpp.md.
  set(dobby.WARNING_FLAGS
    -Wall -Wextra -Wpedantic
    -Wno-gnu-zero-variadic-macro-arguments
    -Wno-language-extension-token
    -Wno-gnu-statement-expression-from-macro-expansion
    # external/xnucxx containers have non-virtual destructors; the hazard is
    # documented in docs/modern-cpp.md and the sources are not edited here.
    -Wno-delete-non-abstract-non-virtual-dtor
    -Wundef -Wformat=2 -Wimplicit-fallthrough -Wnull-dereference)
endif()

set(dobby.OBJECT_FILES)
foreach(_module ${dobby.MODULES})
  if(dobby.${_module}_SOURCE_LIST)
    add_library(dobby_${_module} OBJECT ${dobby.${_module}_SOURCE_LIST})
    target_compile_options(dobby_${_module} PRIVATE ${dobby.WARNING_FLAGS})
    list(APPEND dobby.OBJECT_FILES $<TARGET_OBJECTS:dobby_${_module}>)
  endif()
endforeach()

add_library(dobby ${DOBBY_LIBRARY_TYPE} ${dobby.HEADER_FILE_LIST} ${dobby.OBJECT_FILES} ${logging.SOURCE_FILE_LIST} ${xnucxx.SOURCE_FILE_LIST})

add_library(Dobby::dobby ALIAS dobby)
include(GNUInstallDirs)
target_include_directories(dobby PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
set_target_properties(dobby PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(SYSTEM.Android AND PROCESSOR.AARCH64)
  # PUBLIC also propagates to consumers of the static archive. Their final ELF,
  # not the archive itself, must satisfy Android's 16 KB loader requirements.
  target_link_options(dobby PUBLIC "-Wl,-z,max-page-size=16384" "-Wl,-z,common-page-size=16384")
endif()

if(EnableObfuscation)
set(linker_flags "${linker_flags} -Wl,-mllvm -Wl,-obfuscator-conf=all")
endif()
set_target_properties(dobby
  PROPERTIES LINK_FLAGS "${linker_flags}"
  )
if(SYSTEM.Android)
  target_link_libraries(dobby log)
endif()

if(SYSTEM.Linux)
  target_link_libraries(dobby dl)
endif()

install(TARGETS dobby EXPORT DobbyTargets
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES include/dobby.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT DobbyTargets NAMESPACE Dobby:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Dobby)
include(CMakePackageConfigHelpers)
configure_package_config_file(cmake/DobbyConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/DobbyConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Dobby)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/DobbyConfig.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Dobby)

if(DOBBY_BUILD_EXAMPLES)
  add_subdirectory(example)
endif()

option(DOBBY_BUILD_TESTS "Build on-device Android regression tests" OFF)
option(DOBBY_BUILD_EXAMPLES "Build the example programs" OFF)
if(DOBBY_BUILD_TESTS)
  enable_testing()
  find_package(Threads REQUIRED)
  add_library(dobby_test_importer SHARED tests/import_fixture.c)
  target_link_options(dobby_test_importer PRIVATE -Wl,-z,relro,-z,now -Wl,--pack-dyn-relocs=none)
  add_library(dobby_test_packed SHARED tests/import_fixture.c)
  target_link_options(dobby_test_packed PRIVATE -Wl,-z,relro,-z,now -Wl,--pack-dyn-relocs=android)
  add_library(dobby_test_relr SHARED tests/import_fixture.c)
  target_link_options(dobby_test_relr PRIVATE -Wl,-z,relro,-z,now -Wl,--pack-dyn-relocs=relr)
  if(SYSTEM.Android AND PROCESSOR.AARCH64)
    foreach(fixture dobby_test_importer dobby_test_packed dobby_test_relr)
      target_link_options(${fixture} PRIVATE -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384)
    endforeach()
  endif()
  if(Plugin.Android.BionicLinkerRestriction)
    add_executable(dobby_linker_restriction_test tests/linker_restriction_test.cc)
    target_link_libraries(dobby_linker_restriction_test PRIVATE dobby)
    add_test(NAME dobby_linker_restriction COMMAND dobby_linker_restriction_test)
  endif()
  add_executable(dobby_plugin_api_test tests/plugin_api_test.cc)
  target_link_libraries(dobby_plugin_api_test PRIVATE dobby dl)
  if(Plugin.LinkerLoadCallback)
    target_compile_definitions(dobby_plugin_api_test PRIVATE DOBBY_TEST_AUTO_DEFERRED)
  endif()
  if(Plugin.SymbolResolver)
    target_compile_definitions(dobby_plugin_api_test PRIVATE DOBBY_TEST_SYMBOL_RESOLVER)
  endif()
  add_dependencies(dobby_plugin_api_test dobby_test_packed)
  add_test(NAME dobby_plugin_api COMMAND dobby_plugin_api_test)
  set_tests_properties(dobby_plugin_api PROPERTIES TIMEOUT 60)
  add_executable(dobby_modern_api_test tests/modern_api_test.cc)
  target_link_libraries(dobby_modern_api_test PRIVATE dobby dl)
  if(NOT DOBBY_GENERATE_SHARED)
    target_compile_definitions(dobby_modern_api_test PRIVATE DOBBY_TEST_PATCH_FAILURES)
    target_link_options(dobby_modern_api_test PRIVATE -Wl,--wrap=mprotect)
  endif()
  add_dependencies(dobby_modern_api_test dobby_test_importer dobby_test_relr)
  add_test(NAME dobby_modern_api COMMAND dobby_modern_api_test)
  set_tests_properties(dobby_modern_api PROPERTIES TIMEOUT 60)
  add_executable(dobby_api_compatibility_test tests/api_compatibility_test.cc)
  target_link_libraries(dobby_api_compatibility_test PRIVATE dobby Threads::Threads dl)
  target_compile_options(dobby_api_compatibility_test PRIVATE -Wall -Wextra -Wpedantic)
  if(DynamicBinaryInstrument)
    target_compile_definitions(dobby_api_compatibility_test PRIVATE DOBBY_TEST_DBI)
  endif()
  if(NearBranch)
    target_compile_definitions(dobby_api_compatibility_test PRIVATE DOBBY_TEST_NEAR)
  endif()
  add_test(NAME dobby_api_compatibility COMMAND dobby_api_compatibility_test)
  if(PROCESSOR.AARCH64)
    # Compiler-generated BTI/PAC prologues are the point of this test.
    add_executable(dobby_branch_protection_test tests/branch_protection_test.cc)
    target_link_libraries(dobby_branch_protection_test PRIVATE dobby)
    target_compile_options(dobby_branch_protection_test PRIVATE -mbranch-protection=standard)
    add_test(NAME dobby_branch_protection COMMAND dobby_branch_protection_test)
    set_tests_properties(dobby_branch_protection PROPERTIES TIMEOUT 60)
  endif()
  add_executable(dobby_public_api_c_test tests/public_api_c_test.c)
  target_link_libraries(dobby_public_api_c_test PRIVATE dobby)
  add_test(NAME dobby_public_api_c COMMAND dobby_public_api_c_test)
  add_executable(dobby_relocation_policy_test tests/relocation/policy_test.cc)
  target_link_libraries(dobby_relocation_policy_test PRIVATE dobby)
  add_test(NAME dobby_relocation_policy COMMAND dobby_relocation_policy_test)
  add_executable(dobby_instruction_plan_test tests/relocation/instruction_plan_test.cc)
  target_link_libraries(dobby_instruction_plan_test PRIVATE dobby)
  add_test(NAME dobby_instruction_plan COMMAND dobby_instruction_plan_test)
  # Internal runtime types are not part of the shared library's exported ABI.
  if(NOT DOBBY_GENERATE_SHARED)
    add_executable(dobby_elf_image_test tests/elf_image_test.cc)
    target_link_libraries(dobby_elf_image_test PRIVATE dobby)
    add_test(NAME dobby_elf_image COMMAND dobby_elf_image_test)
    add_executable(dobby_elf_symbols_test tests/elf_symbols_test.cc)
    target_link_libraries(dobby_elf_symbols_test PRIVATE dobby dl)
    add_test(NAME dobby_elf_symbols COMMAND dobby_elf_symbols_test)
    add_executable(dobby_memory_arena_test tests/memory_arena_test.cc)
    target_link_libraries(dobby_memory_arena_test PRIVATE dobby)
    add_test(NAME dobby_memory_arena COMMAND dobby_memory_arena_test)
    add_executable(dobby_linker_environment_test tests/linker_environment_test.cc)
    target_link_libraries(dobby_linker_environment_test PRIVATE dobby)
    add_test(NAME dobby_linker_environment COMMAND dobby_linker_environment_test)
  endif()
  set_tests_properties(dobby_api_compatibility dobby_public_api_c dobby_relocation_policy PROPERTIES TIMEOUT 60)
  if(Plugin.LinkerLoadCallback)
    add_executable(dobby_linker_callback_test tests/linker_callback_test.cc)
    target_link_libraries(dobby_linker_callback_test PRIVATE dobby dl)
    if(NOT DOBBY_GENERATE_SHARED)
      target_compile_definitions(dobby_linker_callback_test PRIVATE DOBBY_TEST_INTERNAL_RUNTIME)
    endif()
    add_test(NAME dobby_linker_callback COMMAND dobby_linker_callback_test)
    set_tests_properties(dobby_linker_callback PROPERTIES TIMEOUT 60)
  endif()
  if(PROCESSOR.AARCH64 AND DynamicBinaryInstrument AND NearBranch)
    add_executable(dobby_hook_safety_test tests/hook_safety_test.cc)
    target_link_libraries(dobby_hook_safety_test PRIVATE dobby Threads::Threads dl)
    add_test(NAME dobby_hook_safety COMMAND dobby_hook_safety_test)
    set_tests_properties(dobby_hook_safety PROPERTIES TIMEOUT 60)
  endif()
endif()

option(DOBBY_BUILD_RELOCATION_EMULATOR_TESTS "Build native ARM64 Capstone/Unicorn differential tests" OFF)
if(DOBBY_BUILD_RELOCATION_EMULATOR_TESTS)
  if(NOT PROCESSOR.AARCH64 OR DOBBY_GENERATE_SHARED OR CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "Relocation emulator tests currently require a native ARM64 static Dobby build")
  endif()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(CAPSTONE REQUIRED IMPORTED_TARGET capstone>=5)
  pkg_check_modules(UNICORN REQUIRED IMPORTED_TARGET unicorn>=2)
  enable_testing()
  add_executable(dobby_relocation_emulator_test tests/relocation/arm64_emulator_test.cc)
  target_link_libraries(dobby_relocation_emulator_test PRIVATE dobby PkgConfig::CAPSTONE PkgConfig::UNICORN)
  # A Termux native compiler defines __ANDROID__ even in the local Linux CMake path.
  include(CheckCXXSymbolExists)
  check_cxx_symbol_exists(__ANDROID__ "" DOBBY_EMULATOR_ANDROID)
  if(DOBBY_EMULATOR_ANDROID)
    target_link_libraries(dobby_relocation_emulator_test PRIVATE log)
  endif()
  if(NOT NearBranch)
    target_compile_definitions(dobby_relocation_emulator_test PRIVATE DOBBY_EMULATOR_FAR)
  endif()
  target_compile_options(dobby_relocation_emulator_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME dobby_relocation_emulator COMMAND dobby_relocation_emulator_test)
  set_tests_properties(dobby_relocation_emulator PROPERTIES TIMEOUT 120)

  add_executable(dobby_relocation_policy_oracle_test tests/relocation/policy_oracle_test.cc)
  target_link_libraries(dobby_relocation_policy_oracle_test PRIVATE dobby PkgConfig::CAPSTONE)
  target_compile_options(dobby_relocation_policy_oracle_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME dobby_relocation_policy_oracle COMMAND dobby_relocation_policy_oracle_test)
  set_tests_properties(dobby_relocation_policy_oracle PROPERTIES TIMEOUT 60)
endif()

option(DOBBY_BUILD_BENCHMARKS "Build on-device hook overhead/resource benchmark" OFF)
if(DOBBY_BUILD_BENCHMARKS)
  add_executable(dobby_hook_benchmark tests/hook_benchmark.cc)
  target_link_libraries(dobby_hook_benchmark PRIVATE dobby)
  if(DynamicBinaryInstrument)
    target_compile_definitions(dobby_hook_benchmark PRIVATE DOBBY_BENCH_DBI)
  endif()
endif()

if(DOBBY_BUILD_RELOCATION_EMULATOR_TESTS)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  find_program(DOBBY_LLVM_MC llvm-mc REQUIRED)
  add_executable(dobby_assembler_test tests/relocation/assembler_test.cc)
  target_link_libraries(dobby_assembler_test PRIVATE dobby)
  if(DOBBY_EMULATOR_ANDROID)
    target_link_libraries(dobby_assembler_test PRIVATE log)
  endif()
  add_test(NAME dobby_assembler_llvm COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/relocation/check_llvm_encoding.py
    $<TARGET_FILE:dobby_assembler_test> --llvm-mc ${DOBBY_LLVM_MC})
endif()
if(DOBBY_BUILD_RELOCATION_EMULATOR_TESTS)
  add_executable(dobby_relocation_arm_test tests/relocation/arm_emulator_test.cc
    src/core/dobby_error.cpp src/runtime/plugin_support/diagnostics.cpp src/architecture/cpu_register.cc
    src/architecture/assembler/assembler.cc src/architecture/assembler/assembler_arm.cc
    src/architecture/codegen/codegen_arm.cc src/architecture/assembly_code_builder.cc
    src/memory/memory_arena.cc src/architecture/code_buffer/code_buffer_base.cc
    src/architecture/code_buffer/code_buffer_arm.cc
    src/architecture/arm/arm_instruction_relocation.cc
    src/platform/android/process_runtime_utility.cc
    src/platform/android/posix/platform_posix.cc
    src/memory/exec_memory/code_patch_tool_posix.cc src/memory/exec_memory/clear_cache_tool_all.c
    ${logging.SOURCE_FILE_LIST} ${xnucxx.SOURCE_FILE_LIST})
  target_compile_definitions(dobby_relocation_arm_test PRIVATE DOBBY_TEST_TARGET_ARM)
  target_link_libraries(dobby_relocation_arm_test PRIVATE PkgConfig::CAPSTONE PkgConfig::UNICORN dl)
  if(DOBBY_EMULATOR_ANDROID)
    target_link_libraries(dobby_relocation_arm_test PRIVATE log)
  endif()
  add_test(NAME dobby_relocation_arm COMMAND dobby_relocation_arm_test)
  set_tests_properties(dobby_relocation_arm PROPERTIES TIMEOUT 60)
endif()
