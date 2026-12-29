// On an iPad or iPhone the app's own folder (…/Application/<a long name>) gets another name with every update, and what is
// in it stays: the addresses kept in a database follow it.
#pragma once

#include <QList>
#include <QPair>
#include <QSqlDatabase>
#include <QString>

namespace core {

// `home`: the app's folder now. An address in a folder that stood beside it under a name as long is taken for one in the
// same folder before. `columns`: {table, column} of the addresses. Gives how many changed.
int followHome(QSqlDatabase db, const QString& home, const QList<QPair<QString, QString>>& columns);

}  // namespace core
