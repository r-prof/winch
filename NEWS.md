<!-- NEWS.md is maintained by https://fledge.cynkra.com, contributors should not edit this file -->

# winch 0.1.4 (2027-01-14)

## Features

- The bundled libbacktrace, which winch uses on Windows and on Linux without libunwind, is updated from the upstream version of May 2020 to that of September 2026 (#169).

## Performance

- `winch_trace_back()` is several times faster on Linux with libunwind. It looks up the name of each function only once (#174) and matches addresses to shared libraries more efficiently (#168).

## Bug fixes

- Fix `R CMD check` note on R-devel (#171).

## Documentation

- The README states the goals and non-goals of the package (#141) and recommends `pak::pak()` for installing the development version (#139).


# winch 0.1.3 (2026-02-14)

## Chore

- Auto-update from GitHub Actions (#96).

## Continuous integration

- Remove plogr usage.

- Fix comment (#107).

- Tweaks (#106).

- Test all R versions on branches that start with cran- (#105).

- Install binaries from r-universe for dev workflow (#103).

- Fix reviewdog and add commenting workflow (#101).

- Use workflows for fledge (#99).

- Sync (#98).

- Use reviewdog for external PRs (#97).

- Cleanup and fix.

- Format with air, check detritus, better handling of `extra-packages` (#95).

- Enhance permissions for workflow (#94).


# winch 0.1.2 (2025-04-30)

## Chore

- Avoid calling `abort()` (#91).


# winch 0.1.1 (2024-02-19)

## Bug fixes

- Gracefully degrade if `unw_get_proc_name()` results in an error.


# winch 0.1.0 (2023-04-19)

## Features

- `winch_trace_back()` returns a new `is_libr` column that indicates if an entry is from R's shared library (#56).

## Chore

- Deprecate `winch_add_trace_back()`, to be reimplemented in rlang (#56).

- Tweak snapshot.

- Fix compiler warning regarding empty prototype.


# winch 0.0.12 (2023-01-30)

## Chore

- Fix compiler warnings (@Antonov548, #63).


# winch 0.0.11 (2022-10-31)

## Bug fixes

- Fix prototype warning (@Antonov548, #60).


# winch 0.0.10 (2022-10-20)

## Bug fixes

- Fix deprecation warnings (@Antonov548, #58).


# winch 0.0.9 (2022-08-31)

## Breaking changes

- rlang backtraces are disabled for now (#56).


# winch 0.0.8 (2022-03-16)

- Fix compatibility with vctrs > 0.3.8.


# winch 0.0.7 (2021-10-24)

- Fix compatibility with dev rlang (#50).
- Use correct `printf()` format for `uintptr_t` (#48, @QuLogic).


# winch 0.0.6 (2020-11-16)

- Work around CRAN check failures on Linux with C locale and Windows oldrel (#45).

- Enable more tests on CRAN (#43).


# winch 0.0.5 (2020-11-03)

- Fix checks when libbacktrace compiles but is broken (#40).

- Vendor libraries are not checked on Valgrind (#41).


# winch 0.0.4 (2020-10-20)

- Avoid `-j` and `-l` when calling `make`.


# winch 0.0.3 (2020-10-15)

- Same as winch 0.0.2.


# winch 0.0.2 (2020-10-13)

- Adapt to trace format with version specification in attribute in rlang 0.4.8 (#35).

- Fix Valgrind error.

- Fix check errors if functionality is not available (#31).

- Fix check on CRAN Debian clang (#32).

- Only enable libbacktrace if it can be configured and built. This fixes problems on Windows oldrelease and Solaris (#34).

- Copy-edit text (#33, @jawond).


# winch 0.0.1 (2020-09-26)

Initial release.

- `winch_trace_back()` provides native stack trace as data frame.
- `winch_add_trace_back()` integrates the native stack trace into an rlang traceback.
