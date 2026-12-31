// Prints a native stack trace when the process receives a fatal signal.
//
// Everything that is reachable from crash_handler() runs in a signal handler:
// no malloc(), no R API, no stdio.
// Output goes to file descriptor 2 with write(), numbers are formatted by hand.

// For dl_iterate_phdr()
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#define R_NO_REMAP
#include <R.h>
#include <Rinternals.h>

#ifdef HAVE_LIBBACKTRACE
#include <backtrace.h>
#include <backtrace-supported.h>
// Without mmap(), libbacktrace uses malloc(), which can deadlock in a handler.
#if BACKTRACE_SUPPORTED && !BACKTRACE_USES_MALLOC
#define CRASH_LIBBACKTRACE
#endif
#endif

#if defined(__APPLE__) && (defined(__x86_64__) || defined(__aarch64__))
#define CRASH_SUPPORTED
#elif defined(__ELF__) && \
  (defined(HAVE_LIBUNWIND) || defined(CRASH_LIBBACKTRACE))
#define CRASH_SUPPORTED
#endif

#ifdef CRASH_SUPPORTED

#include <errno.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#ifdef __APPLE__
#include <dlfcn.h>
#include <sys/ucontext.h>
#else
#include <link.h>
#ifdef HAVE_LIBUNWIND
#define UNW_LOCAL_ONLY
#include <libunwind.h>
#endif
#endif

// Output ----------------------------------------------------------------------

// Off during the warm-up
static int print_output = 0;

static char line[2048];
static size_t line_length = 0;

static void add_string(const char* x) {
  // Leaves room for the newline
  while (*x != '\0' && line_length < sizeof(line) - 1) {
    line[line_length++] = *x++;
  }
}

// Mangled names can be longer than the line, the location comes after them
#define MAX_NAME 512

static void add_name(const char* x) {
  size_t i = 0;
  for (; i < MAX_NAME && x[i] != '\0' && line_length < sizeof(line) - 1; ++i) {
    line[line_length++] = x[i];
  }
  if (i == MAX_NAME && x[i] != '\0') {
    // Don't cut a multibyte character in UTF-8 in half, it has up to four bytes
    while (i > MAX_NAME - 3 && ((unsigned char)x[i] & 0xc0) == 0x80) {
      --i;
      --line_length;
    }
    add_string("...");
  }
}

static void add_number(uintptr_t x, unsigned base, int width) {
  char digits[2 * sizeof(x) + 5];
  char* p = digits + sizeof(digits);
  *--p = '\0';
  do {
    *--p = "0123456789abcdef"[x % base];
    x /= base;
    --width;
  } while (p > digits && (x > 0 || width > 0));
  add_string(p);
}

static void end_line(void) {
  line[line_length++] = '\n';
  const char* p = line;
  while (print_output && line_length > 0) {
    ssize_t written = write(2, p, line_length);
    if (written < 0 && errno == EINTR) {
      continue;
    }
    if (written <= 0) {
      break;
    }
    p += written;
    line_length -= (size_t)written;
  }
  line_length = 0;
}

// Shared libraries ------------------------------------------------------------

// The offset is what `addr2line -e <path>` expects,
// on macOS it is the argument to `atos -o <path> -offset`.
typedef struct {
  uintptr_t pc;
  const char* path;
  uintptr_t offset;
  // Only on macOS
  const char* symbol;
  // Can the memory at this address contain code?
  int executable;
} module_t;

#ifdef __APPLE__

static void find_module(module_t* module) {
  Dl_info info;
  if (dladdr((const void*)module->pc, &info) != 0) {
    module->path = info.dli_fname;
    module->offset = module->pc - (uintptr_t)info.dli_fbase;
    module->symbol = info.dli_sname;
    // Not known, only a call to a valid address in a data segment is affected
    module->executable = 1;
  }
}

#else

// The path of the main program, the dynamic linker reports an empty string
static char program_path[1024];

static int cb_find_module(struct dl_phdr_info* info, size_t size, void* data) {
  module_t* module = (module_t*)data;
  for (int i = 0; i < info->dlpi_phnum; ++i) {
    if (info->dlpi_phdr[i].p_type != PT_LOAD) {
      continue;
    }
    uintptr_t start = info->dlpi_addr + info->dlpi_phdr[i].p_vaddr;
    if (module->pc >= start &&
        module->pc - start < info->dlpi_phdr[i].p_memsz) {
      int has_name = info->dlpi_name != NULL && info->dlpi_name[0] != '\0';
      module->path = has_name ? info->dlpi_name : program_path;
      module->offset = module->pc - info->dlpi_addr;
      module->executable = (info->dlpi_phdr[i].p_flags & PF_X) != 0;
      return 1;
    }
  }
  return 0;
}

