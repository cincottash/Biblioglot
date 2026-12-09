// A word's meanings as each translation engine gives them, and meanings found for the words that have none.
// - MeaningChoices: Change Meaning in the Word List (the owner's request, 2026-12-08: "either manually type the meaning
//   in or use one of the dictionary definitions ... the AI definition, or the Gemini definition, or the local built-in
//   dictionary definition"). Every engine set up is asked by name, Gemini too when it is kept for Explain This Sentence.
// - MeaningFinder: Find Missing Meanings (the same day: "some of the meanings in my word list are still empty"). Each
//   word with no meaning is looked up as a lookup would be (the engines in their order), one at a time.
#pragma once

#include "Translation.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>

#include <functional>

namespace core {

class TranslationService;
class WordLog;
struct WordEntry;

// One engine's answer for a word.
struct MeaningSource {
    QString engine;            // the engine's name, as the service knows it ("Gemini", "Offline dictionary")
    bool asking = true;        // no answer yet
    QStringList meanings;      // its meaning first, then its other meanings; empty when it had none
    QString why;               // no meanings: what happened ("Not found", "busy at the moment, …")
};

class MeaningChoices : public QObject {
    Q_OBJECT
public:
    explicit MeaningChoices(TranslationService* service, QObject* parent = nullptr);
    // Asks every engine set up now but the Word List itself. `offlineOnly`: the word's book is kept offline (Keep This
    // Book Offline), so the engines that send text online aren't asked (each says why).
    void ask(const WordEntry& word, bool offlineOnly);
    const QList<MeaningSource>& sources() const { return m_sources; }
    bool asking() const;
    // What was asked: the word's dictionary form, and its sentence when the form is in it.
    static TranslationRequest requestFor(const WordEntry& word);

signals:
    void changed();

private:
    TranslationService* m_service;
    QHash<int, int> m_ids;      // lookup id -> its source
    QList<MeaningSource> m_sources;
};

class MeaningFinder : public QObject {
    Q_OBJECT
public:
    MeaningFinder(TranslationService* service, WordLog* log, QObject* parent = nullptr);
    // Keep This Book Offline, by book id: its words aren't sent online.
    std::function<bool(int bookId)> bookOffline;
    // Starts with every word that has no meaning (WordLog::wordsWithoutMeaning); returns how many. Not while running.
    int start();
    void stop();   // the word being looked up is left as it is
    bool running() const { return m_running; }
    int done() const { return m_at; }
    int total() const { return int(m_ids.size()); }
    int filled() const { return m_filled; }

signals:
    void progress();
    void finished();

private:
    void next();
    TranslationService* m_service;
    WordLog* m_log;
    QList<int> m_ids;
    int m_at = 0;
    int m_filled = 0;
    int m_lookup = 0;
    bool m_running = false;
};

}  // namespace core
