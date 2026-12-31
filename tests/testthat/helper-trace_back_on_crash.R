skip_if_no_trace_back_on_crash <- function() {
  skip_on_cran()
  skip_if_not(trace_back_on_crash_available())
}

# Runs code that crashes in a new process, never in the test process.
# The process uses the same copy of winch as the tests, installed or from load_all().
# Returns the exit status and the lines written to the standard error.
run_crash <- function(code, env = "WINCH_TRACE_BACK_ON_CRASH=") {
  ns <- asNamespace("winch")
  path <- getNamespaceInfo(ns, "path")
  if (exists(".__DEVTOOLS__", envir = ns, inherits = FALSE)) {
    # Compiled by the load_all() in the test process
    # A string, because R CMD check looks for undeclared packages in the code
    load <- sprintf(
      "pkgload::load_all(%s, compile = FALSE, helpers = FALSE, quiet = TRUE)",
      deparse(path)
    )
  } else {
    load <- sprintf("library(winch, lib.loc = %s)", deparse(dirname(path)))
  }

  dir <- tempfile("winch-crash-")
  dir.create(dir)
  on.exit(unlink(dir, recursive = TRUE))
  script <- file.path(dir, "script.R")
  err <- file.path(dir, "stderr.txt")
  writeLines(c(load, code), script)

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
  sprintf("winch_call(function() { %s })", raise_signal_without_winch(signal))
}

raise_signal_without_winch <- function(signal) {
  sprintf("tools::pskill(Sys.getpid(), %dL); Sys.sleep(60)", signal)
}

# The process must end in the same way as without the feature
expect_crash_status <- function(out, signal) {
  reference <- run_crash(raise_signal(signal))
  expect_no_match(reference$stderr, "winch: caught", fixed = TRUE)
  expect_true(reference$status != 0)
  expect_equal(out$status, reference$status)
}

expect_r_report_only <- function(out) {
  expect_true(out$status != 0)
  expect_match(out$stderr, "*** caught segfault ***", fixed = TRUE, all = FALSE)
  expect_no_match(out$stderr, "winch: caught", fixed = TRUE)
}