static void find_module(module_t* module) {
  dl_iterate_phdr(cb_find_module, module);
}

#endif

// Is the address in the executable code of a loaded library?
static int is_in_code(uintptr_t pc) {
  module_t module = { pc, NULL, 0, NULL, 0 };
  find_module(&module);
  return module.executable;
}

// libbacktrace ----------------------------------------------------------------

#ifdef CRASH_LIBBACKTRACE

static void cb_ignore_error(void* data, const char* msg, int errnum) {}

// How many libraries have been loaded and unloaded so far?
typedef struct {
  int known;
  unsigned long long adds;
  unsigned long long subs;
} loads_t;

#if defined(__linux__) || defined(__FreeBSD__)

static int cb_count_loads(struct dl_phdr_info* info, size_t size, void* data) {
  loads_t* loads = (loads_t*)data;
  // Old C libraries pass a smaller structure without these fields
  if (size >=
      offsetof(struct dl_phdr_info, dlpi_subs) + sizeof(info->dlpi_subs)) {
    loads->known = 1;
    loads->adds = info->dlpi_adds;
    loads->subs = info->dlpi_subs;
  }
  // The same for all libraries
  return 1;
}

static void count_loads(loads_t* loads) {
  dl_iterate_phdr(cb_count_loads, loads);
}

#else

// Not all C libraries have the fields, a new state is created for each use
static void count_loads(loads_t* loads) {}

#endif

static struct backtrace_state* state = NULL;
static loads_t state_loads;

// A state takes many megabytes and cannot be freed, so it is reused.
// The first one is created during the warm-up.
// It sees only the libraries that are loaded at the time of its first use.
// If this has changed, the handler must create a new state:
// otherwise, frames in new libraries would have no source location,
// and those at a reused address would show the wrong one.
// MAX_TRACES limits how often this happens.
static struct backtrace_state* get_state(void) {
  loads_t loads = { 0, 0, 0 };
  count_loads(&loads);
  if (state == NULL || !loads.known || loads.adds != state_loads.adds ||
      loads.subs != state_loads.subs) {
    state = backtrace_create_state(
      NULL,
      BACKTRACE_SUPPORTS_THREADS,
      cb_ignore_error,
      NULL
    );
    state_loads = loads;
  }
  return state;
}

#endif

// Frames ----------------------------------------------------------------------

#define MAX_FRAMES 128

static uintptr_t frames[MAX_FRAMES];
static volatile int n_frames = 0;
static volatile int truncated = 0;

// Returns 0 if there is no room for more
static int add_frame(uintptr_t pc) {
  if (n_frames == MAX_FRAMES) {
    truncated = 1;
    return 0;
  }
  frames[n_frames] = pc;
  ++n_frames;
  return 1;
}

static void insert_frame(int pos, uintptr_t pc) {
  if (n_frames == MAX_FRAMES) {
    truncated = 1;
    --n_frames;
  }
  memmove(
    frames + pos + 1,
    frames + pos,
    (size_t)(n_frames - pos) * sizeof(*frames)
  );
  frames[pos] = pc;
  ++n_frames;
}

// All methods store the address of the interrupted instruction as is,
// but one less than the return address for the callers:
// the call may be the last instruction of a function or a line.

#if defined(__APPLE__)

#if defined(__aarch64__)

static int is_in_same_function(uintptr_t pc1, uintptr_t pc2) {
  Dl_info info1, info2;
  return dladdr((const void*)pc1, &info1) != 0 &&
         dladdr((const void*)pc2, &info2) != 0 && info1.dli_saddr != NULL &&
         info1.dli_saddr == info2.dli_saddr;
}

#endif

