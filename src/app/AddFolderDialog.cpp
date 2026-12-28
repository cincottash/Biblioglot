#include "AddFolderDialog.h"

#include "Icons.h"

#include <QCheckBox>
#include <QDir>
#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>
#include <QtConcurrent>

using core::LocalCatalog;

namespace {

QString books(qint64 n) { return (n == 1 ? AddFolderDialog::tr("%1 book") : AddFolderDialog::tr("%1 books")).arg(QLocale().toString(n)); }
QString audiobooks(qint64 n) { return (n == 1 ? AddFolderDialog::tr("%1 audiobook") : AddFolderDialog::tr("%1 audiobooks")).arg(QLocale().toString(n)); }

// A radio button's circle.
QPixmap circle(bool on, const Theme& t, qreal dpr)
{
    QPixmap pm(QSize(qRound(20 * dpr), qRound(20 * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(on ? t.accent : t.muted, 2));
    p.drawEllipse(QRectF(2, 2, 16, 16));
    if (on) {
        p.setPen(Qt::NoPen);
        p.setBrush(t.accent);
        p.drawEllipse(QRectF(5.5, 5.5, 9, 9));
    }
    return pm;
}

}  // namespace

AddFolderDialog::AddFolderDialog(const QString& folder, const Theme& theme, QWidget* parent)
    : QDialog(parent), m_folder(QDir::cleanPath(QDir::fromNativeSeparators(folder))), m_theme(theme), m_stop(std::make_shared<std::atomic<bool>>(false))
{
    setWindowTitle(tr("Add Folder"));
    setProperty("testId", "addFolderDialog");
    setMinimumWidth(560);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(22, 18, 22, 18);
    lay->setSpacing(10);

    m_name = new QLabel;
    m_name->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 600;"));
    m_name->setTextFormat(Qt::PlainText);
    m_name->setProperty("testId", "addFolderName");
    lay->addWidget(m_name);
    m_what = new QLabel;
    m_what->setObjectName(QStringLiteral("Muted"));
    m_what->setTextFormat(Qt::PlainText);
    m_what->setWordWrap(true);
    m_what->setProperty("testId", "addFolderWhat");
    lay->addWidget(m_what);

    auto* where = new QLabel(tr("WHERE THESE BOOKS STAY"));
    where->setObjectName(QStringLiteral("Muted"));
    where->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 600; letter-spacing: 1px;"));
    lay->addSpacing(4);
    lay->addWidget(where);
    m_localCard = card("computer", tr("This Computer Only"), &m_localText, true);
    m_localCard->setProperty("testId", "addFolderLocal");
    lay->addWidget(m_localCard);
    m_syncCard = card("cloud", tr("Sync With Other Devices"), &m_syncText, false);
    m_syncCard->setProperty("testId", "addFolderSync");
    lay->addWidget(m_syncCard);
    m_localText->setText(tr("Never uploaded to Google Drive and never listed on other devices. The files stay in this folder."));

    m_look = new QCheckBox(tr("Look for New Books in This Folder"));
    m_look->setToolTip(tr("Checked every time Biblioglot starts"));
    m_look->setChecked(true);
    m_look->setProperty("testId", "addFolderLook");
    lay->addSpacing(4);
    lay->addWidget(m_look);
    m_skipAudio = new QCheckBox(tr("Skip Audio Files (Audiobooks Have Their Own Folder)"));
    m_skipAudio->setToolTip(tr("Not ticked: the audiobooks in this folder are listed too, under Audiobooks"));
    m_skipAudio->setChecked(true);
    m_skipAudio->setProperty("testId", "addFolderSkipAudio");
    lay->addWidget(m_skipAudio);
    m_note = new QLabel(tr("Folders with more than %1 books start on This Computer Only.").arg(QLocale().toString(kManyBooks)));
    m_note->setObjectName(QStringLiteral("Muted"));
    m_note->setWordWrap(true);
    lay->addSpacing(2);
    lay->addWidget(m_note);

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(10);
    buttons->addStretch(1);
    auto* cancel = new QPushButton(tr("Cancel"));
    cancel->setProperty("testId", "addFolderCancel");
    m_add = new QPushButton(tr("Add Folder"));
    m_add->setObjectName(QStringLiteral("Primary"));
    m_add->setDefault(true);
    m_add->setProperty("testId", "addFolderAdd");
    buttons->addWidget(cancel);
    buttons->addWidget(m_add);
    lay->addSpacing(4);
    lay->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_add, &QPushButton::clicked, this, &QDialog::accept);

    m_add->setEnabled(false);   // until it is known how many books there are, or a choice is made
    updateCards();
    show({}, false);
    // Counted on a thread of its own: a folder of 78,000 books on a hard disk takes a while.
    QPointer<AddFolderDialog> here(this);
    auto stop = m_stop;
    const QString root = m_folder;
    auto* watch = new QFutureWatcher<LocalCatalog::Contents>(this);
    connect(watch, &QFutureWatcher<LocalCatalog::Contents>::finished, this, [this, watch] {
        show(watch->result(), true);
        watch->deleteLater();
    });
    watch->setFuture(QtConcurrent::run([root, stop, here] {
        return LocalCatalog::contents(root, *stop, [here](const LocalCatalog::Contents& so) {
            QMetaObject::invokeMethod(
                qApp, [here, so] { if (here && here->isCounting()) here->show(so, false); }, Qt::QueuedConnection);
        });
    }));
}

AddFolderDialog::~AddFolderDialog() { *m_stop = true; }

QWidget* AddFolderDialog::card(const char* icon, const QString& title, QLabel** text, bool local)
{
    auto* c = new QFrame;
    c->setObjectName(QStringLiteral("ChoiceCard"));
    c->setAttribute(Qt::WA_StyledBackground);
    c->setCursor(Qt::PointingHandCursor);
    c->setFocusPolicy(Qt::StrongFocus);
    c->setAccessibleName(title);
    auto* h = new QHBoxLayout(c);
    h->setContentsMargins(14, 12, 14, 12);
    h->setSpacing(12);
    auto* dot = new QLabel;
    dot->setFixedSize(20, 20);
    (local ? m_localDot : m_syncDot) = dot;
    h->addWidget(dot, 0, Qt::AlignTop);
    auto* words = new QVBoxLayout;
    words->setSpacing(3);
    auto* name = new QLabel(title);
    name->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 600;"));
    words->addWidget(name);
    *text = new QLabel;
    (*text)->setObjectName(QStringLiteral("Muted"));
    (*text)->setWordWrap(true);
    words->addWidget(*text);
    h->addLayout(words, 1);
    auto* sign = new QLabel;
    sign->setPixmap(icons::icon(icon, local ? m_theme.accent : m_theme.muted, 22).pixmap(QSize(22, 22), devicePixelRatioF()));
    h->addWidget(sign, 0, Qt::AlignTop);
    c->installEventFilter(this);
    return c;
}

void AddFolderDialog::updateCards()
{
    for (QWidget* c : {m_localCard, m_syncCard}) {
        c->setProperty("chosen", (c == m_localCard) == m_local);
        c->style()->unpolish(c);
        c->style()->polish(c);
    }
    m_localDot->setPixmap(circle(m_local, m_theme, devicePixelRatioF()));
    m_syncDot->setPixmap(circle(!m_local, m_theme, devicePixelRatioF()));
    m_skipAudio->setEnabled(m_local);   // synced: only books are ever added
}

void AddFolderDialog::choose(bool local, bool byHand)
{
    m_local = local;
    if (byHand) {
        m_chosen = true;
        m_add->setEnabled(true);
    }
    updateCards();
}

bool AddFolderDialog::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == m_localCard || watched == m_syncCard) {
        const bool local = watched == m_localCard;
        if (e->type() == QEvent::MouseButtonRelease) {
            choose(local, true);
            return true;
        }
        if (e->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent*>(e)->key();
            if (key == Qt::Key_Space) {
                choose(local, true);
                return true;
            }
            if (key == Qt::Key_Down || key == Qt::Key_Up) {
                (key == Qt::Key_Down ? m_syncCard : m_localCard)->setFocus();
                choose(key == Qt::Key_Up, true);
                return true;
            }
        }
    }
    return QDialog::eventFilter(watched, e);
}

