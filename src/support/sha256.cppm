// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// ftlc.base:sha256. The code is in a header that tools/mkembed, built without modules, includes too.
export module ftlc.base:sha256;

import std.compat;

#define FTLC_SHA256_IN_MODULE
export extern "C++" {
#include "support/sha256.h"
}
