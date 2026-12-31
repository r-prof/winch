#if defined(__linux__) && !defined(_GNU_SOURCE)
// For dl_iterate_phdr()
#define _GNU_SOURCE
#endif

#define R_NO_REMAP
#include <R.h>
#include <Rinternals.h>

#ifdef HAVE_LIBUNWIND

#define __STDC_FORMAT_MACROS
#include <inttypes.h>

#define UNW_LOCAL_ONLY
#include <libunwind.h>

// UNW_VERSION is defined by the libunwind of the nongnu.org project,
// but not by the one of the LLVM project.
#if defined(__linux__) && defined(UNW_VERSION)
#define KEEP_NAME_CACHE
#include <link.h>
#include <stddef.h>
#endif

void* buf[10000];

// Remembers the names of functions, because unw_get_proc_name() is slow:
// libunwind keeps nothing between calls,
// it reads /proc/self/maps, maps the library file into memory
// and searches the entire symbol table for each frame.
// The start of the function must be part of the key:
// the libunwind of the nongnu.org project looks up the name of a call frame
// at ip - 1, but the name of a frame interrupted by a signal at ip.
// If ip is the first instruction of a function, these are different functions,
// and only the start tells them apart.
#define NAME_CACHE_SIZE   1024
#define NAME_CACHE_PROBES 8

typedef struct {
  unw_word_t ip;  // 0: unused
  unw_word_t start_ip;
} name_cache_key_t;

static name_cache_key_t name_cache_keys[NAME_CACHE_SIZE];
// Character vector, element i is the name for name_cache_keys[i]
static SEXP name_cache_names = NULL;

#ifdef KEEP_NAME_CACHE

typedef struct {
  int valid;
  // Number of libraries loaded and unloaded since the start of the process
  unsigned long long adds;
  unsigned long long subs;
} library_state_t;

static int cb_get_library_state(
  struct dl_phdr_info* info,
  size_t size,
  void* data
) {
  library_state_t* state = (library_state_t*)data;

  // The counters are missing in old versions of the C library
  if (size >=
      offsetof(struct dl_phdr_info, dlpi_subs) + sizeof(info->dlpi_subs)) {
    state->adds = info->dlpi_adds;
    state->subs = info->dlpi_subs;
    state->valid = 1;
  }

  // The counters are the same for all libraries, stop after the first
  return 1;
}

// Libraries stay where they are until they are unloaded.
// If none was loaded or unloaded since the last call,
// each instruction pointer still belongs to the same function.
static int name_cache_is_current(void) {
  static library_state_t last = { 0 };

  library_state_t state = { 0 };
  dl_iterate_phdr(cb_get_library_state, &state);

  int current = state.valid && last.valid && state.adds == last.adds &&
                state.subs == last.subs;
  last = state;
  return current;
}

#else  // #ifdef KEEP_NAME_CACHE

// Names are only reused within one stack trace:
// a library can't be unloaded while its functions are on the stack.
static int name_cache_is_current(void) {
  return 0;
}

#endif  // #ifdef KEEP_NAME_CACHE

static void name_cache_init(void) {
  if (name_cache_names == NULL) {
    SEXP names = PROTECT(Rf_allocVector(STRSXP, NAME_CACHE_SIZE));
    R_PreserveObject(names);
    name_cache_names = names;
    UNPROTECT(1);

    // The calls above may run a finalizer that in turn obtains a stack trace.
    // Its keys belong to the vector that was just replaced.
    memset(name_cache_keys, 0, sizeof(name_cache_keys));
  }

  if (!name_cache_is_current()) {
    memset(name_cache_keys, 0, sizeof(name_cache_keys));
  }
}

static size_t name_cache_slot(unw_word_t ip, int probe) {
  // Fibonacci hashing, uses bits 32 to 41 of the product:
  // unlike the lowest bits, they depend on most bits of the address
  uint64_t hash = (uint64_t)ip * UINT64_C(0x9E3779B97F4A7C15);
  return ((size_t)(hash >> 32) + probe) % NAME_CACHE_SIZE;
}

// Returns NULL if the name is not known.
static SEXP name_cache_get(unw_word_t ip, unw_word_t start_ip) {
  // Would match unused slots
  if (ip == 0) {
    return NULL;
  }

  for (int probe = 0; probe < NAME_CACHE_PROBES; ++probe) {
    size_t slot = name_cache_slot(ip, probe);
    if (name_cache_keys[slot].ip == ip &&
        name_cache_keys[slot].start_ip == start_ip) {
      return STRING_ELT(name_cache_names, slot);
    }
  }
  return NULL;
}

