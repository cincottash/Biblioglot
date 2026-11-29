#include "RecentlyDeletedDialog.h"

#include "core/services/Annotations.h"
#include "core/services/Sync.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

RecentlyDeletedDialog::RecentlyDeletedDialog(core::Library* library, QWidget* parent) : QDialog(parent), m_library(library)
{
    setWindowTitle(tr("Recently Deleted"));
    resize(560, 520);
    auto* lay = new QVBoxLayout(this);
    auto* intro = new QLabel(tr("Highlights, notes and bookmarks deleted here or on your other devices. Restore one to put it "
                                "back in its book, on every device."));
    intro->setObjectName(QStringLiteral("Muted"));
    intro->setWordWrap(true);
    lay->addWidget(intro);
    m_list = new QListWidget;
    m_list->setProperty("testId", "deletedList");
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setWordWrap(true);
    m_list->setTextElideMode(Qt::ElideNone);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    lay->addWidget(m_list, 1);
    m_empty = new QLabel(tr("Nothing has been deleted."));
    m_empty->setObjectName(QStringLiteral("Muted"));
    m_empty->setProperty("testId", "deletedEmpty");
    lay->addWidget(m_empty);
    m_message = new QLabel;
    m_message->setWordWrap(true);
    m_message->setProperty("testId", "deletedMessage");
    lay->addWidget(m_message);
    auto* buttons = new QDialogButtonBox;
    m_restore = buttons->addButton(tr("Restore"), QDialogButtonBox::ActionRole);
    m_restore->setProperty("testId", "deletedRestore");
    m_restoreAll = buttons->addButton(tr("Restore All"), QDialogButtonBox::ActionRole);
    m_restoreAll->setProperty("testId", "deletedRestoreAll");
    QPushButton* close = buttons->addButton(QDialogButtonBox::Close);
    close->setText(tr("Close"));
    lay->addWidget(buttons);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_list, &QListWidget::itemSelectionChanged, this, [this] {
        bool any = false;
        for (QListWidgetItem* it : m_list->selectedItems()) any = any || it->data(Qt::UserRole + 1).toBool();
        m_restore->setEnabled(any);
    });
    connect(m_restore, &QPushButton::clicked, this, [this] {
        QStringList uids;
        for (QListWidgetItem* it : m_list->selectedItems()) uids << it->data(Qt::UserRole).toString();
        restore(uids);
    });
    connect(m_restoreAll, &QPushButton::clicked, this, [this] {
        QStringList uids;
        for (int i = 0; i < m_list->count(); ++i)
            if (m_list->item(i)->data(Qt::UserRole + 1).toBool()) uids << m_list->item(i)->data(Qt::UserRole).toString();
        restore(uids);
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        if (it->data(Qt::UserRole + 1).toBool()) restore({it->data(Qt::UserRole).toString()});
    });
    refresh();
}

void RecentlyDeletedDialog::refresh()
{
    m_list->clear();
    const QList<core::sync::DeletedNote> all = core::sync::recentlyDeleted(m_library);
    int restorable = 0;
    for (const core::sync::DeletedNote& n : all) {
        QString first = n.kind == core::Annotation::Bookmark ? tr("Bookmark: %1").arg(n.text) : QStringLiteral("“%1”").arg(n.text);
        QStringList lines{first};
        if (!n.note.isEmpty()) lines << tr("Note: %1").arg(n.note);
        QString where = n.bookTitle.isEmpty() ? tr("Unknown book") : n.bookTitle;
        if (!n.pageLabel.isEmpty()) where += QStringLiteral(" · ") + tr("page %1").arg(n.pageLabel);
        lines << where;
        const QString when = QLocale().toString(n.deleted, QLocale::ShortFormat);
        QString deleted = n.by.isEmpty() ? tr("Deleted %1").arg(when) : tr("Deleted %1 on %2").arg(when, n.by);
        if (!n.canRestore) deleted += QStringLiteral(" · ") + tr("its book isn't in the library: add it to restore this");
        lines << deleted;
        auto* it = new QListWidgetItem(lines.join(QLatin1Char('\n')));
        it->setData(Qt::UserRole, n.uid);
        it->setData(Qt::UserRole + 1, n.canRestore);
        if (!n.canRestore) it->setForeground(palette().color(QPalette::Disabled, QPalette::Text));
        m_list->addItem(it);
        if (n.canRestore) ++restorable;
    }
    m_list->setVisible(!all.isEmpty());
    m_empty->setVisible(all.isEmpty());
    m_restore->setEnabled(false);
    m_restoreAll->setEnabled(restorable > 0);
}

void RecentlyDeletedDialog::restore(const QStringList& uids)
{
    int done = 0;
    for (const QString& uid : uids)
        if (core::sync::restoreDeleted(m_library, uid)) ++done;
    m_message->setText(done == 1 ? tr("1 restored.") : tr("%1 restored.").arg(QLocale().toString(done)));
    refresh();
    if (done) emit restored();
}
