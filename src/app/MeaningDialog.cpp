#include "MeaningDialog.h"

#include "core/translate/MeaningLookups.h"
#include "core/translate/OfflineDictionary.h"
#include "core/translate/OfflineTranslator.h"

#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

constexpr int kSourceRole = Qt::UserRole;        // a meaning's source key ("saved", or the engine's name)
constexpr int kLabelRole = Qt::UserRole + 1;     // a source's label, without "Asking…"
constexpr int kMeaningRole = Qt::UserRole + 2;   // true on a meaning (not a source, not a status line)
constexpr int kAskingRole = Qt::UserRole + 3;    // a source still asking
constexpr int kGroupRole = Qt::UserRole + 4;     // true on a source's line (the group's name)
const QString kSaved = QStringLiteral("saved");

}  // namespace

MeaningDialog::MeaningDialog(const core::WordEntry& word, core::TranslationService* service, bool offlineOnly, QWidget* parent)
    : QDialog(parent), m_word(word)
{
    setWindowTitle(tr("Change Meaning"));
    resize(540, 580);
    auto* lay = new QVBoxLayout(this);
    lay->setSpacing(8);

    // The word, how it was read and its sentence: which meaning fits.
    auto* head = new QLabel(word.headword());
    QFont big = head->font();
    big.setPixelSize(22);
    big.setWeight(QFont::DemiBold);
    head->setFont(big);
    head->setWordWrap(true);
    head->setTextInteractionFlags(Qt::TextSelectableByMouse);
    head->setProperty("testId", "meaningWord");
    lay->addWidget(head);
    QStringList about;
    if (word.text != word.headword()) about << tr("As read: %1").arg(word.text);
    if (!word.partOfSpeech.isEmpty()) about << word.partOfSpeech;
    QString sentence = word.sentence.simplified();
    if (sentence.size() > 240) sentence = sentence.left(238).trimmed() + QStringLiteral("…");
    if (!sentence.isEmpty() && sentence != word.text) about << QStringLiteral("«%1»").arg(sentence);
    auto* context = new QLabel(about.join(QLatin1Char('\n')));
    context->setObjectName(QStringLiteral("Muted"));
    context->setWordWrap(true);
    context->setTextInteractionFlags(Qt::TextSelectableByMouse);
    context->setVisible(!about.isEmpty());
    lay->addWidget(context);

    auto* typeLabel = new QLabel(tr("Meaning"));
    typeLabel->setObjectName(QStringLiteral("Muted"));
    lay->addSpacing(4);
    lay->addWidget(typeLabel);
    m_edit = new QLineEdit(word.translation);
    m_edit->setPlaceholderText(tr("Type a Meaning, or Choose One Below"));
    m_edit->setProperty("testId", "meaningEdit");
    m_edit->setClearButtonEnabled(true);
    typeLabel->setBuddy(m_edit);
    lay->addWidget(m_edit);

    auto* chooseLabel = new QLabel(tr("Meanings From Your Word List and the Translation Engines"));
    chooseLabel->setObjectName(QStringLiteral("Muted"));
    chooseLabel->setWordWrap(true);
    lay->addSpacing(4);
    lay->addWidget(chooseLabel);
    m_tree = new QTreeWidget;
    m_tree->setProperty("testId", "meaningChoices");
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);   // each group's arrow: folded or not
    m_tree->setExpandsOnDoubleClick(false);   // a click on the name already does it
    m_tree->setIndentation(18);
    m_tree->setUniformRowHeights(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setToolTip(tr("Click a meaning to put it in the box; double-click to save it at once."));
    chooseLabel->setBuddy(m_tree);
    lay->addWidget(m_tree, 1);
    auto* note = new QLabel(tr("Engines that are off or not set up aren't asked (Settings > Translation)."));
    note->setObjectName(QStringLiteral("Muted"));
    note->setStyleSheet(QStringLiteral("font-size: 12px;"));
    note->setWordWrap(true);
    lay->addWidget(note);

    auto* buttons = new QDialogButtonBox;
    m_save = buttons->addButton(tr("Save"), QDialogButtonBox::AcceptRole);
    m_save->setProperty("testId", "meaningSave");
    m_save->setDefault(true);
    QPushButton* cancel = buttons->addButton(QDialogButtonBox::Cancel);
    cancel->setText(tr("Cancel"));
    lay->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        if (meaning().isEmpty()) return;
        emit meaningChosen(m_word.id, meaning(), moreMeanings());
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_edit, &QLineEdit::textChanged, this, [this] { m_save->setEnabled(!meaning().isEmpty()); });
    connect(m_edit, &QLineEdit::textEdited, this, [this] { m_chosenSource.clear(); });
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* it) {
        if (!it || !it->data(0, kMeaningRole).toBool()) return;
        m_chosenSource = it->data(0, kSourceRole).toString();
        m_edit->setText(it->text(0));
    });
    // A group folded or unfolded (its arrow, or a click on its name): kept, and its name says how many it holds.
    auto folded = [this](QTreeWidgetItem* g, bool on) {
        if (!g || !g->data(0, kGroupRole).toBool()) return;
        const QString key = g->data(0, kSourceRole).toString();
        if (on == m_folded.contains(key)) return updateGroupText(g);
        if (on) m_folded.insert(key);
        else m_folded.remove(key);
        updateGroupText(g);
        emit foldedGroupsChanged(foldedGroups());
    };
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [folded](QTreeWidgetItem* g) { folded(g, true); });
    connect(m_tree, &QTreeWidget::itemExpanded, this, [folded](QTreeWidgetItem* g) { folded(g, false); });
    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it) {
        if (it && it->data(0, kGroupRole).toBool()) {
            it->setExpanded(!it->isExpanded());
            return;
        }
        // A meaning clicked again after typing: back in the box.
        if (!it || !it->data(0, kMeaningRole).toBool()) return;
        m_chosenSource = it->data(0, kSourceRole).toString();
        m_edit->setText(it->text(0));
    });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this, buttons](QTreeWidgetItem* it) {
        if (!it || !it->data(0, kMeaningRole).toBool()) return;
        m_chosenSource = it->data(0, kSourceRole).toString();
        m_edit->setText(it->text(0));
        emit buttons->accepted();
    });

    m_lookups = new core::MeaningChoices(service, this);
    connect(m_lookups, &core::MeaningChoices::changed, this, &MeaningDialog::fill);
    m_lookups->ask(word, offlineOnly);
    fill();
    m_save->setEnabled(!meaning().isEmpty());
    m_edit->selectAll();
    m_edit->setFocus();
}

