// Reproduces the macOS accessibility bridge crash that happens when a table or
// tree view is destroyed while accessibility is active.
//
// QAccessibleTable::~QAccessibleTable() deletes the accessible interfaces of
// its child cells. Because the widget is already in its destructor,
// QAccessibleTableCell::isValid() returns false and rowIndex()/columnIndex()
// report -1. Deleting such a cell sends an ObjectDestroyed event, and the Cocoa
// plugin used to create an accessibility element for the dying cell, using -1
// as an NSUInteger array subscript:
//
//   *** -[__NSArrayM objectAtIndexedSubscript:]:
//       index 18446744073709551615 beyond bounds [0 .. 55]
//
// Run with "table" or "tree" as argument.

#include <QAccessible>
#include <QApplication>
#include <QDebug>
#include <QStandardItemModel>
#include <QTableView>
#include <QTimer>
#include <QTreeView>

static void walkChildren(QAccessibleInterface *iface)
{
    if (!iface)
        return;
    const int count = iface->childCount();
    for (int i = 0; i < count; ++i)
        iface->child(i);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    // A screen recorder / assistive client makes the platform accessibility
    // backend active. Force the same state so the test is deterministic.
    QAccessible::setActive(true);

    const bool useTree = argc > 1 && qstrcmp(argv[1], "tree") == 0;
    const bool modelGone = argc > 2 && qstrcmp(argv[2], "modelgone") == 0;
    const bool collapseFirst = argc > 2 && qstrcmp(argv[2], "collapse") == 0;
    const bool stress = argc > 2 && qstrcmp(argv[2], "stress") == 0;

    auto *model = new QStandardItemModel(6, 4);
    for (int row = 0; row < 6; ++row) {
        for (int column = 0; column < 4; ++column) {
            model->setItem(row, column,
                           new QStandardItem(QStringLiteral("r%1c%2").arg(row).arg(column)));
        }
    }
    if (useTree) {
        // Give the top-level items children so that collapsing hides rows that
        // still have live cell interfaces.
        for (int row = 0; row < 6; ++row) {
            QStandardItem *parent = model->item(row, 0);
            for (int child = 0; child < 3; ++child) {
                parent->appendRow(new QStandardItem(
                    QStringLiteral("child%1.%2").arg(row).arg(child)));
            }
        }
    }

    QAbstractItemView *view = nullptr;
    if (useTree) {
        auto *treeView = new QTreeView;
        treeView->setModel(model);
        treeView->expandAll();
        view = treeView;
    } else {
        auto *tableView = new QTableView;
        tableView->setModel(model);
        view = tableView;
    }
    view->resize(600, 400);
    view->show();

    QTimer::singleShot(300, view, [&]() {
        QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(view);
        qInfo() << "accessible children:" << iface->childCount();
        walkChildren(iface);
        for (int i = 0; i < iface->childCount(); ++i)
            walkChildren(iface->child(i));

        qInfo() << "deleting the view, which deletes the cell interfaces";
        if (stress) {
            auto refresh = [&]() {
                QCoreApplication::processEvents();
                QAccessibleInterface *i = QAccessible::queryAccessibleInterface(view);
                walkChildren(i);
                for (int c = 0; c < i->childCount(); ++c)
                    walkChildren(i->child(c));
            };
            qInfo() << "stress: insert column";
            model->insertColumn(1);
            refresh();
            qInfo() << "stress: remove rows";
            model->removeRows(0, 2);
            refresh();
            qInfo() << "stress: insert rows";
            model->insertRows(0, 5);
            refresh();
            qInfo() << "stress: shrink columns";
            model->setColumnCount(2);
            refresh();
            qInfo() << "stress: clear model";
            model->clear();
            refresh();
        }
        if (collapseFirst) {
            qInfo() << "collapsing all rows first";
            static_cast<QTreeView *>(view)->collapseAll();
            QCoreApplication::processEvents();
        }
        if (modelGone) {
            // LabPlot's import dialog destroys the model before the view, so the
            // cell interfaces are already invalid when the table is torn down.
            qInfo() << "deleting the model first";
            delete model;
            model = nullptr;
        }
        delete view;
        qInfo() << "SURVIVED: no accessibility crash";
        QCoreApplication::quit();
    });

    return app.exec();
}
