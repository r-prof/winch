#' Print a native stack trace on crash
#'
#' @description
#' `r lifecycle::badge("experimental")`
#'
#' When enabled, a native stack trace is printed to the standard error
#' if the process receives a fatal signal, for example after a segmentation fault.
#' This helps with crashes that are difficult to reproduce, such as those on CI/CD.
#' Nothing changes unless this function is called or the environment variable is set.
#'
#' @details
#' The trace is printed for the signals `SIGSEGV`, `SIGBUS`, `SIGILL`, `SIGFPE`,
#' and `SIGABRT`, and on macOS with Apple silicon also for `SIGTRAP`.
#' Afterwards, the signal is passed on to the handler that was active before.
#' R's own report (`*** caught segfault ***`) still appears,
#' and the process ends as it would have ended otherwise.
#' Signals that are ignored when this function is called remain ignored.
#' If the cause of a fault disappears while the trace is printed,
#' the process can continue if no handler was active before.
#'
#' A process prints at most three traces.
#' It can survive a signal if the handler that was active before repairs the cause,
#' as some language runtimes do as part of their normal operation.
#' After the third trace, signals are only passed on.
#' If such a runtime is loaded before this function is called,
#' it can use up the three traces before a real crash.
#' Calling this function again allows three more traces,
#' and a forked process has its own three traces.
#'
#' Each line shows the address, the function, the source location,
#' and the shared library with the offset, as far as they are known.
#' The offset can be passed to `addr2line -e <library>` on Linux,
#' or to `atos -o <library> -offset` on macOS.
#' Names of C++ functions are mangled, use `c++filt` to decode them.
#'
#' This feature is available on Linux and macOS if [winch_available()] is `TRUE`,
#' but not on Windows.
#' It is disabled when the winch package is unloaded.
#' Do not unload the package if other code has installed a signal handler
#' after this function was called:
#' that handler may still call the one in winch, which no longer exists.
#'
#' @section Environment variable:
#' If the environment variable `WINCH_TRACE_BACK_ON_CRASH` is set to `true` or `1`,
#' the feature is enabled when the winch package is loaded, if it is available.
#' To cover a script without changing it, load the package via `R_DEFAULT_PACKAGES`:
#'
#' ```sh
#' export WINCH_TRACE_BACK_ON_CRASH=true
#' export R_DEFAULT_PACKAGES=datasets,utils,grDevices,graphics,stats,methods,winch
#' Rscript script.R
#' ```
#'
#' @param enable `TRUE` to enable, `FALSE` to disable
#'   and to restore the signal handlers that were active before.
#'
#' @return The previous state, a scalar logical, invisibly.
#'   Enabling the feature is an error if it is not available,
#'   disabling it always succeeds.
#'
#' @seealso [winch_trace_back()] to obtain a stack trace without a crash.
#'
#' @export
#' @examplesIf winch_available() && .Platform$OS.type != "windows"
#' old <- winch_trace_back_on_crash()
#'
#' # Code that might crash goes here
#'
#' winch_trace_back_on_crash(old)
winch_trace_back_on_crash <- function(enable = TRUE) {
  stopifnot(is.logical(enable), length(enable) == 1, !is.na(enable))

  if (enable && !trace_back_on_crash_available()) {
    stop("Native stack traces on crash are not available on this platform.", call. = FALSE)
  }

  invisible(.Call(winch_c_trace_back_on_crash, enable))
}

trace_back_on_crash_available <- function() {
  winch_available() && .Call(winch_c_trace_back_on_crash_available)
}

trace_back_on_crash_requested <- function() {
  tolower(Sys.getenv("WINCH_TRACE_BACK_ON_CRASH")) %in% c("true", "1")
}