QString MeaningDialog::sourceLabel(const QString& engine) const
{
    if (engine == kSaved) return tr("Your Word List");
    if (engine == core::OfflineDictionary::providerName()) return tr("Offline Dictionary");
    if (engine == core::OfflineTranslator::tr("Offline translator")) return tr("Offline Translator");
    return engine;
}

void MeaningDialog::fill()
{
    // Built again as answers come in, the meaning chosen staying chosen.
    QString keptSource, keptText;
    if (QTreeWidgetItem* c = m_tree->currentItem(); c && c->data(0, kMeaningRole).toBool()) {
        keptSource = c->data(0, kSourceRole).toString();
        keptText = c->text(0);
    }
    const QSignalBlocker quiet(m_tree);
    m_tree->clear();
    QTreeWidgetItem* restore = nullptr;
    auto group = [this](const QString& key, const QString& label, bool asking) {
        auto* g = new QTreeWidgetItem(m_tree, {label});
        g->setData(0, kSourceRole, key);
        g->setData(0, kLabelRole, label);
        g->setData(0, kAskingRole, asking);
        g->setData(0, kGroupRole, true);
        g->setFlags(Qt::ItemIsEnabled);
        g->setToolTip(0, tr("Click to fold or unfold this list"));
        QFont f = m_tree->font();
        f.setWeight(QFont::DemiBold);
        g->setFont(0, f);
        return g;
    };
    auto meaningItem = [&](QTreeWidgetItem* g, const QString& key, const QString& text, bool shownNow) {
        auto* it = new QTreeWidgetItem(g, {text});
        it->setData(0, kSourceRole, key);
        it->setData(0, kMeaningRole, true);
        it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        if (shownNow) {
            it->setToolTip(0, tr("The meaning shown now"));
            QFont f = m_tree->font();
            f.setWeight(QFont::DemiBold);
            it->setFont(0, f);
        }
        if (key == keptSource && text == keptText) restore = it;
    };
    auto statusItem = [this](QTreeWidgetItem* g, const QString& text) {
        auto* it = new QTreeWidgetItem(g, {text});
        it->setFlags(Qt::NoItemFlags);
        QFont f = m_tree->font();
        f.setItalic(true);
        it->setFont(0, f);
    };
    // The word's own meanings: the one shown, then its others.
    QStringList own;
    if (!m_word.translation.trimmed().isEmpty()) own << m_word.translation.simplified();
    for (const QString& a : m_word.alternatives)
        if (!a.trimmed().isEmpty() && !own.contains(a.simplified())) own << a.simplified();
    QTreeWidgetItem* saved = group(kSaved, sourceLabel(kSaved), false);
    for (const QString& m : std::as_const(own)) meaningItem(saved, kSaved, m, m == m_word.translation.simplified());
    if (own.isEmpty()) statusItem(saved, tr("No meaning saved yet."));
    for (const core::MeaningSource& s : m_lookups->sources()) {
        QTreeWidgetItem* g = group(s.engine, sourceLabel(s.engine), s.asking);
        for (const QString& m : s.meanings) meaningItem(g, s.engine, m, false);
        if (s.asking) statusItem(g, tr("Asking…"));
        else if (s.meanings.isEmpty()) statusItem(g, s.why);
    }
    if (m_lookups->sources().isEmpty()) {
        QTreeWidgetItem* g = group(QString(), tr("Translation Engines"), false);
        statusItem(g, tr("No translation engine is on (Settings > Translation)."));
    }
    // Each group folded or not as it was left (the signals are held while the list is made).
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* g = m_tree->topLevelItem(i);
        g->setExpanded(!m_folded.contains(g->data(0, kSourceRole).toString()));
        updateGroupText(g);
    }
    if (restore) {
        m_tree->setCurrentItem(restore);
        restore->setSelected(true);
    }
}

