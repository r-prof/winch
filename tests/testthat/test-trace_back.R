test_that("data structure", {
  skip_if_not(winch_available())

  out <- winch_trace_back()
  expect_s3_class(out, "data.frame")
  expect_identical(names(out), c("func", "ip", "pathname", "is_libr"))
})

test_that("pathname agrees with the reference implementation", {
  skip_if_not(winch_available())

  out <- winch_call(function() winch_trace_back())
  map <- procmaps::procmap_get(as_tibble = FALSE)

  expect_gt(nrow(out), 0)
  expect_identical(
    out$pathname,
    map$pathname[match_address_reference(out$ip, map$from, map$to)]
  )
  expect_true(any(out$is_libr))
})

test_that("function names are correct after a library is replaced by another", {
  skip_on_cran()
  skip_if_not(winch_available())
  # Runs with libunwind on Linux, which may keep names between calls,
  # and on other systems that are not listed here, such as the BSDs.
  # Names are never kept between calls on the systems listed here.
  # libbacktrace does not see libraries that are loaded after its first use.
  skip_on_os(c("windows", "mac", "solaris"))
  skip_if_not(default_method == 1L)

  dir <- tempfile("winch")
  dir.create(dir)
  on.exit(unlink(dir, recursive = TRUE))

  # The second library is usually loaded at the address of the first.
  path_a <- build_caller_library("winch_test_a", dir)
  path_b <- build_caller_library("winch_test_b", dir)

  # Found by path, because the name is what may be wrong.
  caller_ip <- function(trace, path) {
    trace$ip[basename(trace$pathname) == basename(path)]
  }

  same_ip <- logical()
  for (i in 1:2) {
    trace_a <- trace_from_library(path_a, "winch_test_a")
    expect_true("winch_test_a" %in% trace_a$func)
    expect_false("winch_test_b" %in% trace_a$func)

    trace_b <- trace_from_library(path_b, "winch_test_b")
    expect_true("winch_test_b" %in% trace_b$func)
    expect_false("winch_test_a" %in% trace_b$func)

    ip_a <- caller_ip(trace_a, path_a)
    ip_b <- caller_ip(trace_b, path_b)
    expect_length(ip_a, 1)
    expect_length(ip_b, 1)
    same_ip[[i]] <- identical(ip_a, ip_b)
  }

  # An outdated name can only be found for an address that is used again.
  if (!any(same_ip)) {
    skip("The two libraries were not loaded at the same address")
  }
})

test_that("match_address() treats intervals as half-open", {
  from <- c("0000000000001000", "0000000000003000")
  to <- c("0000000000002000", "0000000000004000")
  ip <- c(
    "0000000000000fff",
    "0000000000001000",
    "0000000000001fff",
    "0000000000002000",
    "0000000000002fff",
    "0000000000003000",
    "0000000000003fff",
    "0000000000004000"
  )

  expect_identical(
    match_address(ip, from, to),
    c(NA, 1L, 1L, NA, NA, 2L, 2L, NA)
  )
})

test_that("match_address() is exact for addresses above 2^53", {
  # As doubles, 2^53 and 2^53 + 1 are the same number,
  # and so are all addresses used here that start with "ff".
  expect_identical(
    match_address(
      c("0020000000000000", "0020000000000001", "0020000000000002"),
      "0020000000000001",
      "0020000000000002"
    ),
    c(NA, 1L, NA)
  )

  expect_identical(
    match_address(
      c(
        "fffffffffffffeff",
        "ffffffffffffff00",
        "ffffffffffffff01",
        "ffffffffffffff02",
        "ffffffffffffffff"
      ),
      c("ffffffffffffff00", "ffffffffffffff02"),
      c("ffffffffffffff02", "ffffffffffffffff")
    ),
    c(NA, 1L, 1L, 2L, NA)
  )

  # The vsyscall mapping on Linux, next to user-space mappings
  from <- c("00005594d4a73000", "00007fff3404d000", "ffffffffff600000")
  to <- c("00005594d4a74000", "00007fff34070000", "ffffffffff601000")
  ip <- c(
    "ffffffffff5fffff",
    "ffffffffff600000",
    "ffffffffff600fff",
    "ffffffffff601000",
    "00007fff3406ffff",
    "00005594d4a73abc"
  )
  expect_identical(match_address(ip, from, to), c(NA, 3L, 3L, NA, 2L, 1L))
})

test_that("match_address() returns the first of overlapping intervals", {
  from <- c("30", "10", "00", "18", "10")
  to <- c("40", "20", "ff", "1c", "20")

  expect_identical(
    match_address(c("00", "10", "19", "1f", "20", "35", "40", "ff"), from, to),
    c(3L, 2L, 2L, 2L, 3L, 1L, 3L, NA)
  )
  expect_identical(
    match_address(c("00", "10", "19", "1f", "20", "35", "40", "ff"), rev(from), rev(to)),
    c(3L, 1L, 1L, 1L, 3L, 3L, 3L, NA)
  )
})

test_that("match_address() does not require sorted intervals or addresses", {
  from <- c("5000", "1000", "3000")
  to <- c("6000", "2000", "4000")

  expect_identical(
    match_address(c("3fff", "0500", "5000", "1800", "3fff", "2800"), from, to),
    c(3L, NA, 1L, 2L, 3L, NA)
  )
})

