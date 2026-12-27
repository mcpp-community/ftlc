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
#include "lex/keywords.h"
#include "plugin/macros.h"
#include "support/diag_macros.h"
#include "support/sanity.h"

export module ftlc.front:derive;

import std.compat;
import ftlc.lex;

export extern "C++" {

namespace Ftl {

bool has_plugin_attribute(const Vec<Token>& t, usize from, usize to);
usize split_plugin_attributes(Vec<Token>& t, usize i, usize j, Vec<Token>& kept);
void unknown_attribute_namespaces(const Vec<Token>& t, usize from, usize to);
void plugin_attributes(LexResult& lx, usize from);

}

}  // extern "C++"