void AddFolderDialog::setSyncOn(bool on)
{
    m_syncOn = on;
    show(m_contents, !m_counting);
}

void AddFolderDialog::show(const LocalCatalog::Contents& c, bool finished)
{
    m_contents = c;
    if (finished) m_counting = false;
    const QLocale loc;
    const QString folderName = m_folder.mid(m_folder.lastIndexOf(QLatin1Char('/')) + 1);
    m_name->setText(c.gutenberg ? QStringLiteral("Project Gutenberg") : folderName.isEmpty() ? QDir::toNativeSeparators(m_folder) : folderName);
    QStringList parts{QDir::toNativeSeparators(m_folder)};
    if (!finished && c.books == 0 && c.audiobooks == 0) {
        parts << tr("Counting the Books…");
    } else {
        parts << books(c.books);
        if (c.audiobooks) parts << audiobooks(c.audiobooks);
        parts << (finished ? loc.formattedDataSize(c.bookBytes + c.audioBytes, 0, QLocale::DataSizeSIFormat) : tr("still counting…"));
    }
    m_what->setText(parts.join(QStringLiteral(" · ")));
    const QString size = loc.formattedDataSize(c.bookBytes, c.bookBytes < 10000000 ? 1 : 0, QLocale::DataSizeSIFormat);
    m_syncText->setText(!m_syncOn ? tr("Listed on other devices and uploaded to Google Drive once Sync is on (Settings > Sync).")
                        : finished ? tr("Uploads %1 to Google Drive. Asks once more before anything is sent.").arg(size)
                                   : tr("Uploads them to Google Drive. Asks once more before anything is sent."));
    m_skipAudio->setVisible(c.audiobooks > 0 || m_counting);
    // The start: many books stay here, a few are synced as they always were. Never after a choice made by hand.
    if (!m_chosen && (finished || c.books > kManyBooks)) {
        choose(c.books > kManyBooks || c.books == 0, false);
        m_add->setEnabled(true);
    }
    // Only audiobooks: nothing to skip then.
    if (finished && c.books == 0 && c.audiobooks > 0) m_skipAudio->setChecked(false);
}

bool AddFolderDialog::looksForNew() const { return m_look->isChecked(); }
bool AddFolderDialog::skipsAudio() const { return m_skipAudio->isChecked(); }

void AddFolderDialog::accept()
{
    if (!m_local && m_confirm && (m_syncOn || m_contents.books > kManyBooks || m_counting)) {
        const QString size = QLocale().formattedDataSize(m_contents.bookBytes, m_contents.bookBytes < 10000000 ? 1 : 0, QLocale::DataSizeSIFormat);
        const QString how = m_counting ? tr("Sync the books in %1? They are uploaded to Google Drive and listed on the other devices.").arg(QDir::toNativeSeparators(m_folder))
                                       : tr("Sync %1 (%2)? They are uploaded to Google Drive and listed on the other devices.").arg(books(m_contents.books), size);
        if (!m_confirm(tr("Sync With Other Devices"), how)) return;
    }
    QDialog::accept();
}
