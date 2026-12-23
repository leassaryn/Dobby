#ifndef DOBBY_INTERNAL_H
#define DOBBY_INTERNAL_H

// Neutral internal prelude: third-party utilities and C library headers only.
// Module-specific headers must be included by the file that uses them; this
// header must not depend on api, core, backend, architecture, memory or platform.

#include "logging/logging.h"
#include "logging/check_logging.h"

#include "xnucxx/LiteMemOpt.h"
#include "xnucxx/LiteMutableArray.h"
#include "xnucxx/LiteMutableBuffer.h"
#include "xnucxx/LiteIterator.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

#endif