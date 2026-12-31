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

// All methods store the address of the interrupted instruction as is,
// but one less than the return address for the callers:
// the call may be the last instruction of a function or a line.

#if defined(__APPLE__)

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
  // Each frame record consists of the caller's frame pointer
  // and the return address, and lies above the previous one.
  while (fp >= sp && fp < end && end - fp >= 2 * sizeof(uintptr_t) &&
         fp % sizeof(uintptr_t) == 0) {
    const uintptr_t* record = (const uintptr_t*)fp;
    if (record[1] == 0 || !add_frame(record[1] - 1)) {
      break;
    }
    sp = fp + 1;
    fp = record[0];
  }
}

#else

// The trace starts in the handler, only what follows this address is relevant.
// It can occur again further up in case of a recursion, only the first one
// counts. If it is not known, the frames of the handler are part of the trace.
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

#if defined(HAVE_LIBUNWIND)

static void collect_frames(void* context) {
  unw_context_t uc;
  unw_cursor_t cursor;
  if (unw_getcontext(&uc) != 0 || unw_init_local(&cursor, &uc) != 0) {
    return;
  }

  uintptr_t start = interrupted_pc(context);
  int exact = 1;
  do {
    unw_word_t ip;
    if (unw_get_reg(&cursor, UNW_REG_IP, &ip) != 0) {
      break;
    }

    if ((uintptr_t)ip == start) {
      start = UNKNOWN_PC;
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

static void cb_ignore_error(void* data, const char* msg, int errnum);

static int cb_add_frame(void* data, uintptr_t pc) {
  // Already adjusted, except in the interrupted frame
  uintptr_t* start = (uintptr_t*)data;
  if (pc == *start) {
    *start = UNKNOWN_PC;
    n_frames = 0;
  }
  return !add_frame(pc);
}

static void collect_frames(void* context) {
  uintptr_t start = interrupted_pc(context);
  struct backtrace_state* state = backtrace_create_state(
    NULL,
    BACKTRACE_SUPPORTS_THREADS,
    cb_ignore_error,
    NULL
  );
  if (state != NULL) {
    backtrace_simple(state, 0, cb_add_frame, cb_ignore_error, &start);
  }
}

#endif

#endif

// Shared libraries ------------------------------------------------------------

// The offset is what `addr2line -e <path>` expects,
// on macOS it is the argument to `atos -o <path> -offset`.
typedef struct {
  uintptr_t pc;
  const char* path;
  uintptr_t offset;
  // Only on macOS
  const char* symbol;
} module_t;

#ifdef __APPLE__

static void find_module(module_t* module) {
  Dl_info info;
  if (dladdr((const void*)module->pc, &info) != 0) {
    module->path = info.dli_fname;
    module->offset = module->pc - (uintptr_t)info.dli_fbase;
    module->symbol = info.dli_sname;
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
      return 1;
    }
  }
  return 0;
}

static void find_module(module_t* module) {
  dl_iterate_phdr(cb_find_module, module);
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
    add_string(function);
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

static void cb_ignore_error(void* data, const char* msg, int errnum) {}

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
  // A state does not see libraries that are loaded after its first use,
  // so the one from the warm-up is no good here.
  struct backtrace_state* state = NULL;
  if (with_symbols) {
    state = backtrace_create_state(
      NULL,
      BACKTRACE_SUPPORTS_THREADS,
      cb_ignore_error,
      NULL
    );
  }
#endif

  for (; next_frame < n_frames; ++next_frame) {
    module_t module = { frames[next_frame], NULL, 0, NULL };
    find_module(&module);

#ifdef CRASH_LIBBACKTRACE
    if (state != NULL) {
      print_data_t data = { state, &module, 0 };
      backtrace_pcinfo(
        state,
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
};

#define N_SLOTS (sizeof(slots) / sizeof(*slots))

static volatile sig_atomic_t enabled = 0;

// Set by the one thread that prints a trace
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

static void print_trace(void* context) {
  n_frames = 0;
  truncated = 0;
  next_frame = 0;
  stage = 0;

  // The process is in an unknown state, the code below may crash as well.
  // In this case the nested handler returns to this place,
  // and we carry on with the next, less ambitious stage.
  sigsetjmp(recover, 1);
  can_recover = 1;

  // A signal that is raised by a fault kills the process if it is blocked.
  // The original mask is restored below, and by siglongjmp().
  sigset_t fatal, mask;
  sigemptyset(&fatal);
  for (size_t i = 0; i < N_SLOTS; ++i) {
    sigaddset(&fatal, slots[i].signal);
  }
  pthread_sigmask(SIG_UNBLOCK, &fatal, &mask);

  line_length = 0;
  if (stage == 0) {
    stage = 1;
    collect_frames(context);
  }
  if (stage == 1) {
    stage = 2;
    print_frames(1);
  }
  if (stage == 2) {
    stage = 3;
    // Does nothing if the previous stage has completed
    print_frames(0);
  }

  pthread_sigmask(SIG_SETMASK, &mask, NULL);
  can_recover = 0;
}

static void call_previous(
  const slot_t* slot,
  int sig,
  siginfo_t* info,
  void* context
) {
  const struct sigaction* previous = &slot->previous;

  if (previous->sa_handler == SIG_DFL) {
    // Blocked at this point, delivered when our handler returns
    sigaction(sig, previous, NULL);
    raise(sig);
    return;
  }

  // Mimic the environment that the kernel would have provided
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

  if (enabled) {
    // If several threads crash at the same time, let the first one finish,
    // because the handler called at the end usually terminates the process.
    int acquired = !__sync_lock_test_and_set(&busy, 1);
    for (int i = 0; i < 10 && !acquired; ++i) {
      sleep(1);
      acquired = !__sync_lock_test_and_set(&busy, 1);
    }

    if (acquired) {
      owner = pthread_self();
      end_line();
      add_string("*** winch: caught signal ");
      add_number((uintptr_t)sig, 10, 1);
      add_string(" (");
      add_string(slot->name);
      add_string("), native stack trace:");
      end_line();
      print_trace(context);
      __sync_lock_release(&busy);
    }
  }

  errno = old_errno;
  call_previous(slot, sig, info, context);
}

// Interface -------------------------------------------------------------------

static int is_crash_handler(const struct sigaction* action) {
  return (action->sa_flags & SA_SIGINFO) &&
         action->sa_sigaction == crash_handler;
}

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
  if (n_frames == 0) {
    add_frame((uintptr_t)&warm_up);
  }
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