void MeaningDialog::updateGroupText(QTreeWidgetItem* g)
{
    // "Gemini", "Gemini · Asking…"; folded, how many it holds: "Gemini (5)".
    const QString label = g->data(0, kLabelRole).toString();
    QString text = g->data(0, kAskingRole).toBool() ? tr("%1 · Asking…").arg(label) : label;
    int meanings = 0;
    for (int j = 0; j < g->childCount(); ++j) meanings += g->child(j)->data(0, kMeaningRole).toBool() ? 1 : 0;
    if (!g->isExpanded() && meanings > 0) text = tr("%1 (%2)").arg(text).arg(meanings);
    g->setText(0, text);
}

void MeaningDialog::setFoldedGroups(const QStringList& keys)
{
    m_folded = QSet<QString>(keys.begin(), keys.end());
    fill();
}

QStringList MeaningDialog::foldedGroups() const
{
    QStringList out(m_folded.begin(), m_folded.end());
    out.sort();
    return out;
}

void MeaningDialog::toggleGroup(const QString& label)
{
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        if (QTreeWidgetItem* g = m_tree->topLevelItem(i); g->data(0, kLabelRole).toString() == label) {
            emit m_tree->itemClicked(g, 0);
            return;
        }
}

QString MeaningDialog::meaning() const { return m_edit->text().simplified(); }

QStringList MeaningDialog::moreMeanings() const
{
    // The meanings of the engine the one in the box came from (the one clicked first, else any that gave it).
    const QString chosen = meaning();
    if (chosen.isEmpty()) return {};
    auto from = [&](const core::MeaningSource& s) {
        QStringList out = s.meanings;
        out.removeAll(chosen);
        return out;
    };
    for (const core::MeaningSource& s : m_lookups->sources())
        if (s.engine == m_chosenSource && s.meanings.contains(chosen)) return from(s);
    if (m_chosenSource == kSaved) return {};
    for (const core::MeaningSource& s : m_lookups->sources())
        if (s.meanings.contains(chosen)) return from(s);
    return {};
}

QStringList MeaningDialog::offered() const
{
    QStringList out;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        const QTreeWidgetItem* g = m_tree->topLevelItem(i);
        for (int j = 0; j < g->childCount(); ++j)
            if (g->child(j)->data(0, kMeaningRole).toBool()) out << g->data(0, kLabelRole).toString() + QStringLiteral(": ") + g->child(j)->text(0);
    }
    return out;
}

void MeaningDialog::choose(const QString& source, const QString& meaning)
{
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* g = m_tree->topLevelItem(i);
        if (g->data(0, kLabelRole).toString() != source) continue;
        for (int j = 0; j < g->childCount(); ++j)
            if (g->child(j)->data(0, kMeaningRole).toBool() && g->child(j)->text(0) == meaning) {
                m_tree->setCurrentItem(g->child(j));
                emit m_tree->itemClicked(g->child(j), 0);
                return;
            }
    }
}

bool MeaningDialog::asking() const { return m_lookups->asking(); }
