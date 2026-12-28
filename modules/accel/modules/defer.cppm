// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// Acceleration of builds. Each measure only makes a build faster: FTLC_ACCEL=off turns all of them off, and the
// program built is the same with it or without.
//
// Deferred checks (-fdefer-check): ftlc -c preprocesses the unit and writes its dependencies, its unit record and,
// for an interface, the compiled interface, and leaves the check to the link. The link checks each such unit by
// itself, with the interfaces it imports, as -c would have, several at once and beside its own work, and keeps what
// passed in the cache directory, so that a unit is checked again only when something its check reads has changed. With
// -fdefer-check=fast a unit is only checked as part of the program, which is faster and misses what another unit
// happens to supply, such as a declaration whose #include the unit lacks or a class only another unit defines.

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

// fn(0) ... fn(n - 1), each in a process of its own, `jobs()` at a time, asked before each starts: whether each
// returned success. All are run, so that what is reported does not depend on their timing.
Vec<u8> fork_each_while(usize n, auto&& jobs, auto&& fn) {
    Vec<u8> passed(n);
#if defined(__wasi__) || defined(__ftl_windows__) || defined(_WIN32)
    static_cast<void>(jobs);
    for (usize k = 0; k < n; ++k) passed[k] = fn(k) == 0;
#else
    UnorderedMap<pid_t, usize> running;
    for (usize next = 0; next < n || !running.empty();) {
        if (next < n && running.size() < max(usize{jobs()}, usize{1})) {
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

// The same, `jobs` at a time.
Vec<u8> fork_each(usize n, usize jobs, auto&& fn) {
    return fork_each_while(n, [=] { return jobs; }, fn);
}

// The link running beside the checks waits here for their result before it writes its output. Until then it holds
// `link_working` open, so that the checks can tell when it has stopped needing its processors.
inline int output_gate = -1, link_working = -1;
inline void await_checks() {
#if !defined(__wasi__) && !defined(__ftl_windows__) && !defined(_WIN32)
    if (output_gate < 0) return;
    close(link_working);
    u8 passed = 0;
    if (read(output_gate, &passed, 1) != 1 || !passed) std::exit(1);
    close(output_gate);
    output_gate = -1;
#endif
}

// Runs `link` and `check` at once, each in a process of its own: the value of `link`, or 1 if `check` returned false.
// `check` is given a function that says whether the link is still working.
// What the link writes to stderr is held back until the check has passed, and the link writes no output before that:
// after a check that fails, it is as if the link had not run.
int link_beside_check(auto&& link, auto&& check) {
    auto alone = [&] { return check([] { return false; }) ? link() : 1; };
#if defined(__wasi__) || defined(__ftl_windows__) || defined(_WIN32)
    return alone();
#else
    String name = Ftl::temp_root() + "/ftlc-held-XXXXXX";
    int held = mkstemp(name.data()), gate[2], busy[2];
    if (held >= 0) unlink(name.c_str());
    if (held < 0 || pipe(gate) != 0 || pipe(busy) != 0 || fcntl(busy[0], Ftl::Sys::FSetfl, Ftl::Sys::ONonblock) != 0)
        return alone();
    bool color = Ftl::diag_color();
    pid_t linking = Ftl::Run::fork_child();
    if (linking == 0) {
        close(gate[1]);
        close(busy[0]);
        output_gate = gate[0];
        link_working = busy[1];
        dup2(held, 2);
        Ftl::diag_set_color(color ? Ftl::ColorMode::Always : Ftl::ColorMode::Never);
        std::exit(link());
    }
    close(busy[1]);
    pid_t checking = Ftl::Run::fork_child();
    if (checking == 0) {
        close(gate[0]);
        close(gate[1]);
        // Nothing is written to the pipe: a read fails while the link holds it and ends once it does not.
        std::exit(check([fd = busy[0]] { u8 byte = 0; return read(fd, &byte, 1) < 0; }) ? 0 : 1);
    }
    close(busy[0]);
    auto wait_for = [](pid_t pid) {
        int ws = 0;
        return Ftl::Run::exit_status(waitpid(pid, &ws, 0) < 0 ? -1 : ws);
    };
    u8 passed = wait_for(checking) == 0;
    // The read end stays open here, so this cannot raise SIGPIPE when the link has already ended.
    if (write(gate[1], &passed, 1) != 1) kill(linking, Ftl::Sys::SigKill);
    close(gate[0]);
    close(gate[1]);
    int status = wait_for(linking);
    if (passed) {
        char buffer[4096];
        ssize_t n = 0;
        for (off_t at = 0; (n = pread(held, buffer, sizeof buffer, at)) > 0; at += n)
            std::fwrite(buffer, 1, usize(n), stderr);
    }
    close(held);
    return passed ? status : 1;
#endif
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
