# Qt accessibility re-entrancy fixes

![OSS Club · Winter ’27](./oss-club-light.svg)

This repository publishes three related Qt accessibility correctness fixes
found while debugging a macOS ARM64 Qt Widgets application (LabPlot 2.12.80)
using Qt 6.12.0.

## Patch & Gerrit status

| # | Bug | Patch file | Branches (dev / 6.12) | Upstream reference | State |
|---|-----|------------|-----------------------|--------------------|-------|
| 1 | `QAccessibleCache::deleteInterface()` re-entrancy (stale iterator / double delete) | `patches/qt-6.12.0-accessible-cache-reentrancy.patch` | merged upstream (`dev` `1d3a3038`, 6.12 `a9807578c4b4`) | `QTBUG-149629` | **Upstream merged** |
| 2 | `QAccessibleTable::modelChange()` re-entrant `childToId` corruption | `patches/qt-6.12.0-accessible-table-reentrancy.patch` | `a11y-modelchange-reentrancy` / `a11y-modelchange-reentrancy-6.12` | Gerrit [`792071`](https://codereview.qt-project.org/c/qt/qtbase/+/792071) (dev), [`792072`](https://codereview.qt-project.org/c/qt/qtbase/+/792072) (6.12) | Uploaded to Qt Gerrit, passed Qt Sanity Review |
| 3 | Cocoa accessibility cell-index crash (`-1` used as `NSUInteger` subscript) | `patches/qt-6.12-cocoa-cell-indices.patch` | `a11y-cocoa-cell-guard` / `a11y-cocoa-cell-guard-6.12` | Gerrit [`793589`](https://codereview.qt-project.org/c/qt/qtbase/+/793589) (dev), [`793590`](https://codereview.qt-project.org/c/qt/qtbase/+/793590) (6.12) | Uploaded to Qt Gerrit, passed Qt Sanity Review |

## 1. QAccessibleCache deletion re-entrancy

`QAccessibleCache::deleteInterface()` used to hold an iterator into
`idToInterface` across a synchronous `ObjectDestroyed` event. Re-entrant
platform callbacks could delete/rehash the same entry, leaving the outer call
with a stale iterator and a double deletion. The Apple element cache had the
same invalidate/release ordering problem.

This is the already-published Qt fix:

- commit `1d3a303846c2df629b9b7d3e4e4d87c4f61272b4`
- 6.12 cherry-pick `a9807578c4b4`
- `QTBUG-149629`

The patch is included here for completeness:
`patches/qt-6.12.0-accessible-cache-reentrancy.patch`.

## 2. QAccessibleTable::modelChange re-entrancy

The second crash was symbolicated with the exact KDE Craft Qt 6.12.0 dSYM:

```text
QAccessibleTable::modelChange(QAccessibleTableModelChangeEvent*)
    (itemviews.cpp:696)
```

`modelChange()` walks `childToId` while deleting accessible interfaces.
`deleteAccessibleInterface()` sends `ObjectDestroyed` synchronously. The
platform accessibility backend can re-enter `QAccessibleTable::child()` and
insert into `childToId`, invalidating the iterator and corrupting the cache.

The proposed correction snapshots the old cache, clears the live map before
deleting, iterates the immutable snapshot, skips interfaces already deleted
re-entrantly, and null-checks the parent lookup.

Proposed patch:
`patches/qt-6.12.0-accessible-table-reentrancy.patch`.

Branches in the fork:

- dev based: <https://github.com/DrDanielGrace/qtbase/tree/a11y-modelchange-reentrancy>
- 6.12 based: <https://github.com/DrDanielGrace/qtbase/tree/a11y-modelchange-reentrancy-6.12>

## 3. Cocoa accessibility cell-index crash

A third defect was found in the macOS accessibility bridge. While a cell
interface is being destroyed, or while its table model is reset,
`QAccessibleTableCell::rowIndex()`/`columnIndex()` return `-1`. The Cocoa
element used those values as `NSUInteger` subscripts:

```text
*** -[__NSArrayM objectAtIndexedSubscript:]:
    index 18446744073709551615 beyond bounds [0 .. 55]
```

The fix skips element creation for `ObjectDestroyed` events, validates the
table and both cell indices before wiring the element, and null-checks the
related parent lookups. Text-range attributes are clamped as well, because
`offsetAtPoint()` legitimately returns `-1`.

See `COCOA-CRASH.md` and
`patches/qt-6.12-cocoa-cell-indices.patch`.

Branches in the fork:

- dev based: <https://github.com/DrDanielGrace/qtbase/tree/a11y-cocoa-cell-guard>
- 6.12 based: <https://github.com/DrDanielGrace/qtbase/tree/a11y-cocoa-cell-guard-6.12>

## Why there is no pull request against qt/qtbase

`qt/qtbase` on GitHub is a mirror. Its GitHub metadata has `has_issues=false`,
and the GitHub API `/repos/qt/qtbase/pulls` endpoint returns HTTP 404. Qt's
`CONTRIBUTING.md` states that GitHub pull requests are not accepted and that
all changes must go through <https://codereview.qt-project.org>.

All four changes have since been uploaded to Qt Gerrit and have passed Qt
Sanity Review (see the status table and `GERRIT.md`). This repository keeps
the reviewable patches, reproducers and evidence public.

## Reproducers

```sh
cmake -S tests -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/6.12.0/macos       -DACCESSIBLE_REPRO_ASAN=ON
cmake --build build -j
./build/cache_reentry
./build/itemview_reentry remove
./build/itemview_reentry reset
./build/itemview_reentry destroy
./build/treeview_reentry
./build/table_reentrant_cache
./build/cocoa_cell_destroy table
./build/cocoa_cell_destroy tree
```

`treeview_reentry` exercises `QAccessibleTable::modelChange()` with a real
`QTreeView`, a fictional model, and a re-entrant accessibility update handler.

`table_reentrant_cache` is the deterministic regression test for the same
path: it re-enters `QAccessibleTable::child()` from the update handler during a
synthetic `ModelReset` and caches surviving cells. On the pre-fix QtWidgets it
crashes (ASan: SEGV in `QAccessibleCache::deleteInterface`); with the fix it
passes.

`cocoa_cell_destroy` is macOS-only and exercises the Cocoa bridge directly.

## Test status

Against official Qt 6.12.0 and 6.12.1, the cache/item-view tests crash with an
ASan SEGV in `QAccessibleCache::deleteInterface()`.

`table_reentrant_cache` also fails deterministically on the pre-fix QtWidgets:
ASan reports a SEGV in `QAccessibleCache::deleteInterface()`, and a plain
release build exits with SIGSEGV. With the fix it passes.

Against a feature-matched Qt 6.12.0 build containing all three fixes, all tests
pass. A full LabPlot 2.12.80 build against that Qt launches, imports fictional
CSV data, creates curves, and exports PNG/PDF/SVG.

Detailed reports:

- `docs/NEW-CRASH-SYMBOLICATION.md`
- `docs/BUILD-COMPATIBILITY.md`
- `docs/FINAL-REPORT.md`
- `COCOA-CRASH.md`

## Scope and caution

The Cocoa patch is based on the original crash report and a deterministic
reproducer. The table patch now has a Qt autotest in the submitted changes
(`tableModelChangeReentrancy`), in addition to the standalone reproducers here.

The patches are provided under the same Qt licensing terms as the modified
files. The standalone test programs are provided under the MIT license.

## Independent crash report

A Fedora ABRT report also shows a crash in
`QAccessibleTable::modelChange(QAccessibleTableModelChangeEvent*)` in
`designer-qt6`, independently corroborating that this path is crash-prone:

<https://retrace.fedoraproject.org/faf/problems/803892/>

## Patch review state

The 6.12 and dev fork commits include Gerrit `Change-Id` trailers. See
`GERRIT.md`. An anonymous Gerrit duplicate query is blocked with HTTP 403 from
this environment; no existing public fix for this exact modelChange path was
found through web search.

## Gerrit review links

The changes were uploaded to Qt Gerrit and pass Qt Sanity Review:

- table change, dev: https://codereview.qt-project.org/c/qt/qtbase/+/792071
- table change, 6.12: https://codereview.qt-project.org/c/qt/qtbase/+/792072
- Cocoa change, dev: https://codereview.qt-project.org/c/qt/qtbase/+/793589
- Cocoa change, 6.12: https://codereview.qt-project.org/c/qt/qtbase/+/793590

## License

The original standalone test programs, reproducers, scripts and documentation in
this repository are provided under the MIT license. See [LICENSE](LICENSE).

The patch files under `patches/` modify Qt source files and are provided under
the same license terms as the Qt files they modify, not under MIT.