// Follows the frame pointers, which the platform's ABI prescribes.
// The system's libunwind can call malloc() when it caches unwind information.
static void collect_frames(void* context) {
  if (context == NULL) {
    return;
  }

  const ucontext_t* uc = (const ucontext_t*)context;
#if defined(__x86_64__)
  uintptr_t pc = uc->uc_mcontext->__ss.__rip;
  uintptr_t fp = uc->uc_mcontext->__ss.__rbp;
  uintptr_t sp = uc->uc_mcontext->__ss.__rsp;
#else
  uintptr_t pc = uc->uc_mcontext->__ss.__pc;
  uintptr_t fp = uc->uc_mcontext->__ss.__fp;
  uintptr_t sp = uc->uc_mcontext->__ss.__sp;
#endif
  uintptr_t end = (uintptr_t)pthread_get_stackaddr_np(pthread_self());

  add_frame(pc);

  // Without a frame record for the interrupted function,
  // the records start with the caller, and give only the caller's caller.
  // The return address to the caller must come from elsewhere.
  uintptr_t caller = 0;
#if defined(__aarch64__)
  // It is in the link register until the interrupted function calls another.
  // From then on, the register points into the interrupted function itself.
  caller = uc->uc_mcontext->__ss.__lr;
  if (caller != 0 && !is_in_same_function(pc, caller - 1) &&
      is_in_code(caller - 1)) {
    add_frame(caller - 1);
  } else {
    caller = 0;
  }
#endif

  // Each frame record consists of the caller's frame pointer
  // and the return address, and lies above the previous one.
  while (fp >= sp && fp < end && end - fp >= 2 * sizeof(uintptr_t) &&
         fp % sizeof(uintptr_t) == 0) {
    const uintptr_t* record = (const uintptr_t*)fp;
    if (record[1] == 0) {
      break;
    }
    // The interrupted function has a frame record, but no call yet
    int is_known = record[1] == caller;
    caller = 0;
    if (!is_known && !add_frame(record[1] - 1)) {
      break;
    }
    sp = fp + 1;
    fp = record[0];
  }
}

// The interrupted address is always the first frame already.
// On x86-64, the caller may still be missing, see collect_frames().
// This reads from the stack and can fail, the other frames are safe by now.
static void add_interrupted_frame(void* context) {
#if defined(__x86_64__)
  if (context == NULL || n_frames == 0) {
    return;
  }

  // The return address is on top of the stack
  // after a call through a bad function pointer.
  // A function without a frame can have moved the stack pointer,
  // and cannot be told from one with a frame: its caller remains missing.
  const ucontext_t* uc = (const ucontext_t*)context;
  uintptr_t pc = uc->uc_mcontext->__ss.__rip;
  uintptr_t sp = uc->uc_mcontext->__ss.__rsp;
  uintptr_t end = (uintptr_t)pthread_get_stackaddr_np(pthread_self());
  if (!is_in_code(pc) && sp < end && end - sp >= sizeof(uintptr_t) &&
      sp % sizeof(uintptr_t) == 0) {
    uintptr_t caller = *(const uintptr_t*)sp;
    if (caller != 0 && is_in_code(caller - 1)) {
      insert_frame(1, caller - 1);
    }
  }
#endif
}

#else

// The trace starts in the handler, only what follows this address is relevant.
// It can occur again further up in case of a recursion,
// only the first one counts.
// If it is not known, the frames of the handler are part of the trace.
#define UNKNOWN_PC UINTPTR_MAX

static uintptr_t interrupted_pc(void* context) {
  if (context == NULL) {
    return UNKNOWN_PC;
  }

#if defined(__linux__) && defined(__x86_64__)
  return (uintptr_t)((ucontext_t*)context)->uc_mcontext.gregs[REG_RIP];
#elif defined(__linux__) && defined(__aarch64__)
  return (uintptr_t)((ucontext_t*)context)->uc_mcontext.pc;
#else
  return UNKNOWN_PC;
#endif
}

// Only valid if the interrupted address is not in a function,
// because of a call through a bad function pointer.
// No instruction was executed after the call,
// the return address is still where the call has put it.
static uintptr_t interrupted_return_address(void* context) {
#if defined(__linux__) && defined(__x86_64__)
  uintptr_t sp = (uintptr_t)((ucontext_t*)context)->uc_mcontext.gregs[REG_RSP];
  return *(const uintptr_t*)sp;
#elif defined(__linux__) && defined(__aarch64__)
  return (uintptr_t)((ucontext_t*)context)->uc_mcontext.regs[30];
#else
  return 0;
#endif
}

