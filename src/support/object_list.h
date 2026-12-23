#ifndef DOBBY_SUPPORT_OBJECT_LIST_H
#define DOBBY_SUPPORT_OBJECT_LIST_H

#include <memory>

#include "xnucxx/LiteMutableArray.h"

namespace dobby {

// LiteMutableArray only frees its backing storage; the objects pushed into it
// stay owned by the caller. This deleter destroys them through their concrete
// type (LiteObject has no virtual destructor) and then deletes the array.
template <typename T> struct LiteArrayDeleter {
  void operator()(LiteMutableArray *array) const noexcept {
    if (!array)
      return;
    for (unsigned int i = 0; i < array->getCount(); ++i)
      delete reinterpret_cast<T *>(array->getObject(i));
    delete array;
  }
};

template <typename T> using OwnedLiteArray = std::unique_ptr<LiteMutableArray, LiteArrayDeleter<T>>;

} // namespace dobby

#endif