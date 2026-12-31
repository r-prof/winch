#define R_NO_REMAP
#include <R.h>
#include <Rinternals.h>
#include <R_ext/Rdynload.h>

// Compile with `-fvisibility=hidden -DHAVE_VISIBILITY_ATTRIBUTE` if you link to
// this library
#include <R_ext/Visibility.h>
#define export attribute_visible extern

SEXP winch_init_library(SEXP argv0, SEXP force);
SEXP winch_trace_back(SEXP method);
SEXP winch_trace_back_default_method(void);
SEXP winch_call(SEXP function, SEXP env);
SEXP winch_stop(SEXP message);
SEXP winch_trace_back_on_crash(SEXP enable);
SEXP winch_trace_back_on_crash_available(void);

static const R_CallMethodDef CallEntries[] = {
  { "winch_c_init_library", (DL_FUNC)&winch_init_library, 2 },
  { "winch_c_trace_back", (DL_FUNC)&winch_trace_back, 1 },
  { "winch_c_trace_back_default_method",
    (DL_FUNC)&winch_trace_back_default_method },
  { "winch_c_call", (DL_FUNC)&winch_call, 2 },
  { "winch_c_stop", (DL_FUNC)&winch_stop, 1 },
  { "winch_c_trace_back_on_crash", (DL_FUNC)&winch_trace_back_on_crash, 1 },
  { "winch_c_trace_back_on_crash_available",
    (DL_FUNC)&winch_trace_back_on_crash_available,
    0 },

  { NULL, NULL, 0 }
};

void winch_crash_unload(void);

// R calls this routine before it unloads the library,
// the signal handlers must not outlive it.
export void R_unload_winch(DllInfo* dll) {
  winch_crash_unload();
}

// R only finds the unload routine if it is registered,
// because dynamic lookup is turned off below.
// It takes one pointer that it doesn't use and returns nothing,
// this is also how .C() calls a routine with one argument.
// Such a call is harmless, it only disables the feature.
static const R_CMethodDef CEntries[] = {
  { "R_unload_winch", (DL_FUNC)(void (*)(void))R_unload_winch, 1, NULL },

  { NULL, NULL, 0, NULL }
};

SEXP init_backtrace(const char* argv0, int force);

export void R_init_winch(DllInfo* dll) {
  R_registerRoutines(dll, CEntries, CallEntries, NULL, NULL);
  R_useDynamicSymbols(dll, FALSE);
  R_forceSymbols(dll, TRUE);
}

SEXP winch_init_library(SEXP argv0, SEXP force) {
  const char* c_argv0 = CHAR(STRING_ELT(argv0, 0));
  int c_force = INTEGER(force)[0];
  return init_backtrace(c_argv0, c_force);
}
