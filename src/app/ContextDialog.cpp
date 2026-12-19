#include "ContextDialog.h"

#include "core/translate/ContextMeanings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

QLabel* wrapped(const QString& text, const char* testId, bool muted = false)
{
    auto* l = new QLabel(text);
    l->setWordWrap(true);
    l->setProperty("testId", testId);
    if (muted) l->setObjectName(QStringLiteral("Muted"));
    return l;
}

}  // namespace

ContextDialog::ContextDialog(core::ContextMeanings* pass, const QString& folder, bool interactive, QWidget* parent)
    : QDialog(parent), m_pass(pass), m_folder(folder), m_interactive(interactive)
{
    setWindowTitle(tr("Redefine in Context"));
    resize(860, 600);
    auto* lay = new QVBoxLayout(this);
    lay->setSpacing(10);
    lay->addWidget(wrapped(tr("Every sentence each word in your Word List was read in goes to Gemini Flash, which says what the word "
                              "means in that sentence. A meaning a word doesn't have yet is added to its meanings, so each word ends with "
                              "its distinct meanings; the one shown becomes the meaning in its own sentence (unless you chose it). Each "
                              "sentence's translation is kept with it. Sentences asked once aren't asked again."),
                           "contextIntro"));
    lay->addWidget(wrapped(tr("Try 20 Words first: they are asked, nothing is changed, and below you see each word's meanings before "
                              "and after. A run makes a copy of the library first, and keeps each word as it was in an undo list."),
                           "contextSafety", true));
    m_counts = wrapped(QString(), "contextCounts");
    lay->addWidget(m_counts);
    m_bar = new QProgressBar;
    m_bar->setProperty("testId", "contextProgress");
    m_bar->setTextVisible(true);
    lay->addWidget(m_bar);
    m_status = wrapped(QString(), "contextStatus", true);
    lay->addWidget(m_status);
    // The daily limit reached: said plainly, in the warning box of the Kindle import.
    m_limit = wrapped(QString(), "contextLimit");
    m_limit->setObjectName(QStringLiteral("Warning"));
    m_limit->setStyleSheet(QStringLiteral("QLabel#Warning { border: 1px solid #c98a2e; border-radius: 6px; padding: 8px 10px; }"));
    m_limit->setTextFormat(Qt::RichText);
    m_limit->hide();
    lay->addWidget(m_limit);
    m_table = new QTreeWidget;
    m_table->setProperty("testId", "contextChanges");
    m_table->setHeaderLabels({tr("Word"), tr("Meanings Before"), tr("Meanings After"), tr("In Its Sentences")});
    m_table->setRootIsDecorated(false);
    m_table->setWordWrap(true);
    m_table->header()->setStretchLastSection(true);
    m_table->setColumnWidth(0, 120);
    m_table->setColumnWidth(1, 200);
    m_table->setColumnWidth(2, 200);
    lay->addWidget(m_table, 1);
    auto* buttons = new QHBoxLayout;
    auto button = [&](const QString& text, const char* id) {
        auto* b = new QPushButton(text);
        b->setProperty("testId", id);
        buttons->addWidget(b);
        return b;
    };
    m_trial = button(tr("Try 20 Words"), "contextTrial");
    m_start = button(tr("Start"), "contextStart");
    m_start->setObjectName(QStringLiteral("Primary"));
    m_stop = button(tr("Stop"), "contextStop");
    m_undo = button(tr("Undo Last Run…"), "contextUndo");
    m_undo->setToolTip(tr("Puts back every word the last run (or Remove Unused Meanings) changed, as it was before"));
    // The meanings a word had before its sentences were asked that none of them uses (the owner's choice, 2026-12-10).
    m_unused = button(tr("Remove Unused Meanings…"), "contextUnused");
    m_unused->setToolTip(tr("Takes away the other meanings no sentence of the word uses, for the words whose sentences were "
                            "all asked. The meaning shown stays. The words are listed first."));
    buttons->addStretch(1);
    QPushButton* close = button(tr("Close"), "contextClose");
    close->setToolTip(tr("A run goes on while Biblioglot is open"));
    lay->addLayout(buttons);
    connect(m_trial, &QPushButton::clicked, this, &ContextDialog::startTrial);
    connect(m_start, &QPushButton::clicked, this, &ContextDialog::startRun);
    connect(m_stop, &QPushButton::clicked, m_pass, &core::ContextMeanings::stop);
    connect(m_undo, &QPushButton::clicked, this, &ContextDialog::undoLastRun);
    connect(m_unused, &QPushButton::clicked, this, &ContextDialog::removeUnused);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_pass, &core::ContextMeanings::progress, this, [this] {
        update();
        showChanges();
        if (!m_pass->isTrial()) emit wordsChanged();
    });
    connect(m_pass, &core::ContextMeanings::finished, this, [this](bool, const QString&) {
        update();
        showChanges();
        if (!m_pass->isTrial()) {
            emit wordsChanged();
            count();
        }
    });
    update();
    showChanges();
    QTimer::singleShot(0, this, &ContextDialog::count);
}

