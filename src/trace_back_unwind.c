#define R_NO_REMAP
#include <R.h>
#include <Rinternals.h>

#ifdef HAVE_LIBUNWIND

#define __STDC_FORMAT_MACROS
#include <inttypes.h>

#define UNW_LOCAL_ONLY
#include <libunwind.h>

void* buf[10000];

// Remembers the names of functions, because unw_get_proc_name() is slow:
// libunwind keeps nothing between calls,
// it reads /proc/self/maps, maps the library file into memory
// and searches the entire symbol table for each frame.
// The start of the function is part of the key only as a safeguard,
// the instruction pointer alone should determine the name.
#define NAME_CACHE_SIZE   1024
#define NAME_CACHE_PROBES 8

typedef struct {
  unw_word_t ip;  // 0: unused
  unw_word_t start_ip;
} name_cache_key_t;

static name_cache_key_t name_cache_keys[NAME_CACHE_SIZE];
// Character vector, element i is the name for name_cache_keys[i]
static SEXP name_cache_names = NULL;

static void name_cache_init(void) {
  if (name_cache_names == NULL) {
    SEXP names = PROTECT(Rf_allocVector(STRSXP, NAME_CACHE_SIZE));
    R_PreserveObject(names);
    name_cache_names = names;
    UNPROTECT(1);
  }

  // Names are only reused within one stack trace:
  // a library can't be unloaded while its functions are on the stack.
  memset(name_cache_keys, 0, sizeof(name_cache_keys));
}

static size_t name_cache_slot(unw_word_t ip, int probe) {
  // Fibonacci hashing, the upper bits are the best
  uint64_t hash = (uint64_t)ip * UINT64_C(0x9E3779B97F4A7C15);
  return ((size_t)(hash >> 32) + probe) % NAME_CACHE_SIZE;
}

// Returns NULL if the name is not known.
static SEXP name_cache_get(unw_word_t ip, unw_word_t start_ip) {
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
// this may run a finalizer that in turn obtains a stack trace.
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
      if (has_name) {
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
