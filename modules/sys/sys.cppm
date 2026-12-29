// Apache License 2.0, see LICENSE-APACHE
// Copyright (c) 2026 mcpp-community

// ftlc.sys: the operating system's interface, and the one module that includes system headers. Types and functions
// keep their names, under the conditions their users have. A macro cannot be exported: a constant is in Ftl::Sys under
// a name of its own, a function-like macro is a function of the same name in Ftl, and errno is Sys::error().
module;

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <glob.h>
#if defined(__GNUC__) && !defined(__FTLC__) && !defined(FTLC_SYSTEM_MALLOC) && defined(FTLC_POISON_FREE)
#include <malloc.h>
#endif
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#if defined(__linux__)
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#endif
#include <sys/syscall.h>
#if !defined(__wasi__)
#include <sys/utsname.h>
#endif
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

export module ftlc.sys;

export import :simd;

// Files and directories.
export using ::open;
export using ::close;
export using ::read;
export using ::write;
export using ::pread;
export using ::lseek;
export using ::fsync;
export using ::ftruncate;
export using ::fcntl;
export using ::stat;
export using ::fstat;
export using ::lstat;
export using ::mode_t;
export using ::off_t;
export using ::ssize_t;
export using ::access;
export using ::mkdir;
export using ::mkdtemp;
export using ::mkstemp;
export using ::rmdir;
export using ::unlink;
export using ::fchmod;
export using ::utimensat;
export using ::realpath;
export using ::getcwd;
export using ::DIR;
export using ::dirent;
export using ::opendir;
export using ::readdir;
export using ::closedir;
export using ::isatty;
export using ::dup;
#if !defined(__wasi__) && !defined(__ftl_windows__)
export using ::chmod;
export using ::dup2;
export using ::pipe;
export using ::readlink;
#endif
#if defined(__ftl_windows__)
export using ::glob;
export using ::glob_t;
#endif

// Processes and signals.
export using ::_exit;
export using ::pid_t;
export using ::getpid;
export using ::environ;
export using ::setenv;
export using ::unsetenv;
export using ::kill;
export using ::wait;
#if !defined(__wasi__)
export using ::execv;
export using ::execvp;
export using ::waitpid;
export using ::usleep;
export using ::sigaction;
export using ::sigaltstack;
export using ::stack_t;
#endif
#if !defined(__wasi__) && !defined(__ftl_windows__)
export using ::alarm;
export using ::fork;
export using ::sigset_t;
export using ::sigemptyset;
export using ::sigaddset;
export using ::sigprocmask;
export using ::uname;
export using ::utsname;
#endif
#if defined(__ftl_windows__)
export using ::posix_spawn_file_actions_t;
export using ::posix_spawn_file_actions_init;
export using ::posix_spawn_file_actions_adddup2;
export using ::posix_spawn_file_actions_destroy;
export using ::posix_spawnp;
#endif
export using ::syscall;
export using ::getrlimit;
export using ::rlimit;
export using ::sysconf;

// Memory, threads and processors.
export using ::mmap;
export using ::munmap;
export using ::madvise;
export using ::memmem;
export using ::strdup;
export using ::posix_memalign;
#if defined(__GNUC__) && !defined(__FTLC__) && !defined(FTLC_SYSTEM_MALLOC) && defined(FTLC_POISON_FREE)
export using ::malloc_usable_size;
#endif
export using ::pthread_t;
export using ::pthread_attr_t;
export using ::pthread_attr_init;
export using ::pthread_attr_destroy;
export using ::pthread_attr_setdetachstate;
export using ::pthread_attr_setstacksize;
export using ::pthread_create;
export using ::pthread_detach;
export using ::pthread_join;
#if defined(__linux__) || defined(__APPLE__)
export using ::pthread_atfork;
#endif
#if defined(__linux__)
export using ::cpu_set_t;
export using ::sched_getaffinity;
export using ::sched_setaffinity;
export using ::sched_getcpu;
export using ::prctl;
export using ::getuid;
export using ::socket;
export using ::bind;
export using ::sockaddr;
export using ::sockaddr_un;
export using ::socklen_t;
export using ::poll;
export using ::pollfd;
export using ::nfds_t;
#endif

export using ::clock_gettime;
export using ::stdin;
export using ::stdout;
export using ::stderr;

namespace Ftl::SysDetail {
inline bool is_blk(::mode_t m) { return S_ISBLK(m); }
inline bool is_chr(::mode_t m) { return S_ISCHR(m); }
inline bool is_dir(::mode_t m) { return S_ISDIR(m); }
inline bool is_fifo(::mode_t m) { return S_ISFIFO(m); }
inline bool is_lnk(::mode_t m) { return S_ISLNK(m); }
inline bool is_reg(::mode_t m) { return S_ISREG(m); }
inline bool is_sock(::mode_t m) { return S_ISSOCK(m); }
#if !defined(__wasi__)
inline bool exited(int s) { return WIFEXITED(s); }
inline int exit_status(int s) { return WEXITSTATUS(s); }
inline bool signaled(int s) { return WIFSIGNALED(s); }
inline int term_signal(int s) { return WTERMSIG(s); }
#endif
}  // namespace Ftl::SysDetail

