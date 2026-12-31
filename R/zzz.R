default_method <- NULL

.onLoad <- function(libname, pkgname) {
  # Update the default method
  ns <- asNamespace("winch")
  ns[["default_method"]] <- .Call(winch_c_trace_back_default_method)

  # The package must remain loadable where this is not available or fails
  tryCatch(
    if (trace_back_on_crash_requested() && trace_back_on_crash_available()) {
      winch_trace_back_on_crash()
    },
    error = function(e) NULL
  )
}

.onUnload <- function(libpath) {
  # The signal handlers must not outlive the library.
  # If it has been unloaded already, its unload routine has taken care of this.
  if ("winch" %in% names(getLoadedDLLs())) {
    winch_trace_back_on_crash(FALSE)
  }
}
