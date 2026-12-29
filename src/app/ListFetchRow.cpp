#include "ListFetchRow.h"

#include "core/services/GutenbergFacts.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

ListFetchRow::ListFetchRow(core::GutenbergFacts* facts, const QString& what, QWidget* parent) : QWidget(parent), m_facts(facts)
{
    setProperty("testId", "listFetch");
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(6);
    m_what = new QLabel(what);
    m_what->setObjectName(QStringLiteral("Muted"));
    m_what->setWordWrap(true);
    m_what->setProperty("testId", "listFetchWhat");
    lay->addWidget(m_what);
    m_error = new QLabel;
    m_error->setWordWrap(true);
    m_error->setProperty("testId", "listFetchError");
    m_error->hide();
    lay->addWidget(m_error);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    m_get = new QPushButton(tr("Get Full List (%1 MB)").arg(core::GutenbergFacts::fullListSize() / 1000000));
    m_get->setCursor(Qt::PointingHandCursor);
    m_get->setAutoDefault(false);
    m_get->setToolTip(tr("Downloads Project Gutenberg's own list once. About 40 MB of it are kept on this computer."));
    m_get->setProperty("testId", "listFetchGet");
    row->addWidget(m_get);
    m_bar = new QProgressBar;
    m_bar->setRange(0, 1000);
    m_bar->setTextVisible(true);
    m_bar->setProperty("testId", "listFetchBar");
    row->addWidget(m_bar, 1);
    m_cancel = new QPushButton(tr("Cancel"));
    m_cancel->setCursor(Qt::PointingHandCursor);
    m_cancel->setAutoDefault(false);
    m_cancel->setProperty("testId", "listFetchCancel");
    row->addWidget(m_cancel);
    row->addStretch(0);
    lay->addLayout(row);

    connect(m_get, &QPushButton::clicked, this, [this] {
        m_error->hide();
        showFetching(true);
        m_facts->fetchFullList();
    });
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        m_cancel->setEnabled(false);
        m_facts->cancelFetch();
    });
    connect(facts, &core::GutenbergFacts::fetchProgress, this, [this](qint64 received, qint64 total) {
        showFetching(true);
        m_bar->setValue(total > 0 ? int(received * 1000 / total) : 0);
        // The last part is packed and saved after the last byte has come.
        m_bar->setFormat(received >= total ? tr("Almost done…") : tr("%1 of %2 MB").arg(QLocale().toString(received / 1000000), QLocale().toString(total / 1000000)));
    });
    connect(facts, &core::GutenbergFacts::fetched, this, [this](const QString& error) {
        showFetching(false);
        const bool failed = !error.isEmpty() && error != QLatin1String("cancelled");
        m_error->setText(error);
        m_error->setVisible(failed);
        setVisible(wanted(m_facts));
    });
    m_bar->setFormat(tr("Connecting…"));
    showFetching(facts->isFetching());
}

bool ListFetchRow::wanted(const core::GutenbergFacts* facts)
{
    return facts && core::GutenbergFacts::canReadFullList() && !facts->isEmpty() && !facts->fullListDate().isValid();
}

void ListFetchRow::showFetching(bool fetching)
{
    if (fetching && m_get->isVisibleTo(this)) {
        m_bar->setValue(0);
        m_bar->setFormat(tr("Connecting…"));
    }
    m_get->setVisible(!fetching);
    m_bar->setVisible(fetching);
    m_cancel->setVisible(fetching);
    m_cancel->setEnabled(true);
}
