#include "MovedHome.h"

#include <QSqlQuery>

namespace core {

int followHome(QSqlDatabase db, const QString& home, const QList<QPair<QString, QString>>& columns)
{
    const qsizetype name = home.lastIndexOf(QLatin1Char('/')) + 1;
    if (name < 2 || name == home.size() || !db.isOpen()) return 0;
    const QString beside = home.left(name);
    int changed = 0;
    for (const auto& [table, column] : columns) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("UPDATE OR IGNORE %1 SET %2=? || substr(%2, ?) WHERE substr(%2, 1, ?)=? AND substr(%2, ?, 1)='/' AND substr(%2, 1, ?)<>?")
                      .arg(table, column));
        q.addBindValue(home);
        q.addBindValue(home.size() + 1);
        q.addBindValue(beside.size());
        q.addBindValue(beside);
        q.addBindValue(home.size() + 1);
        q.addBindValue(home.size());
        q.addBindValue(home);
        if (q.exec()) changed += qMax(0, q.numRowsAffected());
    }
    return changed;
}

}  // namespace core
