/* LD_PRELOAD helper for #952: on SIGSEGV/SIGBUS, print the raw backtrace (module(+offset)) of the
 * faulting thread to stderr, then re-raise with the default action. Offsets are resolved
 * afterwards with addr2line. */
#define _GNU_SOURCE
#include <execinfo.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

static void on_fault(int sig, siginfo_t *si, void *ctx) {
    (void)si; (void)ctx;
    void *frames[64];
    int n = backtrace(frames, 64);
    const char hdr[] = "== segv_bt: fault backtrace ==\n";
    write(2, hdr, sizeof hdr - 1);
    backtrace_symbols_fd(frames, n, 2);
    signal(sig, SIG_DFL);
    raise(sig);
}

__attribute__((constructor)) static void install(void) {
    void *warm[1];
    backtrace(warm, 1); /* load libgcc before any fault */
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    static char stack[1 << 16];
    stack_t ss = { .ss_sp = stack, .ss_size = sizeof stack, .ss_flags = 0 };
    sigaltstack(&ss, 0);
    sigaction(SIGSEGV, &sa, 0);
    sigaction(SIGBUS, &sa, 0);
}
