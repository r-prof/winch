skip_if_no_trace_back_on_crash <- function() {
  skip_on_cran()
  skip_on_os("windows")
  skip_if_not(winch_available())
}

# Runs code that crashes in a new process, never in the test process.
# The process uses the same copy of winch as the tests, installed or from load_all().
# Returns the exit status and the lines written to the standard error.
run_crash <- function(code, env = "WINCH_TRACE_BACK_ON_CRASH=") {
  ns <- asNamespace("winch")
  path <- getNamespaceInfo(ns, "path")
  if (exists(".__DEVTOOLS__", envir = ns, inherits = FALSE)) {
    # Compiled by the load_all() in the test process
    load <- bquote(pkgload::load_all(.(path), compile = FALSE, helpers = FALSE, quiet = TRUE))
  } else {
    load <- bquote(library(winch, lib.loc = .(dirname(path))))
  }

  dir <- tempfile("winch-crash-")
  dir.create(dir)
  on.exit(unlink(dir, recursive = TRUE))
  script <- file.path(dir, "script.R")
  err <- file.path(dir, "stderr.txt")
  writeLines(c(deparse(load), code), script)

  # The shell only turns off core dumps
  cmd <- paste(
    "ulimit -c 0; exec",
    shQuote(file.path(R.home("bin"), "Rscript")),
    "--vanilla",
    shQuote(script)
  )
  status <- system2(
    "/bin/sh",
    c("-c", shQuote(cmd)),
    stdout = FALSE,
    stderr = err,
    # R_TESTS is set by R CMD check and points to a file that the new process doesn't find
    env = c("R_TESTS=", paste0("R_LIBS=", shQuote(paste(.libPaths(), collapse = ":"))), env),
    timeout = 120
  )

  list(status = status, stderr = readLines(err, warn = FALSE))
}

# The call to Sys.sleep() is only reached if the signal is not delivered immediately
raise_signal <- function(signal) {
  sprintf("winch_call(function() { tools::pskill(Sys.getpid(), %dL); Sys.sleep(60) })", signal)
}