void ContextDialog::count()
{
    if (m_pass->isRunning()) return;   // the run says how far it is
    m_counts->setText(tr("Counting the sentences (reading the places' sentences from your books)…"));
    const QList<core::ContextMeanings::Word> left = m_pass->collect();
    int sentences = 0;
    for (const auto& w : left) sentences += int(w.sentences.size());
    const int questions = (sentences + core::ContextMeanings::kSentencesPerQuestion - 1) / core::ContextMeanings::kSentencesPerQuestion;
    // About 17 s an answer, two on their way at a time (measured 2026-12-10).
    // About half a second a sentence, two questions on their way at a time (measured 2026-12-10 and 12).
    const int minutes = qMax(1, int(sentences * core::ContextMeanings::kSecondsPerSentence / core::ContextMeanings::kAtOnce / 60 + 0.99));
    auto counted = [](int n, const QString& one, const QString& many) { return QStringLiteral("%1 %2").arg(QLocale().toString(n), n == 1 ? one : many); };
    QString text = left.isEmpty() ? tr("Every word is defined in context already.")
                                  : tr("Left: %1, %2: about %3 to Gemini Flash, about %4 while Google isn't busy.")
                                        .arg(counted(int(left.size()), tr("word"), tr("words")), counted(sentences, tr("sentence"), tr("sentences")),
                                             counted(questions, tr("question"), tr("questions")), counted(minutes, tr("minute"), tr("minutes")));
    if (m_pass->unreadable() > 0)
        text += QLatin1Char(' ') + tr("%1 places are left out: their book isn't in the library, or the place isn't in its text.")
                                       .arg(QLocale().toString(m_pass->unreadable()));
    m_counts->setText(text);
    m_start->setEnabled(!left.isEmpty() && !m_pass->isRunning());
    m_trial->setEnabled(!left.isEmpty() && !m_pass->isRunning());
    m_wordsLeft = int(left.size());
    m_questionsLeft = questions;
    showLimit();
}

void ContextDialog::showLimit()
{
    const bool limit = !m_pass->isRunning() && !m_pass->limitMessage().isEmpty() && !m_limitAside && m_pass->hasKey();
    m_limit->setVisible(limit);
    m_status->setVisible(!limit);
    if (!limit) return;
    QString text = m_pass->limitMessage();
    // A run: about how many more days the words left take (with the counts above).
    const int perDay = m_pass->limitPerDay();
    if (perDay > 0 && !m_pass->isTrial() && !m_pass->isAuto() && m_questionsLeft > 0) {
        const int days = (m_questionsLeft + perDay - 1) / perDay;
        const QString words = QLocale().toString(m_wordsLeft);
        text += QLatin1Char(' ') + (m_wordsLeft == 1 ? tr("At %1 questions a day, the 1 word left takes one more day.").arg(perDay)
                                    : days == 1      ? tr("At %1 questions a day, the %2 words left take one more day.").arg(perDay).arg(words)
                                                     : tr("At %1 questions a day, the %2 words left take about %3 more days.").arg(perDay).arg(words).arg(days));
    }
    m_limit->setText(QStringLiteral("<b>⚠ %1</b><br>%2").arg(tr("Daily Limit Reached").toHtmlEscaped(), text.toHtmlEscaped()));
}

void ContextDialog::update()
{
    const bool running = m_pass->isRunning();
    // Stopping: waiting for the answers already on their way (saved if whole); Stop again does nothing more. A run that
    // reached the daily limit has stopped: nothing to stop (the owner's choice, 2026-12-18).
    m_stop->setEnabled(running && !m_pass->isStopping());
    m_stop->setText(m_pass->isStopping() ? tr("Stopping…") : tr("Stop"));
    m_trial->setEnabled(!running);
    m_start->setEnabled(!running);
    m_undo->setEnabled(!running && !lastUndoFile().isEmpty());
    m_unused->setEnabled(!running);
    m_bar->setRange(0, qMax(1, m_pass->totalWords()));
    m_bar->setValue(m_pass->doneWords());
    m_bar->setFormat(m_pass->totalWords() ? tr("%1 of %2 words").arg(m_pass->doneWords()).arg(m_pass->totalWords()) : QString());
    if (!m_pass->hasKey()) m_status->setText(tr("No Gemini key is saved: add one in Settings > Translation."));
    else m_status->setText(m_pass->status());
    showLimit();
}

void ContextDialog::showChanges()
{
    // The words changed (a trial: that would change), the latest first.
    const QList<core::ContextMeanings::Change> changes = m_pass->changes();
    if (m_showingUnused) {
        // Back from the meanings to take away: a run's changes again.
        m_showingUnused = false;
        m_table->setHeaderLabels({tr("Word"), tr("Meanings Before"), tr("Meanings After"), tr("In Its Sentences")});
        m_table->clear();
    }
    if (m_table->topLevelItemCount() == int(changes.size())) return;
    m_table->clear();
    for (int i = int(changes.size()) - 1; i >= 0; --i) {
        const auto& c = changes[i];
        QStringList before{c.shownBefore}, after{c.shownAfter};
        before += c.othersBefore;
        after += c.othersAfter;
        auto* it = new QTreeWidgetItem(m_table, {c.word, before.join(QStringLiteral(" · ")), after.join(QStringLiteral(" · ")),
                                                 c.inSentences.join(QLatin1Char('\n'))});
        it->setData(0, Qt::UserRole, c.wordId);
        for (int col = 1; col < 4; ++col) it->setToolTip(col, it->text(col));
    }
}

