//===-- clear_cache.c - Implement __clear_cache ---------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// Trimmed to the Android/Linux ARM and ARM64 targets Dobby supports. The
// algorithm and comments are the compiler-rt implementation; other
// architectures were removed with the x86 backends.
//
//===----------------------------------------------------------------------===//

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__arm__)
// The kernel flush covers both caches for the range. The syscall number is
// stable at least since Linux 3.13 and kept here to avoid a dependency on
// kernel headers.
#define __ARM_NR_cacheflush 0x0f0002

void __clear_cache(void *start, void *end) {
  register int start_reg __asm("r0") = (int)(intptr_t)start;
  const register int end_reg __asm("r1") = (int)(intptr_t)end;
  const register int flags __asm("r2") = 0;
  const register int syscall_nr __asm("r7") = __ARM_NR_cacheflush;
  __asm __volatile("svc 0x0" : "=r"(start_reg) : "r"(syscall_nr), "r"(start_reg), "r"(end_reg), "r"(flags));
  assert(start_reg == 0 && "Cache flush syscall failed.");
}

#elif defined(__aarch64__)
// ARM64 splits the work: clean each dirty data-cache line to the point of
// unification, then invalidate each instruction-cache line. CTR_EL0 tells
// whether either half can be skipped (IDC/DIC).
void __clear_cache(void *start, void *end) {
  uint64_t xstart = (uint64_t)(uintptr_t)start;
  uint64_t xend = (uint64_t)(uintptr_t)end;

  static uint64_t ctr_el0 = 0;
  if (ctr_el0 == 0)
    __asm __volatile("mrs %0, ctr_el0" : "=r"(ctr_el0));

  uint64_t addr;
  // If CTR_EL0.IDC is set, data cache cleaning to the point of unification is
  // not required for instruction/data coherence.
  if (((ctr_el0 >> 28) & 0x1) == 0x0) {
    const size_t dcache_line_size = 4 << ((ctr_el0 >> 16) & 15);
    for (addr = xstart & ~(dcache_line_size - 1); addr < xend; addr += dcache_line_size)
      __asm __volatile("dc cvau, %0" ::"r"(addr));
  }
  __asm __volatile("dsb ish");

  // If CTR_EL0.DIC is set, instruction cache invalidation to the point of
  // unification is not required for instruction/data coherence.
  if (((ctr_el0 >> 29) & 0x1) == 0x0) {
    const size_t icache_line_size = 4 << ((ctr_el0 >> 0) & 15);
    for (addr = xstart & ~(icache_line_size - 1); addr < xend; addr += icache_line_size)
      __asm __volatile("ic ivau, %0" ::"r"(addr));
  }
  __asm __volatile("isb sy");
}

#else
#error "Dobby supports only ARM and ARM64"
#endif

void ClearCache(void *start, void *end) {
  __clear_cache(start, end);
}