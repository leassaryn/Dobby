#ifndef CODE_BUFFER_BASE_H
#define CODE_BUFFER_BASE_H

#include <cstddef>
#include <span>

#include "support/unaligned.h"
#include "xnucxx/LiteMutableBuffer.h"

class CodeBufferBase : public LiteMutableBuffer {
public:
  CodeBufferBase() : LiteMutableBuffer() {
  }

  CodeBufferBase(int size) : LiteMutableBuffer(size) {
  }

  virtual ~CodeBufferBase() = default;

public:
  virtual CodeBufferBase *Copy();

  void Emit8(uint8_t data);

  void Emit16(uint16_t data);

  void Emit32(uint32_t data);

  void Emit64(uint64_t data);

  void EmitBuffer(std::span<const uint8_t> data);

protected:
  // Reserve size writable bytes at the cursor and advance past them.
  std::span<std::byte> Reserve(size_t size) {
    this->ensureCapacity(size + this->getSize());
    std::span<std::byte> result(reinterpret_cast<std::byte *>(buffer_cursor), size);
    buffer_cursor += size;
    return result;
  }

  template <typename T> [[nodiscard]] T LoadUnaligned(int offset) const {
    return dobby::load_unaligned<T>(std::as_bytes(std::span<const uint8_t>(buffer + offset, sizeof(T))));
  }

  template <typename T> void StoreUnaligned(int offset, T value) {
    dobby::store_unaligned(std::as_writable_bytes(std::span<uint8_t>(buffer + offset, sizeof(T))), value);
  }

#if 0 // Template Advanced won't enable even in userspace
  template <typename T> T Load(int offset);

  template <typename T> void Store(int offset, T value);

  template <typename T> void Emit(T value);
#endif
};

#endif
