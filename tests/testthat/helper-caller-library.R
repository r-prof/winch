# Builds a shared library with a function `name` that calls an R function,
# and returns the path to the library.
# Libraries built with names of the same length have the same layout.
build_caller_library <- function(name, dir) {
  code <- c(
    "#define R_NO_REMAP",
    "#include <Rinternals.h>",
    paste0("SEXP ", name, "(SEXP call, SEXP env) {"),
    "  SEXP out = PROTECT(Rf_eval(call, env));",
    "  UNPROTECT(1);",
    "  return out;",
    "}"
  )
  source <- file.path(dir, paste0(name, ".c"))
  library <- file.path(dir, paste0(name, .Platform$dynlib.ext))
  writeLines(code, source)

  status <- system2(
    file.path(R.home("bin"), "R"),
    c("CMD", "SHLIB", "-o", shQuote(library), shQuote(source)),
    stdout = FALSE,
    stderr = FALSE
  )
  if (status != 0 || !file.exists(library)) {
    skip("Can't compile a shared library")
  }
  library
}

# Loads the library, returns the native trace seen from R code called by it,
# and unloads the library.
trace_from_library <- function(path, name) {
  dll <- dyn.load(path)
  on.exit(dyn.unload(path))
  address <- getNativeSymbolInfo(name, dll)$address
  .Call(address, quote(winch_trace_back()), environment())
}
