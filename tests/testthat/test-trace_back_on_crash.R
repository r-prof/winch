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

  expect_true(out$status != 0)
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

  expect_true(out$status != 0)
  expect_match(out$stderr, "winch: caught signal 6 (SIGABRT)", fixed = TRUE, all = FALSE)
  expect_match(out$stderr, "^ *#[0-9]+ 0x[0-9a-f]+", all = FALSE)
})

test_that("a crash prints nothing extra by default or after disabling", {
  skip_if_no_trace_back_on_crash()

  expect_r_report_only <- function(out) {
    expect_true(out$status != 0)
    expect_match(out$stderr, "*** caught segfault ***", fixed = TRUE, all = FALSE)
    expect_no_match(out$stderr, "winch: caught", fixed = TRUE)
  }

  expect_r_report_only(run_crash(raise_signal(11)))
  expect_r_report_only(run_crash(c(
    "winch_trace_back_on_crash()",
    "winch_trace_back_on_crash()",
    "winch_trace_back_on_crash(FALSE)",
    raise_signal(11)
  )))
})

test_that("the environment variable enables the stack trace", {
  skip_if_no_trace_back_on_crash()

  out <- run_crash(raise_signal(11), env = "WINCH_TRACE_BACK_ON_CRASH=true")
  expect_match(out$stderr, "winch: caught signal 11 (SIGSEGV)", fixed = TRUE, all = FALSE)

  out <- run_crash(raise_signal(11), env = "WINCH_TRACE_BACK_ON_CRASH=false")
  expect_no_match(out$stderr, "winch: caught", fixed = TRUE)
  expect_match(out$stderr, "*** caught segfault ***", fixed = TRUE, all = FALSE)
})
