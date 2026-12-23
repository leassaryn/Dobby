#include "architecture/code_buffer/code_buffer_base.h"

#include <algorithm>

CodeBufferBase *CodeBufferBase::Copy() {
  CodeBufferBase *result = new CodeBufferBase(this->getCapacity());
  result->EmitBuffer(std::span<const uint8_t>(static_cast<const uint8_t *>(getRawBuffer()), getSize()));
  return result;
}

void CodeBufferBase::Emit8(uint8_t value) {
  Reserve(sizeof(value))[0] = static_cast<std::byte>(value);
}

void CodeBufferBase::Emit16(uint16_t value) {
  dobby::store_unaligned(Reserve(sizeof(value)), value);
}

void CodeBufferBase::Emit32(uint32_t value) {
  dobby::store_unaligned(Reserve(sizeof(value)), value);
}

void CodeBufferBase::Emit64(uint64_t value) {
  dobby::store_unaligned(Reserve(sizeof(value)), value);
}

void CodeBufferBase::EmitBuffer(std::span<const uint8_t> data) {
  std::ranges::copy(std::as_bytes(data), Reserve(data.size()).begin());
}

#if 0 // Template Advanced won't enable even in userspace
template <typename T> T CodeBufferBase::Load(int offset) {
  return *reinterpret_cast<T *>(buffer + offset);
}

template <typename T> void CodeBufferBase::Store(int offset, T value) {
  *reinterpret_cast<T *>(buffer + offset) = value;
}

template <typename T> void CodeBufferBase::Emit(T value) {
  // Ensure the free space enough for the template T value
  ensureCapacity(sizeof(T) + getSize());

  *reinterpret_cast<T *>(buffer_cursor) = value;
  buffer_cursor += sizeof(T);
}
#endif
