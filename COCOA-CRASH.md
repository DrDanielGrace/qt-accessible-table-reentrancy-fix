# Cocoa accessibility cell-index crash

## Symptom

A Qt Widgets application on macOS with an accessibility client or screen
recorder active crashed inside the Cocoa accessibility bridge:

```text
*** Terminating app due to uncaught exception 'NSRangeException',
    reason: '*** -[__NSArrayM objectAtIndexedSubscript:]:
    index 18446744073709551615 beyond bounds [0 .. 55]'

-[QMacAccessibilityElement initWithId:role:] +1012
+[QMacAccessibilityElement elementWithId:] +64
QCocoaAccessibility::notifyAccessibilityUpdate +128
QAccessibleCache::deleteInterface +1008
```

`18446744073709551615` is `(NSUInteger)-1`.

## Root cause

`QAccessibleTableCell::rowIndex()` and `columnIndex()` return `-1` when the
cell's persistent model index is no longer valid, for example while the cell
interface is being destroyed or while its table model is being reset.

`QMacAccessibilityElement` used those values directly as `NSUInteger`
subscripts into the table's `rows` and `columns` arrays. A `-1` became a huge
unsigned index and AppKit raised `NSRangeException`.

The same class of defect existed in three other places:

- `notifyAccessibilityUpdate()` created an accessibility element for an
  interface that was already being destroyed (`ObjectDestroyed`).
- A synthetic cell's `accessibilityParent` relied on `Q_ASSERT` before
  subscripting, and assertions are compiled out in release builds.
- A normal cell's `accessibilityParent` used `rowIndex > count` instead of
  `rowIndex >= count`, and did not null-check the table element.

The text-range attributes had the same negative-to-unsigned problem:
`offsetAtPoint()` returns `-1` for a point that is not on a character, which
became `NSRange{18446744073709551615, 1}`. Accessibility clients can also ask
for ranges outside the text.

## Fix

- Skip `notifyAccessibilityUpdate()` for `QAccessible::ObjectDestroyed`.
- Only wire a cell into its row/column when the table, its table interface, and
  both indices are valid and in range.
- Null-check the table element and the row/column lookup.
- Guard synthetic rows with a negative row index, and ignore a negative track
  index in `accessibilityFrame`.
- Clamp all text ranges and offsets from accessibility clients to the text.

## Reproducer

`tests/cocoa_cell_destroy.cpp` builds a `QTableView`/`QTreeView`, forces the Qt
accessibility layer active, walks the accessible children, and then mutates or
destroys the model/view.

On the pre-fix Cocoa plugin it throws the `NSRangeException` above with the same
stack offsets. On the patched plugin it prints:

```text
SURVIVED: no accessibility crash
```

## Verification

- Six modes: table/tree × collapse/stress/model-gone/plain.
- The pre-fix plugin reproduces the exception; the patched plugin survives all
  six.
- The patched plugin was installed into a LabPlot 2.12.80 app bundle and the
  app ran with `QT_ACCESSIBILITY=1` without a new crash report.

The fix was developed against Qt 6.12.0. The current `dev` and `6.12` branches
already contained part of the hardening, so the submitted changes port only the
remaining guards onto that newer code.

## Gerrit

- dev: <https://codereview.qt-project.org/c/qt/qtbase/+/793589>
- 6.12: <https://codereview.qt-project.org/c/qt/qtbase/+/793590>

Patch: `patches/qt-6.12-cocoa-cell-indices.patch`.
