// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

export module ftlc.cppiso.modules:state;

import std.compat;
import ftlc.base;

export namespace Ftl {

// The modules of a program as the parser reads its units one after another. They share one name table, so what an
// interface unit declares stays visible to the units after it.
struct ModuleState {
    String name;                      // the module of the current unit, without a partition
    bool exports = false;             // later units import it: what it declares stays visible
    usize pos = 0;                    // where its purview starts
    UnorderedSet<String> importable;  // the importable modules of the units so far

    void end_unit() { exports = false, name.clear(); }
};

}  // namespace Ftl
