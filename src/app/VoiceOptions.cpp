#include "VoiceOptions.h"

#include "Settings.h"

#include "core/translate/LanguagePacks.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>

#include <cmath>

namespace {

QString rateText(int pct)
{
    if (pct == 0) return VoiceOptions::tr("Normal");
    return pct > 0 ? VoiceOptions::tr("%1% Faster").arg(pct) : VoiceOptions::tr("%1% Slower").arg(-pct);
}

QString languageKeyOf(const QLocale& l) { return QLocale::languageToCode(l.language(), QLocale::ISO639Part1); }

}  // namespace

VoiceOptions::VoiceOptions(Settings& settings, std::function<QList<Voice>()> voices, QWidget* parent, Reads reads)
    : QWidget(parent), m_settings(settings), m_voices(std::move(voices)), m_reads(reads)
{
    setProperty("testId", "voiceOptions");
    auto* grid = new QGridLayout(this);
    grid->setContentsMargins(0, 2, 0, 4);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(6);
    auto slider = [&](int row, const QString& name, int min, int max, const char* id, QSlider*& s, QLabel*& value) {
        auto* l = new QLabel(name);
        l->setObjectName(QStringLiteral("Muted"));
        grid->addWidget(l, row, 0);
        s = new QSlider(Qt::Horizontal);
        s->setRange(min, max);
        s->setSingleStep(10);
        s->setPageStep(10);
        s->setFocusPolicy(Qt::NoFocus);
        s->setProperty("testId", id);
        grid->addWidget(s, row, 1);
        value = new QLabel;
        value->setObjectName(QStringLiteral("Muted"));
        value->setMinimumWidth(fontMetrics().horizontalAdvance(tr("%1% Slower").arg(100)) + 4);
        value->setProperty("testId", QByteArray(id) + "Label");
        grid->addWidget(value, row, 2);
    };
    slider(0, tr("Speed"), -100, 100, "voSpeed", m_rate, m_rateLabel);
    slider(1, tr("Volume"), 0, 100, "voVolume", m_volume, m_volumeLabel);
    m_volume->setSingleStep(1);   // a step of 1 % (the owner's request, 2026-12-16; it was 10)
    m_voiceLabel = new QLabel(tr("Voice"));
    m_voiceLabel->setObjectName(QStringLiteral("Muted"));
    grid->addWidget(m_voiceLabel, 2, 0);
    m_voice = new QComboBox;
    m_voice->setFocusPolicy(Qt::NoFocus);
    m_voice->setProperty("testId", "voVoice");
    grid->addWidget(m_voice, 2, 1, 1, 2);
    const bool cards = m_reads == Reads::Cards;
    m_readAloud = new QCheckBox(cards ? tr("Read Words Aloud on the Cards") : tr("Read Words Aloud When Translated"));
    m_readAloud->setToolTip(cards ? tr("A card's word in the book's language is read aloud as its side of the card shows.")
                                  : tr("A word, or a phrase of up to four, is read aloud in the book's language when it is translated or "
                                       "looked up in the dictionary. Passages aren't."));
    m_readAloud->setFocusPolicy(Qt::NoFocus);
    m_readAloud->setProperty("testId", "voReadAloud");
    grid->addWidget(m_readAloud, 3, 0, 1, 3);
    grid->setColumnStretch(1, 1);

    connect(m_readAloud, &QCheckBox::toggled, this, [this](bool on) {
        bool& setting = m_reads == Reads::Cards ? m_settings.readCardsAloud : m_settings.readWordsAloud;
        if (on == setting) return;
        setting = on;
        emit changed();
    });
    connect(m_rate, &QSlider::valueChanged, this, [this](int v) {
        const int pct = qBound(-100, int(std::lround(v / 10.0)) * 10, 100);
        if (pct == m_settings.speechRatePct) return;
        m_settings.speechRatePct = pct;
        m_rateLabel->setText(rateText(pct));
        emit changed();
    });
    connect(m_volume, &QSlider::valueChanged, this, [this](int v) {
        const int pct = qBound(0, v, 100);
        if (pct == m_settings.speechVolumePct) return;
        m_settings.speechVolumePct = pct;
        m_volumeLabel->setText(QStringLiteral("%1%").arg(pct));
        emit changed();
    });
    connect(m_voice, &QComboBox::currentIndexChanged, this, [this] {
        if (m_language.isEmpty()) return;
        const QString voice = m_voice->currentData().toString();
        QStringList keep;
        for (const QString& s : m_settings.speechVoices)
            if (!s.startsWith(m_language + QLatin1Char('='))) keep << s;
        if (!voice.isEmpty()) keep << m_language + QLatin1Char('=') + voice;
        keep.sort();
        if (keep == m_settings.speechVoices) return;
        m_settings.speechVoices = keep;
        emit changed();
    });
    fill();
}

void VoiceOptions::setLanguage(const QString& language)
{
    m_language = language;
    fill();
}

void VoiceOptions::fill()
{
    // The settings as they are now (Settings > Audio may have changed them since).
    const QSignalBlocker b1(m_rate), b2(m_volume), b3(m_voice), b4(m_readAloud);
    m_readAloud->setChecked(m_reads == Reads::Cards ? m_settings.readCardsAloud : m_settings.readWordsAloud);
    m_rate->setValue(m_settings.speechRatePct);
    m_volume->setValue(m_settings.speechVolumePct);
    m_rateLabel->setText(rateText(m_settings.speechRatePct));
    m_volumeLabel->setText(QStringLiteral("%1%").arg(m_settings.speechVolumePct));
    m_voice->clear();
    m_voice->addItem(tr("System's Choice"), QString());
    QString chosen;
    for (const QString& s : m_settings.speechVoices)
        if (s.startsWith(m_language + QLatin1Char('='))) chosen = s.mid(m_language.size() + 1);
    if (m_voices && !m_language.isEmpty())
        for (const Voice& v : m_voices()) {
            if (languageKeyOf(v.locale) != m_language) continue;
            const QString territory = QLocale::territoryToString(v.locale.territory());
            m_voice->addItem(territory.isEmpty() ? v.name : QStringLiteral("%1 (%2)").arg(v.name, territory), v.name);
        }
    m_voice->setCurrentIndex(qMax(0, m_voice->findData(chosen)));
    m_voiceLabel->setText(m_language.isEmpty() ? tr("Voice") : tr("%1 Voice").arg(core::languages::displayTitle(m_language)));
}