// Where the relevant part starts, UNKNOWN_PC once this address is reached
static volatile uintptr_t start_pc = UNKNOWN_PC;

#if defined(HAVE_LIBUNWIND)

static void collect_frames(void* context) {
  start_pc = interrupted_pc(context);

  unw_context_t uc;
  unw_cursor_t cursor;
  if (unw_getcontext(&uc) != 0 || unw_init_local(&cursor, &uc) != 0) {
    return;
  }

  int exact = 1;
  do {
    unw_word_t ip;
    if (unw_get_reg(&cursor, UNW_REG_IP, &ip) != 0) {
      break;
    }

    if ((uintptr_t)ip == start_pc) {
      start_pc = UNKNOWN_PC;
      n_frames = 0;
      exact = 1;
    }

    if (!add_frame((uintptr_t)ip - (exact || ip == 0 ? 0 : 1))) {
      break;
    }
    exact = 0;
  } while (unw_step(&cursor) > 0);
}

#else

static int cb_add_frame(void* data, uintptr_t pc) {
  // Already adjusted, except in the interrupted frame
  if (pc == start_pc) {
    start_pc = UNKNOWN_PC;
    n_frames = 0;
  }
  return !add_frame(pc);
}

static void collect_frames(void* context) {
  start_pc = interrupted_pc(context);

  struct backtrace_state* unwinder = get_state();
  if (unwinder != NULL) {
    backtrace_simple(unwinder, 0, cb_add_frame, cb_ignore_error, NULL);
  }
}

#endif

// The unwinder of the compiler stops in the handler, or crashes,
// if the interrupted address is not in a function.
// Shows at least where this happened, before the frames of the handler.
// If the address is in memory that is mapped but not executable,
// the unwinder can also stop right there, or follow the frame pointers.
// Only the caller is missing then.
static void add_interrupted_frame(void* context) {
  uintptr_t pc = interrupted_pc(context);
  if (pc == UNKNOWN_PC) {
    return;
  }

  if (start_pc != UNKNOWN_PC) {
    insert_frame(0, pc);
  } else if (n_frames == 0 || frames[0] != pc) {
    return;
  }

  if (!is_in_code(pc)) {
    uintptr_t caller = interrupted_return_address(context) - 1;
    int is_known = n_frames > 1 && frames[1] == caller;
    if (!is_known && is_in_code(caller)) {
      insert_frame(1, caller);
    }
  }
}

#endif

// Printing --------------------------------------------------------------------

static volatile int next_frame = 0;

static void print_frame(
  const module_t* module,
  const char* function,
  const char* filename,
  int lineno
) {
  add_string(next_frame < 10 ? "  #" : next_frame < 100 ? " #" : "#");
  add_number((uintptr_t)next_frame, 10, 1);
  add_string(" 0x");
  add_number(module->pc, 16, 2 * sizeof(module->pc));
  if (function != NULL) {
    add_string(" in ");
    add_name(function);
  }
  if (filename != NULL) {
    add_string(" at ");
    add_string(filename);
    add_string(":");
    add_number((uintptr_t)lineno, 10, 1);
  }
  if (module->path != NULL) {
    add_string(" (");
    add_string(module->path);
    add_string("+0x");
    add_number(module->offset, 16, 1);
    add_string(")");
  }
  end_line();
}

#ifdef CRASH_LIBBACKTRACE

typedef struct {
  struct backtrace_state* state;
  const module_t* module;
  int printed;
} print_data_t;

static void cb_get_symbol(
  void* data,
  uintptr_t pc,
  const char* symname,
  uintptr_t symval,
  uintptr_t symsize
) {
  *(const char**)data = symname;
}

// Called repeatedly if there are inlined functions
static int cb_print_frame(
  void* data,
  uintptr_t pc,
  const char* filename,
  int lineno,
  const char* function
) {
  print_data_t* print_data = (print_data_t*)data;
  if (function == NULL) {
    backtrace_syminfo(
      print_data->state,
      pc,
      cb_get_symbol,
      cb_ignore_error,
      &function
    );
  }
  print_frame(print_data->module, function, filename, lineno);
  print_data->printed = 1;
  return 0;
}

#endif