export namespace Ftl {
// The names are in parentheses so that the macros of the same names do not expand here.
inline bool(S_ISBLK)(::mode_t m) { return SysDetail::is_blk(m); }
inline bool(S_ISCHR)(::mode_t m) { return SysDetail::is_chr(m); }
inline bool(S_ISDIR)(::mode_t m) { return SysDetail::is_dir(m); }
inline bool(S_ISFIFO)(::mode_t m) { return SysDetail::is_fifo(m); }
inline bool(S_ISLNK)(::mode_t m) { return SysDetail::is_lnk(m); }
inline bool(S_ISREG)(::mode_t m) { return SysDetail::is_reg(m); }
inline bool(S_ISSOCK)(::mode_t m) { return SysDetail::is_sock(m); }
#if !defined(__wasi__)
inline bool(WIFEXITED)(int s) { return SysDetail::exited(s); }
inline int(WEXITSTATUS)(int s) { return SysDetail::exit_status(s); }
inline bool(WIFSIGNALED)(int s) { return SysDetail::signaled(s); }
inline int(WTERMSIG)(int s) { return SysDetail::term_signal(s); }
#endif
}  // namespace Ftl

export namespace Ftl::Sys {

inline int& error() { return errno; }

#if !defined(__wasi__)
// sa_handler is a macro for a member of a union in some libraries.
using SignalHandler = void (*)(int);
inline SignalHandler handler(const struct sigaction& s) { return s.sa_handler; }
inline void set_handler(struct sigaction& s, SignalHandler h) { s.sa_handler = h; }
#endif

inline constexpr int EAcces = EACCES, EExist = EEXIST, EIntr = EINTR, EInval = EINVAL, EIsDir = EISDIR, ELoop = ELOOP,
                     ENoEnt = ENOENT, ENoSpc = ENOSPC, ENoSys = ENOSYS, ENotDir = ENOTDIR;

inline constexpr int ORdOnly = O_RDONLY, OWrOnly = O_WRONLY, ORdWr = O_RDWR, OCreat = O_CREAT, OExcl = O_EXCL,
                     OTrunc = O_TRUNC, OAppend = O_APPEND, ONonblock = O_NONBLOCK, ONoFollow = O_NOFOLLOW,
                     OCloexec = O_CLOEXEC, AtFdcwd = AT_FDCWD;
inline constexpr int FOk = F_OK, WOk = W_OK, XOk = X_OK, FSetfl = F_SETFL;
inline constexpr int SeekSet = SEEK_SET, SeekCur = SEEK_CUR;
inline constexpr int ScPageSize = _SC_PAGESIZE, ScProcessorsOnline = _SC_NPROCESSORS_ONLN;

inline constexpr int ProtRead = PROT_READ, ProtWrite = PROT_WRITE, MapPrivate = MAP_PRIVATE,
                     MapAnonymous = MAP_ANONYMOUS;
inline void* const MapFailed = MAP_FAILED;
inline constexpr int MadvHugepage = MADV_HUGEPAGE, MadvNoHugepage = MADV_NOHUGEPAGE;

inline constexpr auto RlimitAs = RLIMIT_AS, RlimitStack = RLIMIT_STACK;
inline constexpr auto RlimInfinity = RLIM_INFINITY;
inline constexpr int PthreadCreateDetached = PTHREAD_CREATE_DETACHED;

inline constexpr int SigHup = SIGHUP, SigInt = SIGINT, SigIll = SIGILL, SigAbrt = SIGABRT, SigFpe = SIGFPE,
                     SigBus = SIGBUS, SigSegv = SIGSEGV, SigTerm = SIGTERM;
#if !defined(__wasi__)
inline constexpr int SigKill = SIGKILL, SigAlrm = SIGALRM, WNoHang = WNOHANG;
inline const auto SigDfl = SIG_DFL;
inline constexpr int SaSiginfo = SA_SIGINFO, SaOnstack = SA_ONSTACK, SaNodefer = SA_NODEFER;
#endif
#if !defined(__wasi__) && !defined(__ftl_windows__)
inline constexpr int SigBlock = SIG_BLOCK, SigSetMask = SIG_SETMASK, ClockRealtime = CLOCK_REALTIME;
#endif
#if defined(__linux__)
inline constexpr int EAddrInUse = EADDRINUSE, AfUnix = AF_UNIX, SockDgram = SOCK_DGRAM, SockCloexec = SOCK_CLOEXEC,
                     PrSetThpDisable = PR_SET_THP_DISABLE, PrGetThpDisable = PR_GET_THP_DISABLE, SysPidfdOpen = SYS_pidfd_open;
inline constexpr short PollIn = POLLIN;
#endif

}  // namespace Ftl::Sys
