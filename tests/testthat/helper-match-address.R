# The matching as implemented before match_address() was introduced,
# kept as a reference for tests.
# String comparison depends on the collation, which is fixed here
# so that strings of the same width and case compare like numbers.
match_address_reference <- function(ip, from, to) {
  old_collate <- Sys.getlocale("LC_COLLATE")
  on.exit(Sys.setlocale("LC_COLLATE", old_collate))
  Sys.setlocale("LC_COLLATE", "C")

  gte <- outer(ip, from, `>=`)
  lt <- outer(ip, to, `<`)
  apply(gte & lt, 1, function(x) which(x)[1])
}

# Random addresses that are spread over the entire 64-bit range,
# and cluster so that ties with the ends of intervals are frequent.
random_address <- function(n) {
  high <- c(
    "00000000",
    "00000001",
    "00005594",
    "00007fff",
    "001fffff",
    "00200000",
    "7fffffff",
    "80000000",
    "ffffffff"
  )
  high <- sample(high, n, replace = TRUE)
  low <- sprintf("%08x", sample.int(12L, n, replace = TRUE) * 0x1000)
  paste0(high, low)
}

# Sets the seed of the random number generator until the calling frame exits.
local_seed <- function(seed, frame = parent.frame()) {
  old_seed <- get0(".Random.seed", globalenv(), inherits = FALSE)
  set.seed(seed)
  do.call(
    on.exit,
    list(
      substitute(
        if (is.null(old_seed)) {
          rm(".Random.seed", envir = globalenv())
        } else {
          assign(".Random.seed", old_seed, envir = globalenv())
        }
      ),
      add = TRUE
    ),
    envir = frame
  )
}