static void print_frames(int with_symbols) {
#ifdef CRASH_LIBBACKTRACE
  struct backtrace_state* symbols = with_symbols ? get_state() : NULL;
#endif

  for (; next_frame < n_frames; ++next_frame) {
    module_t module = { frames[next_frame], NULL, 0, NULL, 0 };
    find_module(&module);

#ifdef CRASH_LIBBACKTRACE
    if (symbols != NULL) {
      print_data_t data = { symbols, &module, 0 };
      backtrace_pcinfo(
        symbols,
        module.pc,
        cb_print_frame,
        cb_ignore_error,
        &data
      );
      if (!data.printed) {
        cb_print_frame(&data, module.pc, NULL, 0, NULL);
      }
      continue;
    }
#endif

    print_frame(&module, module.symbol, NULL, 0);
  }

  if (truncated) {
    add_string("  ... (more frames omitted)");
    end_line();
    truncated = 0;
  }
}

// Handler ---------------------------------------------------------------------

typedef struct {
  int signal;
  const char* name;
  // Is our handler in place, or did it use to be until someone else took over?
  int installed;
  struct sigaction previous;
} slot_t;

static slot_t slots[] = {
  { .signal = SIGSEGV, .name = "SIGSEGV" },
  { .signal = SIGBUS, .name = "SIGBUS" },
  { .signal = SIGILL, .name = "SIGILL" },
  { .signal = SIGFPE, .name = "SIGFPE" },
  { .signal = SIGABRT, .name = "SIGABRT" },
#if defined(__APPLE__) && defined(__aarch64__)
  // Raised by __builtin_trap(), which raises SIGILL elsewhere.
  // Not handled on other platforms, where mostly debuggers use it.
  { .signal = SIGTRAP, .name = "SIGTRAP" },
#endif
};

#define N_SLOTS (sizeof(slots) / sizeof(*slots))

static volatile sig_atomic_t enabled = 0;

// The process survives if the previous handler repairs the cause and returns.
// Some runtimes do this all the time.
// Limits the output, the time, and the memory needed in this case,
// afterwards the handler only passes on the signal.
#define MAX_TRACES 3

// How many traces have been completed, and by which process?
// A child created by fork() inherits the values, but has its own limit.
// Only changed by the thread that has set `busy`, and when enabling.
static volatile int n_traces = 0;
static volatile pid_t traces_pid = 0;

static int has_traces_left(void) {
  return n_traces < MAX_TRACES || traces_pid != getpid();
}

// Set by the one thread that prints a trace, or uses `recover` otherwise
static volatile int busy = 0;
static pthread_t owner;
// Set while `recover` is valid
static volatile sig_atomic_t can_recover = 0;
static sigjmp_buf recover;

static volatile int stage = 0;

static int is_recovering_thread(void) {
  return can_recover && pthread_equal(owner, pthread_self());
}

// Called if libbacktrace gives up, see R_abort()
void winch_crash_recover(void) {
  if (is_recovering_thread()) {
    siglongjmp(recover, 1);
  }
}

// A signal that is raised by a fault kills the process if it is blocked,
// it must be unblocked while `recover` is in use.
// The original mask must be restored, siglongjmp() also does this.
static void unblock_fatal_signals(sigset_t* old_mask) {
  sigset_t fatal;
  sigemptyset(&fatal);
  for (size_t i = 0; i < N_SLOTS; ++i) {
    sigaddset(&fatal, slots[i].signal);
  }
  pthread_sigmask(SIG_UNBLOCK, &fatal, old_mask);
}

static void print_trace(void* context) {
  n_frames = 0;
  truncated = 0;
  next_frame = 0;
  stage = 0;

  // The process is in an unknown state, the code below may crash as well.
  // In this case the nested handler returns to this place,
  // and we carry on with the next, less ambitious stage.
  if (sigsetjmp(recover, 1) != 0) {
#ifdef CRASH_LIBBACKTRACE
    if (stage == 3) {
      // Interrupted while in use, perhaps in an inconsistent state
      state = NULL;
    }
#endif
  }
  can_recover = 1;

  sigset_t mask;
  unblock_fatal_signals(&mask);

  line_length = 0;
  if (stage == 0) {
    stage = 1;
    collect_frames(context);
  }
  if (stage == 1) {
    stage = 2;
    add_interrupted_frame(context);
  }
  if (stage == 2) {
    stage = 3;
    print_frames(1);
  }
  if (stage == 3) {
    stage = 4;
    // Does nothing if the previous stage has completed
    print_frames(0);
  }

  pthread_sigmask(SIG_SETMASK, &mask, NULL);
  can_recover = 0;
}

