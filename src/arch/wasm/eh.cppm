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
#include "support/diag_macros.h"
#include "support/sanity.h"

export module ftlc.codegen:eh;

import std.compat;
import ftlc.front;
import :wasm;

#if defined(FTL_ARCH_WASM)
export extern "C++" {

namespace Ftl::Backend::Wasm::Eh {

constexpr u8 TryTable = 0x1F;
constexpr u8 Throw = 0x08;
constexpr u8 Catch = 0x00;
constexpr u8 TagSection = 13, TagAttribute = 0x00;

inline Sig jmp_sig() {
    Sig s;
    s.params.push_back(addr_type);
    return s;
}
constexpr u32 jmp_tag = 0;
constexpr u64 jb_frame = 0, jb_state = 8, jb_value = 12, jb_sp = 16, jb_function = 24;

}

}  // extern "C++"
#endif
