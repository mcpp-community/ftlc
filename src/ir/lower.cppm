// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

module;

#include <climits>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <setjmp.h>
#include "config.h"
#include "ir/ops.h"
#include "lex/keywords.h"
#include "plugin/macros.h"
#include "support/diag_macros.h"
#include "support/sanity.h"

export module ftlc.front:lower;

import std.compat;
import ftlc.ir;
import :ast;

export extern "C++" {

namespace Ftl::IR {

struct UndefinedUse {
    Func* fn;
    Func* user;
    Function* irf;
};

struct LowerOptions {
    bool lifetime_marks = false;
    bool strict_aliasing = false;
    bool debug = false;
    bool debug_vars = false;
    bool call_scan = false;
    bool link = false;
    const Vec<String>* units = nullptr;
    UnorderedSet<const Func*>* reached = nullptr;
    Vec<UndefinedUse>* undefined = nullptr;
};

[[noreturn]] void report_undefined(Program& prog, const Vec<UndefinedUse>& undefined, const Vec<String>* units);

[[nodiscard]] Module lower(Program& prog, const LowerOptions& opts);

// ir/host_names.cpp, on targets other than Linux
void lower_host_names(const Program& prog, Module& mod, Function* (*irf_of)(const Func*));

}

}  // extern "C++"