static const struct sigaction default_action = { .sa_handler = SIG_DFL };

// Was the signal raised by the interrupted instruction,
// and will it be raised again when the handler returns?
// Only on platforms where the kernel sets a positive code for faults only,
// and where the program continues with the instruction that has failed:
// on others, such as s390x, it can continue with the next one.
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))

static int is_fault(int sig, const siginfo_t* info, void* context) {
  // A process can also queue a signal with any code for itself.
  // SI_KERNEL is also used if the kernel sends a signal for other reasons.
  if (info->si_signo != sig || info->si_code <= 0 ||
      info->si_code == SI_KERNEL) {
    return 0;
  }
  // Here, the kernel reports the address of the instruction
  if ((sig == SIGFPE || sig == SIGILL) &&
      (uintptr_t)info->si_addr != interrupted_pc(context)) {
    return 0;
  }
  // Reports corrupted memory that the process has not accessed yet
#ifdef BUS_MCEERR_AO
  if (sig == SIGBUS && info->si_code == BUS_MCEERR_AO) {
    return 0;
  }
#endif
  // Reports an invalid access some time after it happened
#ifdef SEGV_MTEAERR
  if (sig == SIGSEGV && info->si_code == SEGV_MTEAERR) {
    return 0;
  }
#endif
  return 1;
}

// A handler that was installed after ours may call it without `info`,
// or with an invalid one if it doesn't know about the argument.
static int is_repeatable(int sig, const siginfo_t* info, void* context) {
  if (info == NULL || sig == SIGABRT) {
    return 0;
  }
  // No need to wait, it is always safe to raise the signal
  if (__sync_lock_test_and_set(&busy, 1)) {
    return 0;
  }

  volatile int out = 0;
  owner = pthread_self();
  if (sigsetjmp(recover, 1) == 0) {
    can_recover = 1;
    sigset_t mask;
    unblock_fatal_signals(&mask);
    out = is_fault(sig, info, context);
    pthread_sigmask(SIG_SETMASK, &mask, NULL);
  }
  can_recover = 0;
  __sync_lock_release(&busy);
  return out;
}

#else

static int is_repeatable(int sig, const siginfo_t* info, void* context) {
  return 0;
}

#endif

static void crash_handler(int sig, siginfo_t* info, void* context);

static int is_crash_handler(const struct sigaction* action) {
  return (action->sa_flags & SA_SIGINFO) &&
         action->sa_sigaction == crash_handler;
}

static void call_previous(
  const slot_t* slot,
  int sig,
  siginfo_t* info,
  void* context
) {
  const struct sigaction* previous = &slot->previous;

  if (previous->sa_handler == SIG_DFL) {
    // Must come first, it relies on our handler if it fails
    int repeatable = is_repeatable(sig, info, context);
    sigaction(sig, previous, NULL);
    // If the instruction fails again, the core dump shows the original cause.
    // Otherwise, the signal is blocked at this point,
    // and delivered when our handler returns.
    if (!repeatable) {
      raise(sig);
    }
    return;
  }

  // Mimic the environment that the kernel would have provided
  if (previous->sa_flags & SA_RESETHAND) {
    // Without this, a handler that relies on it and returns
    // would be called again and again.
    // If a handler that was installed after ours has called us, it stays:
    // the kernel would have reset only the handler that it calls.
    struct sigaction current;
    if (sigaction(sig, NULL, &current) == 0 && is_crash_handler(&current)) {
      sigaction(sig, &default_action, NULL);
    }
  }
  pthread_sigmask(SIG_BLOCK, &previous->sa_mask, NULL);
  if (previous->sa_flags & SA_NODEFER) {
    sigset_t self;
    sigemptyset(&self);
    sigaddset(&self, sig);
    pthread_sigmask(SIG_UNBLOCK, &self, NULL);
  }

  // May not return: R jumps to the top level after a C stack overflow
  if (previous->sa_flags & SA_SIGINFO) {
    previous->sa_sigaction(sig, info, context);
  } else {
    previous->sa_handler(sig);
  }
}

