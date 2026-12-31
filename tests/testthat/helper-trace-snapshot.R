# Reduces a native trace to the part that is the same
# for all machines, compilers and R versions of one operating system.
#
# The result has one row for each change of the shared library,
# from the R code called by the deepest winch_call() to the outermost winch_call().
normalize_trace <- function(trace) {
  # The path depends on the installation, and pkgload uses a temporary directory.
  # R is a shared library or the executable, depending on how it was configured.
  library <- sub("[.](so|dylib|dll)$", "", basename(trace$pathname))
  library[trace$is_libr] <- "R"
  library[is.na(library)] <- "<unknown>"

  # Compilers append suffixes to the names of functions that they clone or split.
  func <- sub("[.](constprop|isra|part|cold|lto_priv|llvm|localalias)[.].*$|[.](cold|localalias)$", "", trace$func)
  # A static function, inlined or not, depending on the optimization level.
  func[func %in% "do_winch_call"] <- "winch_call"
  # Only these two are functions that every compiler must keep.
  # Everything else is internal to R, an address if there is no name,
  # or, on Windows, a wrong name:
  # libbacktrace assigns the last symbol of our library
  # to all addresses that are larger than the address of that symbol.
  known <- (library == "R" & func %in% "Rf_eval") |
    (library == "winch" & func %in% "winch_call")
  func[!known] <- "<other>"

  # The frames of the tracer itself come first, if at all:
  # libunwind omits them, libbacktrace may report them, depending on the optimization level.
  # Identified by their position, because they may not have a name.
  tracer <- cumsum(library != "winch") == 0

  # The callers of the outermost winch_call() belong to testthat and to R's main loop.
  outermost <- max(which(library == "winch" & !tracer), 0)
  if (outermost == 0) {
    stop("The trace does not contain winch_call().")
  }
  keep <- !tracer & seq_along(library) <= outermost
  func <- func[keep]
  library <- library[keep]

  # The number and the names of the frames in R's evaluator depend on the version of R,
  # on inlining, and on whether the calling R function is byte-compiled.
  # Of adjacent frames in the same library, keep the outermost:
  # for R, this is the function that was called from C.
  last <- c(library[-1] != library[-length(library)], TRUE)
  data.frame(func = func[last], library = library[last])
}

# The operating system decides which unwinder is used and which symbols it can find.
# The architecture and the unwinder do not matter after normalization.
trace_variant <- function() {
  tolower(Sys.info()[["sysname"]])
}

# Skips on platforms for which no snapshot has been recorded, unless asked to record one,
# see .github/workflows/snapshots.yaml.
# The platforms are listed here instead of looking for the file,
# so that a deleted or renamed snapshot is a failure on CI and not a skipped test.
skip_if_trace_variant_not_recorded <- function() {
  recorded <- c("darwin", "linux", "windows")
  if (!(trace_variant() %in% recorded) && Sys.getenv("WINCH_RECORD_SNAPSHOTS") != "true") {
    skip(paste0("No trace snapshot recorded for ", trace_variant()))
  }
}
