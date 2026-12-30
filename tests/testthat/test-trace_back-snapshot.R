# The Windows snapshot shows `<other>` for every frame, because no frame gets its function name there at present.
# It pins this behavior, so that a fix of https://github.com/r-prof/winch/issues/173 shows up as a snapshot change.
test_that("winch_trace_back() sees calls from R to C and back", {
  skip_on_cran()
  skip_if_not(winch_available())
  skip_if_trace_variant_not_recorded()

  outer <- function() winch_call(inner)
  inner <- function() winch_call(leaf)
  leaf <- function() winch_trace_back()

  # On Windows, the first trace in a session comes with a message that contains a path.
  trace <- suppressMessages(outer())

  expect_snapshot(normalize_trace(trace), variant = trace_variant())
})
