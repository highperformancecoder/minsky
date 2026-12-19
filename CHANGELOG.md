# Changelog

## 3.34.2

Released 2026-12-18.

### Bug fixes
- **Exit crash.** Fixed a crash in `~RenderNativeWindow` when quitting the application. The addon's global Minsky pointer was left dangling after the addon was torn down, and was then dereferenced during static destruction at exit.

### Internal changes
- **Node version.** The required Node version is now `^22.22.3 || ^24.15.0 || >=26.0.0`, matching what Angular 22 supports. Node 20 and earlier 22.x and 24.x releases are no longer accepted.

## 3.34.1

Released 2026-12-18. Fixes 3.34.0 on macOS.

### Bug fixes
- **Blank windows on macOS.** The 3.34.0 macOS package could open with blank windows. Angular 22 requires `sass-embedded`, whose Dart VM needs macOS 14 or later. On a macOS 13 build machine every stylesheet compile failed, so the web application was left out of the package, which was then signed and notarised regardless. The build now uses the pure JavaScript `sass` compiler (`NG_BUILD_SASS_EMBEDDED=false`).

### Internal changes
- **Mac build script.** `mkMacRESTService.sh` now stops on the first failing step (`set -e`), and checks that `dist/apps/minsky-web/index.html` exists before packaging. A failed `xcrun stapler staple` still prints the manual stapling hint.
- **Minimum macOS version.** The application's `LSMinimumSystemVersion` is set to the release of the macOS build machine (for example `13.0.0`). It is passed as a three part version because the `electron-builder` command line turns `13.0` into the number 13. The script also checks the minimum macOS version of the packaged Electron and `minskyRESTService.node` binaries, and aborts if any needs a newer macOS than the build machine.
- **Renderer diagnostics.** Renderer problems are now written to the `electron-log` file: console warnings and errors, failed loads, renderer crashes, preload errors and unresponsive windows. This makes blank windows diagnosable in a packaged build started from the Finder.

## 3.34.0

Released 2026-12-17. On macOS use 3.34.1 or later; see the 3.34.1 notes.

### Bug fixes
- **Difference operator.** Fixed out of bounds accesses and the handling of `delta`:
  - `computeTensor` now iterates over `argIndices` by position, and `argIndices` is cleared on each `setArgument` call.
  - `delta` is now validated against the dimension size after it has been assigned.
  - `sameSlice` now compares outer blocks rather than `|i-j|`.
  - A positive `delta` is no longer scaled twice by `innerStride`.
  - The previously disabled sparse difference tests are enabled, and a `differenceFirstAxis` test was added.
