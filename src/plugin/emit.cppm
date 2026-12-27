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
#include "plugin/macros.h"
#include "support/diag_macros.h"
#include "support/sanity.h"

export module ftlc.front:emit;

import std.compat;
import ftlc.lex;

export extern "C++" {

namespace Ftl::Plugin {

struct Emitted {
    const Plugin* plugin;
    String path;
    String bytes;
    Pos at;
};

void run_emitters(const Vec<const Plugin*>& emitters, const Program& p, Vec<Emitted>& out);
void write_outputs(const String& dir, const Vec<Emitted>& files, bool trace, Vec<String>& written);

}

}  // extern "C++"
