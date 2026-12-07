<!-- NEWS.md is maintained by https://fledge.cynkra.com, contributors should not edit this file -->

# winch 0.1.3.9023 (2026-12-03)

## Chore

- Auto-update from GitHub Actions (#160).


# winch 0.1.3.9022 (2026-11-28)

## Chore

- Declare every vignette builder in DESCRIPTION (#156).

- Tidy DESCRIPTION with usethis::use_tidy_description() (#155).

## Continuous integration

- Sync the workflows with cynkra/cynkratemplate (#154).


# winch 0.1.3.9021 (2026-11-27)

## Continuous integration

- Sync the workflows with cynkra/cynkratemplate (#152).


# winch 0.1.3.9020 (2026-10-11)

## Chore

- Auto-update from GitHub Actions (#150).


# winch 0.1.3.9019 (2026-09-29)

## Bug fixes

### ci

- Restore the custom `before-install` action (#147).

## Chore

- Auto-update from GitHub Actions (#149).

- Auto-update from GitHub Actions (#118).

## Continuous integration

- Run coverage checks after pkgdown push.


# winch 0.1.3.9018 (2026-09-26)

## Documentation

- Autolink the inline code in the README's prose (#145).

- State the goals and non-goals (#141).

- Harmonize README and pkgdown front page rendering (#139).

- Break lines at meaning boundaries (#140).

- Harmonize README and pkgdown front page rendering (#139).

## fledge

- Bump version to 0.1.3.9018 (#146).

- Bump version to 0.1.3.9017 (#144).

## Uncategorized

- Refactor(ci): Serve the revdep scripts with the actions instead of copying them (cynkra/cynkratemplate#149).

- Fix(revdep2): Let a slice with no packages check nothing instead of failing (cynkra/cynkratemplate#150).


# winch 0.1.3.9017 (2026-09-13)

## Chore

- Remove Copilot setup steps.

- Auto-update from GitHub Actions (#117).

## fledge

- Bump version to 0.1.3.9004 (#121).

- Bump version to 0.1.3.9004 (#120).

- Bump version to 0.1.3.9004 (#119).

- Bump version to 0.1.3.9003 (#115).

- Bump version to 0.1.3.9002 (#114).


# winch 0.1.3.9016 (2026-09-13)

## Features

### ci

- Align the `revdep2`, `revdep4` and `revdepx` subsystems with `rigraph`.

## Chore

- Auto-update from GitHub Actions (#113).

- Auto-update from GitHub Actions (#111).

## fledge

- Bump version to 0.1.3.9001 (#112).


# winch 0.1.3.9015 (2026-09-05)

## Bug fixes

### ci

- Backport kit fixes from `rigraph`, `duckdb-r` and `dm`.


# winch 0.1.3.9014 (2026-08-08)

## Continuous integration

- Wrap the commit status update into an action.

- Route ccache through one-word compiler wrappers on Unix.

- Name every step and restore the log entry `setup-pandoc` swallows.


# winch 0.1.3.9013 (2026-08-06)

## Continuous integration

- Add sharded `revdep2` workflow.

- Tweaks (#106).

- Test all R versions on branches that start with cran- (#105).


# winch 0.1.3.9012 (2026-08-05)

## Chore

- Auto-update from GitHub Actions (#132).

## Continuous integration

- Install binaries from r-universe for dev workflow (#103).

- Remove unused pr-commands workflow.

- Use workflows for fledge (#99).

## fledge

- Bump version to 0.1.2.9001 (#102).


# winch 0.1.3.9011 (2026-07-28)

## Chore

- Auto-update from GitHub Actions (#96).

## Continuous integration

- Use reviewdog for external PRs (#97).

- Format with air, check detritus, better handling of `extra-packages` (#95).


# winch 0.1.3.9010 (2026-07-25)

## Continuous integration

- Lock down `format-suggest` egress (audit → block).


# winch 0.1.3.9009 (2026-07-24)

## Bug fixes

### ci

- Emit empty package matrix when there are no (rev)deps.

## fledge

- CRAN release v0.1.2 (#93).


# winch 0.1.3.9008 (2026-07-22)

## Continuous integration

- Run on Ubuntu 26.04.

- Align workflows with template.


# winch 0.1.3.9007 (2026-07-22)

## Bug fixes

- Add `cleanup` script to drop in-tree libbacktrace build artifacts (#126).


# winch 0.1.3.9006 (2026-05-24)

## Continuous integration

- Update ccache-action reference.

- Bump action version.


# winch 0.1.3.9005 (2026-05-16)

## Continuous integration

- Explain (#86).


# winch 0.1.3.9004 (2026-05-13)

## Chore

- Add ccache to `.gitignore` and `.Rbuildignore`.

## Continuous integration

- Create snapshot update PR against correct branch.

- Add reference to `/apply-patch` workflow in commit message.

- Clarify rationale for not deploying on schedule.

- Only run fledge on pushes to main.

- Tweak fledge workflow and ccache action.


# winch 0.1.3.9003 (2026-05-06)

## Continuous integration

- Cosmetics.

- Bump action versions.

- Install clang-format-21.

- Align fledge workflow.

- Harmonize.


# winch 0.1.3.9002 (2026-05-04)

## Chore

- Auto-update from GitHub Actions (#113).


# winch 0.1.3.9001 (2026-03-08)

## Chore

- Auto-update from GitHub Actions (#111).


# winch 0.1.3.9000 (2026-02-15)

## fledge

- CRAN release v0.1.3 (#109).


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