static void crash_handler(int sig, siginfo_t* info, void* context) {
  winch_crash_recover();

  int old_errno = errno;

  const slot_t* slot = slots;
  while (slot->signal != sig) {
    ++slot;
  }

  // Checked first: the lock is slow if several threads often take signals
  if (enabled && has_traces_left()) {
    // If several threads crash at the same time, let the first one finish,
    // because the handler called at the end usually terminates the process.
    int acquired = !__sync_lock_test_and_set(&busy, 1);
    for (int i = 0; i < 10 && !acquired; ++i) {
      sleep(1);
      acquired = !__sync_lock_test_and_set(&busy, 1);
    }

    if (acquired) {
      // Another thread may have used the last trace in the meantime
      if (has_traces_left()) {
        if (traces_pid != getpid()) {
          n_traces = 0;
          traces_pid = getpid();
        }
        owner = pthread_self();
        end_line();
        add_string("*** winch: caught signal ");
        add_number((uintptr_t)sig, 10, 1);
        add_string(" (");
        add_string(slot->name);
        add_string("), native stack trace:");
        end_line();
        print_trace(context);
        if (n_traces == MAX_TRACES - 1) {
          add_string("*** winch: no more stack traces from this process");
          end_line();
        }
        // Counted when complete:
        // until then, other threads must wait instead of ending the process
        ++n_traces;
      }
      __sync_lock_release(&busy);
    }
  }

  errno = old_errno;
  call_previous(slot, sig, info, context);
}

// Interface -------------------------------------------------------------------

// Binds the symbols and runs the first call to dl_iterate_phdr(),
// which are not safe in a signal handler.
static void warm_up(void) {
  static int done = 0;
  if (done) {
    return;
  }
  done = 1;

#ifndef __APPLE__
  ssize_t length =
    readlink("/proc/self/exe", program_path, sizeof(program_path) - 1);
  program_path[length < 0 ? 0 : length] = '\0';
#endif

  n_frames = 0;
  truncated = 0;
  next_frame = 0;
  collect_frames(NULL);
  insert_frame(0, (uintptr_t)&warm_up);
  print_frames(1);
}

static void enable(void) {
  warm_up();
  print_output = 1;

  struct sigaction action;
  memset(&action, 0, sizeof(action));
  action.sa_sigaction = crash_handler;
  sigemptyset(&action.sa_mask);
  // R provides an alternate stack for the main thread,
  // without it the handler could not run after a stack overflow.
  action.sa_flags = SA_SIGINFO | SA_ONSTACK;

  for (size_t i = 0; i < N_SLOTS; ++i) {
    slot_t* slot = &slots[i];
    struct sigaction current;
    if (sigaction(slot->signal, NULL, &current) != 0) {
      continue;
    }
    if (is_crash_handler(&current) || current.sa_handler == SIG_IGN) {
      continue;
    }
    if (slot->installed && current.sa_handler != SIG_DFL) {
      // Installed after ours and not removed yet.
      // It may call ours, installing ours again would create a cycle.
      continue;
    }

    slot->previous = current;
    slot->installed = sigaction(slot->signal, &action, NULL) == 0;
  }

  n_traces = 0;
  traces_pid = getpid();
  enabled = 1;
}

static void disable(void) {
  enabled = 0;

  for (size_t i = 0; i < N_SLOTS; ++i) {
    slot_t* slot = &slots[i];
    struct sigaction current;
    if (!slot->installed || sigaction(slot->signal, NULL, &current) != 0) {
      continue;
    }
    // Keep handlers that were installed after ours.
    // They may still call ours, which then only passes on the signal.
    if (is_crash_handler(&current)) {
      sigaction(slot->signal, &slot->previous, NULL);
      slot->installed = 0;
    }
  }
}

SEXP winch_trace_back_on_crash(SEXP enable_) {
  int old = enabled;
  if (LOGICAL(enable_)[0]) {
    enable();
  } else {
    disable();
  }
  return Rf_ScalarLogical(old);
}

SEXP winch_trace_back_on_crash_available(void) {
  return Rf_ScalarLogical(1);
}

void winch_crash_unload(void) {
  disable();
}

#else  // #ifdef CRASH_SUPPORTED

void winch_crash_recover(void) {}

SEXP winch_trace_back_on_crash(SEXP enable_) {
  return Rf_ScalarLogical(0);
}

SEXP winch_trace_back_on_crash_available(void) {
  return Rf_ScalarLogical(0);
}

void winch_crash_unload(void) {}

#endif  // #ifdef CRASH_SUPPORTED
