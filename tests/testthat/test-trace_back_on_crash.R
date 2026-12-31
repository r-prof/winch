test_that("winch_trace_back_on_crash() returns the previous state invisibly", {
  skip_if_no_trace_back_on_crash()

  old <- winch_trace_back_on_crash(FALSE)
  on.exit(winch_trace_back_on_crash(old))

  expect_invisible(out <- winch_trace_back_on_crash())
  expect_false(out)
  expect_true(winch_trace_back_on_crash(TRUE))
  expect_true(winch_trace_back_on_crash(FALSE))
  expect_false(winch_trace_back_on_crash(FALSE))
})

test_that("winch_trace_back_on_crash() checks its argument", {
  expect_error(winch_trace_back_on_crash(NA), "is.na")
  expect_error(winch_trace_back_on_crash("yes"), "is.logical")
  expect_error(winch_trace_back_on_crash(c(TRUE, FALSE)), "length")
})

test_that("winch_trace_back_on_crash() fails where it is not available", {
  skip_if(trace_back_on_crash_available())

  expect_error(winch_trace_back_on_crash(), "not available")
  expect_false(winch_trace_back_on_crash(FALSE))
})

test_that("a crash prints a native stack trace, followed by R's own report", {
  skip_if_no_trace_back_on_crash()

  # Enabled twice, printed once
  out <- run_crash(c(
    "winch_trace_back_on_crash()",
    "winch_trace_back_on_crash()",
    raise_signal(11)
  ))

  expect_crash_status(out, 11)
  header <- grep("*** winch: caught signal 11 (SIGSEGV)", out$stderr, fixed = TRUE)
  expect_length(header, 1)
  frames <- grep("^ *#[0-9]+ 0x[0-9a-f]+", out$stderr)
  expect_gt(length(frames), 1)
  expect_match(out$stderr[frames], "winch[.]so[+]0x[0-9a-f]+[)]$", all = FALSE)
  report <- grep("*** caught segfault ***", out$stderr, fixed = TRUE)
  expect_length(report, 1)

  expect_true(header < min(frames))
  expect_true(max(frames) < report)
})

test_that("a signal that R does not handle prints a native stack trace", {
  skip_if_no_trace_back_on_crash()

  out <- run_crash(c("winch_trace_back_on_crash()", raise_signal(6)))

  expect_crash_status(out, 6)
  expect_match(out$stderr, "winch: caught signal 6 (SIGABRT)", fixed = TRUE, all = FALSE)
  expect_match(out$stderr, "^ *#[0-9]+ 0x[0-9a-f]+", all = FALSE)
})

test_that("a signal that is sent by a process is not mistaken for a fault", {
  skip_if_no_trace_back_on_crash()

  # Unlike SIGSEGV, R does not handle it, and unlike SIGABRT, a fault can raise it
  out <- run_crash(c("winch_trace_back_on_crash()", raise_signal(8)))

  expect_crash_status(out, 8)
  expect_match(out$stderr, "winch: caught signal 8 (SIGFPE)", fixed = TRUE, all = FALSE)
})

test_that("a crash prints nothing extra by default or after disabling", {
  skip_if_no_trace_back_on_crash()

  default <- run_crash(raise_signal(11))
  expect_r_report_only(default)

  disabled <- run_crash(c(
    "winch_trace_back_on_crash()",
    "winch_trace_back_on_crash()",
    "winch_trace_back_on_crash(FALSE)",
    raise_signal(11)
  ))
  expect_r_report_only(disabled)
  expect_equal(disabled$status, default$status)
})

test_that("a crash prints nothing extra after unloading", {
  skip_if_no_trace_back_on_crash()

  default <- run_crash(raise_signal_without_winch(11))
  expect_r_report_only(default)

  unload_library <- "dyn.unload(getLoadedDLLs()[['winch']][['path']])"
  unload_namespace <- "unloadNamespace('winch')"
  # Unloading the namespace must not call into a library that is already gone
  scenarios <- list(
    unload_library,
    unload_namespace,
    c(unload_library, unload_namespace)
  )

  for (unload in scenarios) {
    out <- run_crash(c("winch_trace_back_on_crash()", unload, raise_signal_without_winch(11)))
    expect_r_report_only(out)
    expect_equal(out$status, default$status)
    # R turns an error in .onUnload() into a warning
    expect_no_match(out$stderr, "onUnload failed", fixed = TRUE)
  }
})

test_that("the environment variable enables the stack trace", {
  skip_if_no_trace_back_on_crash()

  out <- run_crash(raise_signal(11), env = "WINCH_TRACE_BACK_ON_CRASH=true")
  expect_crash_status(out, 11)
  expect_match(out$stderr, "winch: caught signal 11 (SIGSEGV)", fixed = TRUE, all = FALSE)

  out <- run_crash(raise_signal(11), env = "WINCH_TRACE_BACK_ON_CRASH=false")
  expect_no_match(out$stderr, "winch: caught", fixed = TRUE)
  expect_match(out$stderr, "*** caught segfault ***", fixed = TRUE, all = FALSE)
})
