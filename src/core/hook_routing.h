#pragma once

class CodeBufferBase;

// Interface the core uses to drive a hook route without knowing how the
// routing or trampoline is implemented. The backend provides the concrete
// implementation; core only owns the hook lifecycle state.
class HookRouting {
public:
  virtual ~HookRouting() = default;

  // True once relocation and trampoline buffers were built successfully and
  // the hook is safe to commit.
  virtual bool IsReady() = 0;
  virtual bool Commit() = 0;
  virtual void Destroy() = 0;

  virtual void *GetUserReplacement() = 0;
  virtual void *GetRelayAddress() const = 0;
  virtual CodeBufferBase *GetTrampolineBuffer() = 0;
};