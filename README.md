
<!-- README.md and index.md are generated from README.Rmd.
     Edit that file and render it the usual way: rmarkdown::render(), devtools::build_readme(), or the Knit button.
     The cynkratemplate package must be installed; it supplies the output format. -->

# winch

<!-- badges: start -->

[![Lifecycle: experimental](https://img.shields.io/badge/lifecycle-experimental-orange.svg)](https://lifecycle.r-lib.org/articles/stages.html)
[![R build status](https://github.com/r-prof/winch/workflows/rcc/badge.svg)](https://github.com/r-prof/winch/actions)
[![CRAN status](https://www.r-pkg.org/badges/version/winch)](https://CRAN.R-project.org/package=winch)
<!-- badges: end -->

Winch provides stack traces for call chains that cross between R and C function calls.
This is a useful tool for developers of R packages where a substantial portion of the code is C or C++.

## Goals and non-goals

winch aims to:

- Obtain the native stack trace of the running process and return it as a plain data frame, one row per native frame.
- Splice those native frames into R's own backtrace,
  so that a call chain that crosses from R into C and back reads as a single trace.
- Work on the platforms R packages are developed on: Linux, macOS, and Windows on x64.
- Install without a system unwinder: libbacktrace is bundled, libunwind is used only where `./configure` finds it.
- Stay a light dependency for packages that want native traces: only lifecycle and procmaps are imported.

It is explicitly not trying to:

- Act as a profiler.
  winch takes one trace at the point where it is called, it does not sample the stack over time.
- Match native and R frames exactly.
  The correspondence is a heuristic that scans the R sources along the call chain for [`.Call()`](https://rdrr.io/r/base/CallExternal.html) and [`.External()`](https://rdrr.io/r/base/CallExternal.html).
- Report file and line information.
  A native frame carries a function name, an instruction pointer, and the path of the shared library it came from.
- Read the process memory map itself.
  Mapping instruction pointers back to shared libraries is procmaps' job, and winch calls into it.
- Collect symbols for more than one shared library at a time on Windows,
  where the library is chosen with [`winch_init_library()`](https://r-prof.github.io/winch/reference/winch_init_library.html).

## Installation

Install the released version of winch from [CRAN](https://cran.r-project.org/) with:

``` r
install.packages("winch")
```

Install the development version from GitHub with:

``` r
# install.packages("pak")
pak::pak("r-prof/winch")
```

## Example

Below is an example where an R function calls into C which calls back into R.
Note the second-to-last entry in the trace:

``` r
library(winch)

foo <- function() {
  winch_call(bar)
}

bar <- function() {
  winch_trace_back()
}

trace <- foo()

# Keep the render reproducible: the instruction pointers are randomised by
# ASLR, and the shared object is loaded from a temporary directory whose
# name is new on every load -- and the varying path width re-aligns the
# whole table. Show the columns that are stable.
trace$ip <- NULL
trace$pathname <- basename(trace$pathname)
# A frame whose symbol the linker cannot resolve falls back to its address,
# which is randomised too.
trace$func <- sub("^[0-9a-f]{8,}$", "<unresolved>", trace$func)
# Everything below the closure call is the stack of whatever invoked the
# render, so its depth -- and with it the column alignment -- depends on how
# this document was knitted. The frames that show what winch does are the
# first few, and they are the same either way.
head(trace, 12)
#>                 func pathname is_libr
#> 1         do_dotcall  libR.so    TRUE
#> 2            Rf_eval  libR.so    TRUE
#> 3             do_set  libR.so    TRUE
#> 4            Rf_eval  libR.so    TRUE
#> 5           do_begin  libR.so    TRUE
#> 6            Rf_eval  libR.so    TRUE
#> 7      R_execClosure  libR.so    TRUE
#> 8  applyClosure_core  libR.so    TRUE
#> 9            Rf_eval  libR.so    TRUE
#> 10          do_begin  libR.so    TRUE
#> 11           Rf_eval  libR.so    TRUE
#> 12     R_execClosure  libR.so    TRUE
```

[`rlang::entrace()`](https://rlang.r-lib.org/reference/entrace.html) checks if winch is installed, and adds a native backtrace.
As this cannot be easily demonstrated in a knitr document, the output is copied from a GitHub Actions run.

``` r
options(
  error = rlang::entrace,
  rlang_backtrace_on_error = "full",
  rlang_trace_use_winch = TRUE
)

vctrs::vec_as_location(quote, 2)
```

    Error: Must subset elements with a valid subscript vector.
    ✖ Subscript has the wrong type `function`.
    ℹ It must be logical, numeric, or character.
    Backtrace:
        █
     1. └─vctrs::vec_as_location(quote, 2)
     2.   └─`/vctrs.so`::vctrs_as_location()
     3.     └─`/vctrs.so`::vec_as_location_opts()

## How does it work?

winch uses a very simple heuristic.
R's traceback (and also profiling) infrastructure introduces the notion of a "context".
Every call to an R function opens a new context and closes it when execution of the function ends.
Unfortunately, no new context is established for native code called with [`.Call()`](https://rdrr.io/r/base/CallExternal.html) or [`.External()`](https://rdrr.io/r/base/CallExternal.html).
Establishing contexts expends precious run time, so this may be the reason for the omission.

To work around this limitation, the source code of all R functions along the call chain is scanned for instances of `.Call` and `.External`.
The native call stack (obtained via [libunwind](https://github.com/libunwind/libunwind) or [libbacktrace](https://github.com/ianlancetaylor/libbacktrace)) is scanned for chunks of code outside of `libR.so` (R's main library) --
these are assumed to correspond to [`.Call()`](https://rdrr.io/r/base/CallExternal.html) or [`.External()`](https://rdrr.io/r/base/CallExternal.html).
The native traces are embedded as artificial calls into the R stack trace.

## Limitations

- The matching will not be perfect, but it may still lead to faster discovery of the cause of an error.
- On Windows winch only works on x64, and there the traces can be obtained only for one shared library at a time.
  See [`winch_init_library()`](https://r-prof.github.io/winch/reference/winch_init_library.html) for details.

------------------------------------------------------------------------

## Code of Conduct

Please note that the winch project is released with a [Contributor Code of Conduct](https://contributor-covenant.org/version/2/0/CODE_OF_CONDUCT.html).
By contributing to this project, you agree to abide by its terms.