// Must not allocate R memory:
// an allocation may run a finalizer that in turn obtains a stack trace,
// which would use the cache while a name and its key do not match.
static void name_cache_set(unw_word_t ip, unw_word_t start_ip, SEXP name) {
  // Overwrite the first candidate if all are in use
  size_t slot = name_cache_slot(ip, 0);
  for (int probe = 0; probe < NAME_CACHE_PROBES; ++probe) {
    size_t candidate = name_cache_slot(ip, probe);
    if (name_cache_keys[candidate].ip == 0) {
      slot = candidate;
      break;
    }
  }

  SET_STRING_ELT(name_cache_names, slot, name);
  name_cache_keys[slot].ip = ip;
  name_cache_keys[slot].start_ip = start_ip;
}

SEXP winch_trace_back_unwind(void) {
  unw_context_t uc;
  memset(&uc, 0, sizeof(uc));

  int unw;
  unw = unw_getcontext(&uc);
  if (unw != 0) {
    Rf_error("unw_getcontext() error: %d", unw);
  }

  unw_cursor_t cursor;
  memset(&cursor, 0, sizeof(cursor));
  unw = unw_init_local(&cursor, &uc);
  if (unw != 0) {
    Rf_error("unw_init_local() error: %d", unw);
  }

  // Two less: ignore our call
  const int size_base = 1 - 2;

  R_xlen_t size = size_base;
  for (unw_cursor_t cursor1 = cursor;; ++size) {
    unw = unw_step(&cursor1);
    if (unw == 0) {
      break;
    }
    if (unw < 0) {
      Rf_error("unw_step() error: %d", unw);
    }
  }

  if (size < 0) {
    size = 0;
  }

  name_cache_init();

  SEXP out_name = PROTECT(Rf_allocVector(STRSXP, size));
  SEXP out_ip = PROTECT(Rf_allocVector(STRSXP, size));

  R_xlen_t i = size_base;
  // Use another copy of cursor to pacify valgrind
  for (unw_cursor_t cursor2 = cursor;; ++i) {
    unw = unw_step(&cursor2);
    if (unw == 0) {
      break;
    }
    if (unw < 0) {
      Rf_error("unw_step() error: %d", unw);
    }

    if (i < 0) {
      continue;
    }

    unw_proc_info_t pi;
    unw = unw_get_proc_info(&cursor2, &pi);
    if (unw != 0) {
      Rf_error("unw_get_proc_info() error: %d", unw);
    }

    unw_word_t ip;
    unw = unw_get_reg(&cursor2, UNW_REG_IP, &ip);
    if (unw != 0) {
      Rf_error("unw_get_reg() error: %d", unw);
    }

    SEXP name = name_cache_get(ip, pi.start_ip);
    if (name != NULL) {
      SET_STRING_ELT(out_name, i, name);
    } else {
      char buf[1000];
      unw_word_t off;
      unw = unw_get_proc_name(&cursor2, buf, sizeof(buf) / sizeof(*buf), &off);
      const int has_name = (unw == 0 || unw == -UNW_ENOMEM);
      if (!has_name) {
        snprintf(
          buf,
          sizeof(buf) / sizeof(*buf),
          "<unw_get_proc_name() error: %d>",
          unw
        );
      }
      buf[sizeof(buf) / sizeof(*buf) - 1] = '\0';

      name = Rf_mkCharCE(buf, CE_UTF8);
      SET_STRING_ELT(out_name, i, name);
#ifdef KEEP_NAME_CACHE
      // Code generated at run time can be replaced without notice
      const int is_generated = (pi.format == UNW_INFO_FORMAT_DYNAMIC);
#else
      const int is_generated = 0;
#endif
      if (has_name && !is_generated) {
        name_cache_set(ip, pi.start_ip, name);
      }
    }

    char ip_buf[33];
    snprintf(ip_buf, 33, "%.16" PRIxPTR, pi.start_ip);
    // snprintf(ip_buf, sizeof(ip_buf) / sizeof(buf), "%p", (void*)pi.start_ip);
    ip_buf[sizeof(ip_buf) / sizeof(*ip_buf) - 1] = '\0';
    SET_STRING_ELT(out_ip, i, Rf_mkCharCE(ip_buf, CE_UTF8));
  }

  SEXP out = PROTECT(Rf_allocVector(VECSXP, 2));
  SET_VECTOR_ELT(out, 0, out_name);
  SET_VECTOR_ELT(out, 1, out_ip);

  // FIXME: Mimic ExtractSymbols() from gperftools -- use or rebuild addr2line

  UNPROTECT(3);
  return out;
}

#else  // #ifdef HAVE_LIBUNWIND

SEXP winch_trace_back_unwind(void) {
  Rf_error("libunwind not supported on this platform.");
}

#endif  // #ifdef HAVE_LIBUNWIND
