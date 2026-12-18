// The read-aloud settings inside the translation pop-up and the Dictionary card (the owner's request, 2026-12-06: "when
// I click the listen out loud button, I want to have the listen out loud settings available in the translation card"):
// the speed, the volume and the voice for the book's language, and Read Words Aloud When Translated (the owner's request,
// 2026-12-16: an option to turn it off "near the existing settings ... such as the volume and the speed"). The same
// settings as Settings > Audio.
#pragma once

#include <QLocale>
#include <QWidget>

#include <functional>

struct Settings;
class QCheckBox;
class QComboBox;
class QLabel;
class QSlider;

class VoiceOptions : public QWidget {
    Q_OBJECT
public:
    struct Voice {
        QString name;
        QLocale locale;
    };
    // Which automatic reading its check box turns on and off: a word translated while reading (Read Words Aloud When
    // Translated), or a flashcard's word (Read Words Aloud on the Cards; the owner's request, 2026-12-16: "make it the
    // same UI settings as while reading for the voice stuff").
    enum class Reads { Translated, Cards };
    VoiceOptions(Settings& settings, std::function<QList<Voice>()> voices, QWidget* parent = nullptr, Reads reads = Reads::Translated);
    // The language whose voice is chosen here ("es"); the settings shown again.
    void setLanguage(const QString& language);
    QString language() const { return m_language; }

signals:
    void changed();   // a setting changed: save the settings

private:
    void fill();
    Settings& m_settings;
    std::function<QList<Voice>()> m_voices;
    QString m_language;
    QSlider* m_rate;
    QSlider* m_volume;
    QLabel* m_rateLabel;
    QLabel* m_volumeLabel;
    QLabel* m_voiceLabel;
    QComboBox* m_voice;
    QCheckBox* m_readAloud;   // Read Words Aloud When Translated, or on the Cards
    Reads m_reads;
};
