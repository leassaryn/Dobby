#pragma once
#include <cstdint>
#include <random>

namespace dobby_test {
// One random word from the ARM64 relocation corpus. The draw order is part of the
// contract: arm64_emulator_test.cc and the policy oracle must see the same stream.
inline uint32_t RandomCorpusWord(std::mt19937 &random) {
  const uint32_t rd = 2 + random() % 14, rn = 2 + random() % 14;
  switch (random() % 7) {
  case 0:
    return 0x91000000U | ((random() % 4096) << 10) | (rn << 5) | rd; // ADD (immediate)
  case 1:
    return 0xf1000000U | ((random() % 4096) << 10) | (rn << 5) | rd; // SUBS (immediate)
  case 2:
    return 0xca000000U | ((2 + random() % 14) << 16) | (rn << 5) | rd; // EOR (shifted register)
  case 3:
    return 0xf9400020U | ((random() % 32) << 10) | rd; // LDR (immediate)
  case 4:
    return 0xf9000020U | ((random() % 32) << 10) | rd; // STR (immediate)
  case 5:
    return 0x34000040U; // bounded forward CBZ
  default:
    return 0x54000040U | (random() % 14); // B.cond
  }
}
} // namespace dobby_test