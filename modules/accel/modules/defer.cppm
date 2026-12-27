// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// Acceleration of builds. Each measure only makes a build faster: FTLC_ACCEL=off turns all of them off, and the
// program built is the same with it or without.
//
// Deferred checks (-fdefer-check): ftlc -c preprocesses the unit and writes its dependencies, its unit record and,
// for an interface, the compiled interface, and leaves the check to the link. The link checks each such unit by
// itself, with the interfaces it imports, as -c would have, several at once, and keeps what passed in the cache
// directory, so that a unit is checked again only when something its check reads has changed. With
// -fdefer-check=fast a unit is only checked as part of the program, which is faster and misses what another unit
// happens to supply, such as a declaration whose #include the unit lacks.

export module ftlc.driver:accel.defer;

import std.compat;
import ftlc.base;
import ftlc.sys;
import :cache;   // the cache directory, fork_child
import :driver;  // exit_status

export extern "C++" {

namespace Ftl::Accel {

// How a unit record says its unit is to be checked (Unit::unchecked).
inline constexpr u8 check_at_compile = 0, check_at_link = 1, check_at_link_fast = 2;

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

// fn(0) ... fn(n - 1), each in a process of its own, `jobs` at a time: whether each returned success. All are run,
// so that what is reported does not depend on their timing.
Vec<u8> fork_each(usize n, usize jobs, auto&& fn) {
    Vec<u8> passed(n);
#if defined(__wasi__) || defined(__ftl_windows__) || defined(_WIN32)
    static_cast<void>(jobs);
    for (usize k = 0; k < n; ++k) passed[k] = fn(k) == 0;
#else
    UnorderedMap<pid_t, usize> running;
    for (usize next = 0; next < n || !running.empty();) {
        if (next < n && running.size() < max(jobs, usize{1})) {
            pid_t pid = Ftl::Run::fork_child();
            if (pid == 0) std::exit(fn(next));
            running.emplace(pid, next++);
            continue;
        }
        int ws = 0;
        pid_t pid = waitpid(-1, &ws, 0);
        if (pid < 0) break;
        if (auto it = running.find(pid); it != running.end())
            passed[it->second] = Ftl::Run::exit_status(ws) == 0, running.erase(it);
    }
#endif
    return passed;
}

// The units that have passed their check: each one's link summary, under a hash of the compiler, the command and the
// records of the unit and of what it imports.
struct Checked {
    static constexpr StringView magic = "FTLC-K1\n";
    Ftl::BuildCache::Config cache;  // no directory: nothing is kept
    Hash128 command;

    bool load(const Hash128& key, String& summary) const {
        if (cache.dir.empty()) return false;
        String path = Ftl::BuildCache::entry_path(cache, 'k', key), data;
        StringView body;
        if (!Ftl::read_regular_file(path, data) || !Ftl::BuildCache::unseal(data, magic, body)) return false;
        Ftl::BuildCache::touch(path);
        summary = body;
        return true;
    }

    void store(const Hash128& key, StringView summary) const {
        if (cache.dir.empty()) return;
        String bytes(magic);
        bytes += summary;
        Ftl::BuildCache::seal(bytes);
        Ftl::BuildCache::mark(cache);
        if (Ftl::BuildCache::put_atomic(Ftl::BuildCache::entry_path(cache, 'k', key), bytes) && !(key.lo & 63))
            Ftl::BuildCache::evict(cache);
    }
};

// Kept unless the command (`cache_flag` 0: --cache=off) or FTLC_NOCACHE turns the cache off.
inline Checked checked_units(int cache_flag, int argc, char** argv) {
    Checked c{Ftl::BuildCache::config(cache_flag, true), {}};
    const char* no = std::getenv("FTLC_NOCACHE");
    if (cache_flag == 0 || (no && *no && std::strcmp(no, "0") != 0)) c.cache.dir.clear();
    if (c.cache.dir.empty()) return c;
    c.cache.enabled = true;  // so that the hash of this compiler is remembered
    String id = Ftl::BuildCache::build_id(c.cache);
    if (id.empty()) return c.cache.dir.clear(), c;
    Ftl::Hasher h;
    h.field("ftlc checked unit 1").field(id).field(Ftl::target_name());
    // The command without what only names files: the records hold what is compiled.
    for (int i = 1; i < argc; ++i) {
        StringView a(argv[i]);
        if (a == "-o" || a == "-j") ++i;
        else if (!a.starts_with("-o") && !a.starts_with("-j") && !a.starts_with("--cache") && !a.ends_with(".o")
                 && !a.ends_with(".a"))
            h.field(a);
    }
    c.command = h.finish();
    return c;
}

}

}