void ContextDialog::startTrial()
{
    m_limitAside = false;
    m_table->clear();
    m_pass->startTrial();
    update();
}

void ContextDialog::startRun()
{
    if (m_interactive &&
        QMessageBox::question(this, tr("Redefine in Context"),
                              tr("Redefine your Word List in context with Gemini Flash? A copy of the library is saved first, and each "
                                 "word as it was goes to an undo list (Undo Last Run).")) != QMessageBox::Yes)
        return;
    m_limitAside = false;
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QDir().mkpath(m_folder);
    m_pass->setUndoFile(QDir(m_folder).filePath(QStringLiteral("context-undo-%1.jsonl").arg(stamp)));
    m_pass->setBackupFile(QDir(m_folder).filePath(QStringLiteral("library-before-context-%1.sqlite").arg(stamp)));
    m_table->clear();
    m_pass->start();
    update();
}

void ContextDialog::removeUnused()
{
    if (m_pass->isRunning()) return;
    m_limitAside = true;   // what this does shows in the status line
    showLimit();
    m_status->setText(tr("Looking for meanings no sentence uses…"));
    const QList<core::ContextMeanings::Unused> words = m_pass->unusedMeanings();
    // The table lists them first: each word's meanings now and after, and the ones taken away.
    m_showingUnused = true;
    m_table->clear();
    m_table->setHeaderLabels({tr("Word"), tr("Meanings Now"), tr("Meanings After"), tr("Taken Away")});
    int meanings = 0;
    for (const auto& u : words) {
        meanings += int(u.removed.size());
        QStringList now{u.shown}, after{u.shown};
        now += u.before;
        after += u.after;
        auto* it = new QTreeWidgetItem(m_table, {u.word, now.join(QStringLiteral(" · ")), after.join(QStringLiteral(" · ")),
                                                 u.removed.join(QStringLiteral(" · "))});
        it->setData(0, Qt::UserRole, u.wordId);
        for (int col = 1; col < 4; ++col) it->setToolTip(col, it->text(col));
    }
    if (words.isEmpty()) {
        m_status->setText(tr("No word has a meaning its sentences don't use. Only words whose sentences were all asked are "
                             "looked at."));
        return;
    }
    auto counted = [](int n, const QString& one, const QString& many) { return QStringLiteral("%1 %2").arg(QLocale().toString(n), n == 1 ? one : many); };
    const QString what = tr("%1 from %2").arg(counted(meanings, tr("meaning"), tr("meanings")), counted(int(words.size()), tr("word"), tr("words")));
    m_status->setText(tr("Would take away %1 (listed below).").arg(what));
    if (m_interactive &&
        QMessageBox::question(this, tr("Remove Unused Meanings"),
                              tr("Take away %1? A copy of the library is saved first, and each word as it was goes to an undo "
                                 "list (Undo Last Run).").arg(what)) != QMessageBox::Yes) {
        m_status->setText(tr("Nothing was taken away."));
        return;
    }
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QDir().mkpath(m_folder);
    const int n = m_pass->removeUnused(words, QDir(m_folder).filePath(QStringLiteral("context-undo-%1.jsonl").arg(stamp)),
                                       QDir(m_folder).filePath(QStringLiteral("library-before-cleanup-%1.sqlite").arg(stamp)));
    if (n < 0) {
        m_status->setText(tr("Couldn't copy the library first, so nothing was changed."));
        return;
    }
    emit wordsChanged();
    update();
    if (n < int(words.size()))
        m_status->setText(tr("Took away the unused meanings of %1 of %2 words; the others couldn't be changed. Undo Last Run puts "
                             "them back.").arg(n).arg(words.size()));
    else
        m_status->setText(tr("Took away %1. Undo Last Run puts them back.").arg(what));
}

QString ContextDialog::lastUndoFile() const
{
    const QStringList files = QDir(m_folder).entryList({QStringLiteral("context-undo-*.jsonl")}, QDir::Files, QDir::Name);
    return files.isEmpty() ? QString() : QDir(m_folder).filePath(files.last());
}

void ContextDialog::undoLastRun()
{
    const QString file = lastUndoFile();
    if (file.isEmpty() || m_pass->isRunning()) return;
    if (m_interactive &&
        QMessageBox::question(this, tr("Undo Last Run"), tr("Put back every word the last run changed, as it was before?")) != QMessageBox::Yes)
        return;
    m_limitAside = true;   // what this does shows in the status line
    const int n = m_pass->undo(file);
    // Kept, renamed: never undone twice.
    QFile::rename(file, file + QStringLiteral(".undone"));
    m_status->setText(tr("%1 words put back as they were.").arg(QLocale().toString(n)));
    emit wordsChanged();
    update();
    count();
    m_status->setText(tr("%1 words put back as they were.").arg(QLocale().toString(n)));
}
