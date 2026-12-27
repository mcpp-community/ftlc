// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// The target this FTLC is built for: x86-64 Linux unless the build says otherwise.
#pragma once

#if defined(FTL_ARCH_WASM32) || defined(FTL_ARCH_WASM64)
#define FTL_ARCH_WASM 1
#endif
#if !defined(FTL_ARCH_X64) && !defined(FTL_ARCH_A64) && !defined(FTL_ARCH_WASM)
#define FTL_ARCH_X64 1
#endif
#if !defined(FTL_OS_LINUX) && !defined(FTL_OS_WASI) && !defined(FTL_OS_MACOS) && !defined(FTL_OS_WINDOWS)
#define FTL_OS_LINUX 1
#endif

#if defined(FTL_ARCH_WASM) || defined(FTL_CHECKED)
#define FTL_STRUCTURE 1
#else
#define FTL_STRUCTURE 0
#endif
