# Startup performance

Measured on the same Windows PC with the Desktop `YoungCraft.exe` and
`tests/data/butadiene.xyz`, five launches before and five after the change.
The normal Windows desktop and default OpenGL selection were used for the
comparison. Each trial starts a new process; existing disk caches are retained.

| Metric | Before median | After median | Reduction |
|---|---:|---:|---:|
| Main window visible | 1819 ms | 748 ms | 58.88% |
| Loaded filename visible in the window title | 2575 ms | 842 ms | 67.30% |

| Trial | Before window | Before loaded title | After window | After loaded title |
|---|---:|---:|---:|---:|
| 1 | 1876 | 2641 | 1143 | 1223 |
| 2 | 1803 | 2556 | 761 | 870 |
| 3 | 1840 | 2593 | 745 | 842 |
| 4 | 1815 | 2564 | 746 | 831 |
| 5 | 1819 | 2575 | 748 | 823 |

Times are milliseconds from launching the Desktop executable. The document
metric records the loaded-title update, rather than a GPU frame presentation.
The comparison also includes the concurrently approved toolbar update.

## Changes

- The splash has no fixed 500 ms minimum. A delayed logo is cancelled when
  the workspace is ready before its display timer.
- Only the geometry analysis page is created initially. Seven other pages are
  created when first accessed and populated from the latest document data.
- Deferred orbital controls retain the current molecule-view binding. TD-DFT
  selection uses panel signals so newly created pages remain connected.
- An installed package with an identical manifest is reused by the Desktop EXE.
  Startup SHA256 verification covers 54 files / 41,070,635 bytes, compared with
  the full package's 206 files / 199,319,261 bytes in this build.
- Bundled MM and xTB files are verified against the bound manifest immediately
  before the corresponding engine is used. Full verification remains available.
- Packaging and installation reuse existing directories, preserve server
  settings and customized fragments, and create no staging/backup directories.
  GitHub Windows CI can explicitly initialize standard distribution directories
  with `-InitializeCiPackageDirectories`; the switch is rejected locally.

## Validation

- MSVC Release application and smoke-test builds succeeded.
- Startup, delayed analysis creation, latest-data propagation, orbital view
  binding, runtime integrity, linked IRC/TD-DFT geometry selection, spectrum
  selection, Korean UI, default panels and frequency controls passed:
  11 QtTest results including initialization and cleanup, zero failures.
- The isolated GUI checks used software OpenGL and emitted context warnings;
  they check application state and controls. The timing comparison above used
  the normal desktop and default OpenGL selection.
- `tools/test_startup_launcher.ps1` checks full and startup-only hashes,
  deferred engine validation, rejected unsafe paths, and manifest binding
  without extracting files or modifying package data.
- YoungVerifier policy tests: 49 passed. PE binaries are format-checked and
  hash-recorded rather than decoded as UTF-8. Literal script-relative
  `Join-Path` calls still trigger recursive inspection of the child script.
  PowerShell option values are skipped while the actual script stays inspected.
- The packaging script carries a UTF-8 BOM for Windows PowerShell 5.1 on
  GitHub runners, where the default code page otherwise breaks Korean strings.

The benchmark helper is `tools/StartupBenchmark.cs`. `--test` runs a native
test executable on a separate Windows desktop. `--visible` measures startup
on the normal desktop and closes only processes started by its own trials.
