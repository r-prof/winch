#define R_NO_REMAP
#include <R.h>
#include <Rinternals.h>

SEXP winch_stop(SEXP message) {
  Rf_error("winch_stop(): %s", CHAR(STRING_ELT(message, 0)));
}

void winch_crash_recover(void);

// For embedded libbacktrace
void R_abort() {
  // Does not return if called from our signal handler
  winch_crash_recover();
  Rf_error("abort() called from C code");
}
