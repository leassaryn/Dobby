
# Dobby for Android

[![Android](https://img.shields.io/badge/Platform-Android-3DDC84?logo=android&logoColor=white)](https://developer.android.com/)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)](https://en.cppreference.com/w/cpp/23.html)
[![CMake](https://img.shields.io/badge/CMake-3.22%2B-064F8C?logo=cmake&logoColor=white)](https://cmake.org/)

An Android-focused fork of [Dobby](https://github.com/jmpews/Dobby), a runtime hooking framework for **ARM64, ARMv7, x86, and x86-64**.

**Library Version:** `1.1.0` · **Struct API Version:** `1`

> [!WARNING]
> This repository contains Android-specific modifications and is not guaranteed to be fully compatible with the original Dobby API or behavior.
>
> For production use or maximum compatibility, prefer the [official Dobby repository](https://github.com/jmpews/Dobby) and its [official releases](https://github.com/jmpews/Dobby/releases). Use a stable release rather than an unverified development build.
>
> This fork is intended for users who specifically need its additional Android features. Runtime compatibility and stability may vary depending on the device, Android version, and target architecture.

## Features

- Inline hooking with staged prepare/commit operations.
- ARM64 near trampolines and instruction relocation.
- ELF PLT/GOT import hooking with symbol-version support.
- Deferred module hooks and guarded symbol/offset resolution.
- Runtime capabilities, hook inspection, and structured diagnostics.
- Batch patch coordination, rollback, and resource cleanup.
- Optional Bionic linker integration and Android packed-import support.
- Capstone/Unicorn differential tests, fuzzing, and optional benchmarks.
- Static and shared library builds with CMake package support.

## Libraries & References

- [Dobby](https://github.com/jmpews/Dobby) — Original runtime hooking framework.
- [Capstone](https://github.com/capstone-engine/capstone) — Instruction disassembly.
- [Unicorn](https://github.com/unicorn-engine/unicorn) — CPU emulation and testing.
- [VIXL](https://github.com/Linaro/vixl) — ARM instruction and code-generation reference.
- [Frida Gum](https://github.com/frida/frida-gum) — Instrumentation and hooking reference.
- [MinHook](https://github.com/TsudaKageyu/minhook) — Inline hooking reference.
- [V8](https://github.com/v8/v8) — Runtime and code-generation reference.
- [Dart](https://github.com/dart-lang/sdk) — Runtime implementation reference.
- [Substrate](https://github.com/jevinskie/substrate) — Runtime hooking reference.

## Credits

Built upon [Dobby](https://github.com/jmpews/Dobby). Thanks to its original authors, contributors, and the projects that inspired this implementation.