test_that("match_address() ignores empty and reversed intervals", {
  expect_identical(
    match_address(
      c("0fff", "1000", "1001", "1800", "2000"),
      c("1000", "2000", "1800"),
      c("1000", "1000", "1801")
    ),
    c(NA, NA, NA, 3L, NA)
  )
})

test_that("match_address() handles missing values", {
  expect_identical(
    match_address(c(NA, "15", NA, "25"), c("10", "20"), c("20", "30")),
    c(NA, 1L, NA, 2L)
  )
  expect_identical(
    match_address(
      c("15", "25", "35"),
      c(NA, "10", "20", "30"),
      c("40", "20", NA, "40")
    ),
    c(2L, NA, 4L)
  )
  expect_identical(
    match_address(c(NA_character_, NA_character_), "10", "20"),
    c(NA_integer_, NA_integer_)
  )
  expect_identical(
    match_address(c("15", NA), NA_character_, NA_character_),
    c(NA_integer_, NA_integer_)
  )
})

test_that("match_address() handles empty inputs", {
  expect_identical(
    match_address(character(), character(), character()),
    integer()
  )
  expect_identical(match_address(character(), "10", "20"), integer())
  expect_identical(
    match_address(c("10", "20"), character(), character()),
    c(NA_integer_, NA_integer_)
  )
  expect_error(match_address("10", c("10", "20"), "20"))
})

test_that("match_address() compares by value for differing width, case and prefix", {
  # As strings, "ff" sorts after "0100", and "A" sorts before "a"
  expect_identical(
    match_address(
      c("ff", "0100", "1FF", "0x200", "00000000000000000001aB", "0X7f"),
      c("0x0100", "1Ab", "00"),
      c("200", "0x1aC", "80")
    ),
    c(NA, 1L, 1L, NA, 1L, 3L)
  )

  # 32-bit addresses, padded to 16 digits by the native code or not
  expect_identical(
    match_address(
      c("0000000000401000", "7ffe0000", "00000000ffffffff", "0000000100000000"),
      c("00400000", "000000007ffe0000", "fffff000"),
      c("00500000", "000000007ffe1000", "0000000100000000")
    ),
    c(1L, 2L, 3L, NA)
  )
})

test_that("match_address() does not match strings that are not addresses", {
  expect_identical(
    match_address(
      c("", "zz", "0x", "1g", "15", "-1"),
      c("10", "", "xyz"),
      c("20", "ff", "ff")
    ),
    c(NA, NA, NA, NA, 1L, NA)
  )
})

test_that("match_address() agrees with the reference implementation on random input", {
  local_seed(20261207)

  for (i in seq_len(500)) {
    n_ip <- sample.int(20L, 1) - 1L
    n_map <- sample.int(20L, 1) - 1L

    ip <- random_address(n_ip)
    from <- random_address(n_map)
    to <- random_address(n_map)

    # Sorted and disjoint like a real memory map, proper but possibly
    # overlapping intervals, and arbitrary ends
    kind <- i %% 3L
    if (kind == 0L) {
      ends <- sort(c(from, to), method = "radix")
      from <- ends[seq_len(n_map) * 2L - 1L]
      to <- ends[seq_len(n_map) * 2L]
    } else if (kind == 1L) {
      ends <- cbind(from, to)
      from <- pmin(ends[, 1], ends[, 2])
      to <- pmax(ends[, 1], ends[, 2])
    }

    if (i %% 5L == 0L) {
      ip[sample.int(n_ip, min(n_ip, 2L))] <- NA
      from[sample.int(n_map, min(n_map, 1L))] <- NA
      to[sample.int(n_map, min(n_map, 1L))] <- NA
    }

    expect_identical(
      match_address(!!ip, !!from, !!to),
      match_address_reference(ip, from, to)
    )
  }
})

test_that("match_address() agrees with numeric comparison on random formats", {
  local_seed(20261208)

  format_address <- function(x) {
    out <- sprintf("%x", x)
    n <- length(x)
    pad <- sample(c(0L, 0L, 3L, 16L), n, replace = TRUE)
    out <- paste0(strrep("0", pad), out)
    upper <- sample(c(TRUE, FALSE), n, replace = TRUE)
    out[upper] <- toupper(out[upper])
    prefix <- sample(c("", "", "0x", "0X"), n, replace = TRUE)
    paste0(prefix, out)
  }

  for (i in seq_len(300)) {
    n_ip <- sample.int(20L, 1) - 1L
    n_map <- sample.int(20L, 1) - 1L

    ip <- sample.int(300L, n_ip, replace = TRUE)
    from <- sample.int(300L, n_map, replace = TRUE)
    to <- from + sample.int(100L, n_map, replace = TRUE) - 10L

    inside <- outer(ip, from, `>=`) & outer(ip, to, `<`)
    expected <- apply(inside, 1, function(x) which(x)[1])

    expect_identical(
      match_address(
        !!format_address(ip),
        !!format_address(from),
        !!format_address(pmax(to, 0L))
      ),
      expected
    )
  }
})
