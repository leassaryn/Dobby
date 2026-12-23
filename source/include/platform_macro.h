#pragma once

// Test-only cross-ISA generators: never enabled on the production library.
#if defined(DOBBY_TEST_TARGET_ARM)
#define TARGET_ARCH_ARM 1
#elif defined(__aarch64__) || defined(__arm64__) || defined(__AARCH64EL__)
#define TARGET_ARCH_ARM64 1
#elif defined(__arm__) || defined(__ARMEL__)
#define TARGET_ARCH_ARM 1
#else
#error Dobby supports only ARM and ARM64
#endif
