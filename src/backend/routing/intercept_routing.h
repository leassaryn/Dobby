#ifndef INTERCEPT_ROUTING_H
#define INTERCEPT_ROUTING_H

#include <memory>

#include "core/interceptor.h"
#include "core/hook_routing.h"
#include "architecture/assembly_code_builder.h"
#include "architecture/common/instruction_relocation.h"
#include "backend/trampoline/inline/trampoline.h"
#include "core/hook_types.h"

class InterceptRouting : public HookRouting {
public:
  InterceptRouting(HookEntry *entry) : entry_(entry) {
    entry->route = this;
    trampoline_target_ = nullptr;
    is_ready_ = false;
  }

  ~InterceptRouting() override {
  }

  virtual void DispatchRouting() = 0;

  virtual void Prepare();

  void *GetUserReplacement() override {
    return trampoline_target_;
  }
  void *GetRelayAddress() const override {
    return trampoline_ ? trampoline_->address : nullptr;
  }
  void SetRelay(std::unique_ptr<AssemblyCodeChunk> chunk) {
    trampoline_ = std::move(chunk);
  }

  virtual bool Active();

  void Destroy() override;

  bool Commit() override;

  HookEntry *GetHookEntry();

  void SetTrampolineBuffer(std::unique_ptr<CodeBufferBase> buffer) {
    trampoline_buffer_ = std::move(buffer);
  }

  CodeBufferBase *GetTrampolineBuffer() override {
    return trampoline_buffer_.get();
  }

  void SetTrampolineTarget(void *address) {
    trampoline_target_ = address;
  }

  void *GetTrampolineTarget() {
    return trampoline_target_;
  }

  // True once relocation + trampoline buffers were built successfully and the
  // hook is safe to commit. Checked by the public API entrypoints.
  bool IsReady() override {
    return is_ready_;
  }

protected:
  void SetReady(bool ready) {
    is_ready_ = ready;
  }

  bool GenerateRelocatedCode(int tramp_size);

  bool GenerateTrampolineBuffer(void *src, void *dst);

protected:
  HookEntry *entry_;

  std::unique_ptr<AssemblyCodeChunk> origin_;

  std::unique_ptr<AssemblyCodeChunk> relocated_;

  std::unique_ptr<AssemblyCodeChunk> trampoline_;

  // trampoline buffer before active
  std::unique_ptr<CodeBufferBase> trampoline_buffer_;

  void *trampoline_target_;

  // set true by GenerateRelocatedCode once relocation succeeds
  bool is_ready_;
};
#endif
