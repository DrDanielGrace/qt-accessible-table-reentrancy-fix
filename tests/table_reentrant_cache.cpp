// Regression test for re-entrant child caching during
// QAccessibleTable::modelChange().
//
// modelChange() deletes cell interfaces. Each delete emits ObjectDestroyed
// synchronously, and the platform accessibility backend may then ask the table
// for a child, which inserts into childToId while modelChange() is still
// iterating that same container. For ModelReset the old implementation cleared
// childToId *after* the deletion loop, so the iteration observed the re-entrant
// insertions and could delete them or corrupt the cache.
//
// Expected:
//   QtWidgets without the fix: crash (ASan: SEGV in
//   QAccessibleCache::deleteInterface), or the re-entrant entry is lost.
//   QtWidgets with the fix: PASS.

#include <QAccessible>
#include <QApplication>
#include <QDebug>
#include <QStandardItemModel>
#include <QTableView>

namespace {

QAccessibleInterface *g_reentrantCell = nullptr;
QAccessibleTableInterface *g_table = nullptr;
QAbstractItemModel *g_model = nullptr;
bool g_armed = false;
bool g_cached = false;

void onAccessibilityUpdate(QAccessibleEvent *event)
{
    if (!g_armed || g_cached || event->type() != QAccessible::ObjectDestroyed)
        return;

    // A platform accessibility backend may query children while the
    // ObjectDestroyed event for a removed cell is being delivered. Cache the
    // surviving children; they belong to the new state of the view.
    g_cached = true;
    for (int row = 1; row < g_model->rowCount(); ++row) {
        for (int column = 0; column < g_model->columnCount(); ++column) {
            QAccessibleInterface *cell = g_table->cellAt(row, column);
            if (!g_reentrantCell)
                g_reentrantCell = cell;
        }
    }
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    QAccessible::setActive(true);
    if (!QAccessible::isActive()) {
        qCritical() << "Could not activate the Qt accessibility layer";
        return 2;
    }

    QStandardItemModel model(40, 5);
    QTableView view;
    view.setModel(&model);
    view.resize(400, 300);
    view.show();
    QCoreApplication::processEvents();

    QAccessibleInterface *viewInterface = QAccessible::queryAccessibleInterface(&view);
    QAccessibleTableInterface *table =
            viewInterface ? viewInterface->tableInterface() : nullptr;
    if (!table) {
        qCritical() << "The QTableView accessibility interface is unavailable";
        return 2;
    }

    // Populate part of the cache so that modelChange() has entries to iterate.
    if (!table->cellAt(0, 0) || !table->cellAt(1, 1)) {
        qCritical() << "Could not create the initial cell interfaces";
        return 2;
    }

    g_table = table;
    g_model = &model;

    const auto previousHandler = QAccessible::installUpdateHandler(&onAccessibilityUpdate);
    g_armed = true;
    QAccessibleTableModelChangeEvent event(&view,
                                           QAccessibleTableModelChangeEvent::ModelReset);
    QAccessible::updateAccessibility(&event);
    g_armed = false;
    QAccessible::installUpdateHandler(previousHandler);

    if (!g_reentrantCell) {
        qCritical() << "The update handler did not re-enter the table";
        return 2;
    }

    const QAccessible::Id reentrantId = QAccessible::uniqueId(g_reentrantCell);
    QAccessibleInterface *after = table->cellAt(1, 0);
    const QAccessible::Id afterId = after ? QAccessible::uniqueId(after) : 0;

    qInfo() << "re-entrant cell id:" << reentrantId << "after model change:" << afterId
            << "same interface:" << (after == g_reentrantCell);

    if (after != g_reentrantCell || afterId != reentrantId) {
        qCritical() << "FAIL: the re-entrant child cache entry was lost";
        return 1;
    }

    qInfo() << "PASS: the re-entrant child cache entry survived the model change";
    return 0;
}
