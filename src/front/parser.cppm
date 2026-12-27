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
#include "lex/keywords.h"
#include "plugin/macros.h"
#include "support/diag_macros.h"
#include "support/sanity.h"

export module ftlc.front:parser;

import std.compat;
import ftlc.lex;
import ftlc.ir;
import :ast;

export extern "C++" {

namespace Ftl {

Program parse(LexResult& lx, usize user_start, bool cxx);

struct ParseSetup {
    const Vec<u8>* main_lines = nullptr;
    const Vec<u8>* foreign_lines = nullptr;
    const Vec<Pair<u32, u32>>* line_reads = nullptr;
    const Vec<Pair<u32, u32>>* foreign_reads = nullptr;
    const Vec<Vec<u32>>* unit_reads = nullptr;
    const Vec<Vec<u32>>* exact_reads = nullptr;
    const Vec<u8>* unit_langs = nullptr;
    const UnorderedMap<String, String>* missing_interfaces = nullptr;  // modules -c found no BMI for, and where
    usize c_lib_begin = 0, c_lib_end = 0;
    bool main_optional = false;
};
extern ParseSetup parse_setup;

void report_unused_functions(const Program& prog, const UnorderedSet<const Func*>& reached);
void report_inline_notes(const Program& prog, Vec<IR::InlineNote> notes);

void set_target_vector_bytes(int bytes);
// The message for an inline assembly statement that code generation found invalid at `at`.
const char* asm_invalid_message(u64 at);
extern int target_vector_bytes;
extern u64 target_isa_bits;
inline constexpr u64 isa_lowered = u64{1} << 63;
extern u64 (*target_attr_isa)(StringView spec);

}

}  // extern "C++"
