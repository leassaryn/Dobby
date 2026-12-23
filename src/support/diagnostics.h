#pragma once

#include "dobby.h"

#include <cstddef>

void DobbySetError(DobbyError error, int system_error = 0);
int DobbyFailure(DobbyError error, int system_error = 0);
int DobbySuccess();

bool DobbyIsBtiGuarded(void *address);

// Executable-memory accounting, implemented by the memory module.
size_t DobbyRetainedCodeBytes();
bool DobbyReleaseAllCodeBytes(size_t &released_bytes);

void DobbyRecordEvent(DobbyEventKind kind, DobbyError error, void *address = nullptr, size_t size = 0,
                      uint64_t detail = 0, int system_error = 0);
