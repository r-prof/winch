#' Native stack trace
#'
#' This function returns the native stack trace as a data frame.
#' Each native stack frame corresponds to one row in the returned data frame.
#' Deep function calls come first, the last row corresponds to the running process's entry point.
#'
#' On Windows, call [winch_init_library()] to return function names for a specific package.
#'
#' @return A data frame with the columns:
#'
#' - `func`: function name
#' - `ip`: instruction pointer
#' - `pathname`: path to shared library
#' - `is_libr`: a logical, `TRUE` if this entry is from R's shared library,
#'   determined via [procmaps::path_is_libr()] on the `pathname` component
#'
#' @seealso [sys.calls()] for the R equivalent.
#'
#' @export
#' @examplesIf winch_available()
#' winch_trace_back()
#'
#' foo <- function() {
#'   winch_call(bar)
#' }
#'
#' bar <- function() {
#'   winch_trace_back()
#' }
#'
#' foo()
winch_trace_back <- function() {
  winch_init_library()

  native_trace <- .Call(winch_c_trace_back, default_method)

  ip <- native_trace[[2]]

  map <- procmaps::procmap_get(as_tibble = FALSE)

  inside <- match_address(ip, map$from, map$to)

  native_trace[[3]] <- map$pathname[inside]
  native_trace[[4]] <- procmaps::path_is_libr(native_trace[[3]])

  attr(native_trace, "row.names") <- .set_row_names(length(native_trace[[1]]))
  names(native_trace) <- c("func", "ip", "pathname", "is_libr")
  class(native_trace) <- "data.frame"

  native_trace
}

# Returns, for each address in `ip`, the index of the first interval
# `[from, to)` that contains it, or `NA` if there is none.
# All arguments are character vectors of hexadecimal addresses.
#
# Addresses are never converted to numbers:
# a double represents integers exactly only up to 2^53,
# and 64-bit addresses exceed that.
# Instead, all addresses are replaced by their rank among all addresses.
# The rank is an integer that orders exactly like the address,
# so the intervals can be located with findInterval().
match_address <- function(ip, from, to) {
  stopifnot(length(from) == length(to))

  n_ip <- length(ip)
  n_map <- length(from)

  key <- address_key(c(ip, from, to))
  # The radix method sorts bytewise, independent of the locale.
  # For keys of the same width that consist only of 0-9 and a-f,
  # this is the numeric order.
  key_unique <- unique(key)
  key_sorted <- key_unique[order(key_unique, na.last = NA, method = "radix")]
  rank <- match(key, key_sorted)

  ip_rank <- rank[seq_len(n_ip)]
  from_rank <- rank[n_ip + seq_len(n_map)]
  to_rank <- rank[n_ip + n_map + seq_len(n_map)]

  # Each interval contains a contiguous range of the sorted distinct addresses,
  # from the first one that is not below `from` to the last one below `to`.
  ip_unique <- sort(unique(ip_rank))
  first <- findInterval(from_rank, ip_unique, left.open = TRUE) + 1L
  last <- findInterval(to_rank, ip_unique, left.open = TRUE)
  len <- last - first + 1L

  # Intervals with a missing end or without an address drop out here.
  # The remaining intervals are assigned in reverse order:
  # for duplicate indexes the last assignment wins,
  # so each address ends up with the first interval that contains it,
  # also for unsorted or overlapping intervals.
  hit <- rev(which(len > 0L))
  len <- len[hit]
  inside_unique <- rep(NA_integer_, length(ip_unique))
  inside_unique[sequence(len) + rep(first[hit] - 1L, len)] <- rep(hit, len)

  inside_unique[match(ip_rank, ip_unique)]
}

# Brings hexadecimal addresses into a form in which
# bytewise string order and numeric order agree:
# lower case, no "0x" prefix, left-padded with zeros to a common width.
# Strings that are not hexadecimal numbers become `NA`.
address_key <- function(x) {
  # Addresses from the native code are lower case without a prefix,
  # the costly normalization is only run on strings that need it.
  other <- grepl("[^0-9a-f]", x, perl = TRUE)
  if (any(other)) {
    fix <- sub("^0x", "", tolower(x[other]))
    fix[grepl("[^0-9a-f]", fix, perl = TRUE)] <- NA_character_
    x[other] <- fix
  }

  x[!nzchar(x)] <- NA_character_
  width <- nchar(x, type = "bytes")
  width[is.na(x)] <- NA_integer_
  if (all(is.na(width))) {
    return(x)
  }

  pad <- max(width, na.rm = TRUE) - width
  if (any(pad > 0L, na.rm = TRUE)) {
    x <- paste0(strrep("0", pad), x)
    x[is.na(width)] <- NA_character_
  }

  x
}