- **Heap overflow on import.** Fixed a possible heap overflow when importing a `TensorValue` from a schema2 or schema3 file (GH #1064). The copy is now bounded by the size of the tensor.

### Internal changes
- **Angular 22.** Upgraded from Angular 21 and Angular Material 20 to Angular 22 and Material 22, and from TypeScript 5.9 to 6.0. `tsconfig.base.json` gains `"strict": false` and `"ignoreDeprecations": "6.0"`.
- **Dependencies.** Regenerating the lockfile also updated Electron (43.8.7 to 43.9.2), `@clerk/clerk-js` (6.42 to 6.50) and nx (24.0 to 24.1), among others. `semver` and `nx` were bumped through Dependabot.
- **Code cleanup.** Addressed CodeQL smells and removed unused imports.
- **Submodules.** Updated the Mansoura and ecolab references.

## 3.33.0

Released 2026-12-08.

### New features
- **Godley table editing.** The Row/Col buttons are now enabled by default for all Godley tables.

### Bug fixes
- **Variables browser.** The browser now refreshes when variables are added, when a variable's type changes, and after an integral's name is edited.

### Internal changes
- **Dependencies.** Bumped `glob` from 14.0.2 to 14.0.7 and `cross-spawn` from 7.0.6 to 7.1.2.
- **Testing.** Coverage reporting is now nested, the third Godley table is covered in the editor defaults test, and the reference images were updated.
- **GitHub templates.** Added bug report and feature request issue templates.
- **Submodules.** Updated the ecolab reference.

## 3.32.2

Released 2026-12-18. This release changes only the version number.

## 3.32.0

Covers changes since 3.31.0, including the 3.31.1 release and the 3.32.0 betas.

### New features
- **WebAssembly build.** Minsky can now be built to WebAssembly and render to an HTML5 canvas.
- **Tooltips.** They now draw on top, stay within the canvas, and show units on a separate line.

### Bug fixes
- **Units.**
  - Units now propagate through nested user functions.
  - Values now propagate through the arithmetic operators in `UnitsExpressionWalker`.
- **Equation display.** Fixed the display of n-ary `and` and `or` operations (GH #805).
- **Godley tables.** `importStockVar` from the Godley popup now updates the icon on the canvas.
- **Root function.** A root function with a zero argument is now rejected.
- **Cut and paste.** Clipboard contents are now stashed, so a cut no longer just discards the data.
- **Canvas scrolling and tab switching** (GH #782):
  - The scrollable area is now sized to 1.5x the canvas contents.
  - The current pan stays within the resized scrollable area.
  - Stale scroll resets are discarded, and the resize is deferred while shift-dragging.
  - Scrolling no longer happens on tab switch, and scrollbars are sized after the tab renders.
  - Scroll events no longer leak between tabs.
  - `tabSwitching` is always cleared if the tab change steps fail, and only the latest tab switch may clear it.
  - The pending scrollable-area resize timer is now cleared on destroy.
  - Content bounds are now reported for the equation, Phillips and publication tabs. The Phillips diagram bounds include flow handles.
- **Pango `<sup>` tag.** Added a workaround for the buggy Pango `<sup>` tag in the remaining places that use it.
- **Plot titles.** An empty string passed to `latexToPango` now stays empty. The plot widget title was migrated into `Masoura::Plot`.
- **Tooltips.** Fixed a small regression in tooltip painting.
- **Ravel.**
  - Ravel creation failures are now handled through a preference.
  - libravel detection moved into RavelCAPI.
  - "What's Ravel" and the Ravel signup prompt now open in a sandboxed local Electron window instead of via `shell.open`.
- **Schema.** Exceptions from the schema3 factory now propagate.
- **Input handling.**
  - Key press handling on the canvas element was fixed.
  - Key presses now only call `preventDefault` when appropriate.
  - Mouse events were refactored to use pointer events.
- **Dialogs.** Dialogs now update correctly under zoneless change detection, and `plot-widget-options` uses `@for`.
- **Wasm.** Fixed command hook dispatch, and Embind wrapper handles are now released.
- **JSON.** `minsky.js` uses JSON5, so `NaN` and `Infinity` are preserved.
- **Build.**
  - `libclipboard` clean operations are reordered in the `clean:` target.
  - The `NO_EXPRTK` build path is fixed.
  - `libmansoura` is added to the dynamic library dependencies.
  - Added an include needed for the unit test build.
  - Fixed Mansoura API and `Colour` instantiation issues on Windows.

### Internal changes
- **Mansoura migration.** Minsky now renders through the Mansoura abstraction instead of calling Cairo directly. These classes and functions were migrated:
  - `Sheet`, `Variable` and `PlotWidget::draw`
  - `Group`, `IntOp`, `Operation` and `Wire`
  - `RavelWrap`, `requationDisplay`, `GodleyTableEdit` and `Item`
  - The legend size calculation (GH #695, #697, #698, #700)
- **Cairo details.** `RenderNativeWindow` no longer exposes Cairo details, which now sit behind `WindowInformation`.
- **Removed code.** `GodleyIcon::popup` is gone (GH #692), along with the obsolete TCL scripts and other dead code.
- **Renamed files.** `godleyTableWindow.*` is now `godleyTableEditor.*`.
- **Tooling.**
  - Upgraded nx to 24 and removed `nx-electron`.
  - Updated the nx sample project.
  - Bumped `glob` to 14.0.2.
  - Regenerated `package-lock.json` and `minsky.ts`.
- **Testing and tooling housekeeping.**
  - Re-enabled the WiringComponent Ravel tests.
  - `smokeTest` now hits endpoints less often.
  - Updated reference images and the old-schema refs.
  - Added a CodeRabbit config for PRs to `develop`.
  - The Mansoura submodule URL now uses HTTPS.
