test_that("winch_trace_back() sees calls from R to C and back", {
  skip_on_cran()
  skip_if_not(winch_available())
  skip_if_no_trace_snapshot("trace_back-snapshot")

  outer <- function() winch_call(inner)
  inner <- function() winch_call(leaf)
  leaf <- function() winch_trace_back()

  # On Windows, the first trace in a session comes with a message that contains a path.
  trace <- suppressMessages(outer())

  expect_snapshot(normalize_trace(trace), variant = trace_variant())
})
