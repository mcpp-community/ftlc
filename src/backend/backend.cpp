// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

module;

#include <climits>
#include <csetjmp>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <setjmp.h>
#include "config.h"
#include "ir/ops.h"
#include "support/diag_macros.h"
#include "support/sanity.h"

module ftlc.codegen;

import std.compat;

extern "C++" {

namespace Ftl::Backend {

FuncCodeCache* func_code_cache = nullptr;

}

}  // extern "C++"
