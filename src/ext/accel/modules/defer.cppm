// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// Acceleration of builds. Each measure only makes a build faster: FTLC_ACCEL=off turns all of them off, and the
// program built is the same with it or without.
//
// Deferred checks (-fdefer-check): ftlc -c preprocesses the unit and writes its dependencies, its unit record and,
// for an interface, the compiled interface, and leaves the check to the link, which parses every unit anyway. Errors
// and warnings of such a unit come from the link. A link that chooses members of static libraries needs each unit's
// symbols, so it checks the unchecked units first, several at once.

export module ftlc.driver:accel.defer;

import std.compat;
import ftlc.base;
import ftlc.sys;
import :cache;   // fork_child
import :driver;  // exit_status

export extern "C++" {

namespace Ftl::Accel {

inline bool off() {
    const char* v = std::getenv("FTLC_ACCEL");
    return v && std::strcmp(v, "off") == 0;
}

// The link may have to check units, each in a child process.
#if defined(__wasi__) || defined(__ftl_windows__) || defined(_WIN32)
constexpr bool can_defer = false;
#else
constexpr bool can_defer = true;
#endif

// fn(0) ... fn(n - 1), each in a process of its own, `jobs` at a time. False if any returned a failure; no more are
// started after one has.
bool fork_each(usize n, usize jobs, auto&& fn) {
    bool ok = true;
#if defined(__wasi__) || defined(__ftl_windows__) || defined(_WIN32)
    static_cast<void>(jobs);
    for (usize k = 0; k < n && ok; ++k) ok = fn(k) == 0;
#else
    for (usize next = 0, running = 0; (ok && next < n) || running;) {
        if (ok && next < n && running < max(jobs, usize{1})) {
            if (Ftl::Run::fork_child() == 0) std::exit(fn(next));
            ++next, ++running;
            continue;
        }
        int ws = 0;
        if (waitpid(-1, &ws, 0) < 0) return false;
        --running;
        ok &= Ftl::Run::exit_status(ws) == 0;
    }
#endif
    return ok;
}

}

}
