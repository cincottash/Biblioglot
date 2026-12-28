// Translation of selected text: what the reader asks for, what a provider answers, and the interface every
// provider (online service, local AI model, offline dictionary) implements.
#pragma once

#include "DictionaryCard.h"

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace core::languages {
QString readerLanguage();   // LanguagePacks.h
}

namespace core {

struct TranslationRequest {
    // Lookup: the pop-up (a word or a passage). Explain: a sentence's translation with notes on its grammar and
    // idioms. Paragraphs: several paragraphs translated in one go (the bilingual view), in `paragraphs`.
    enum class Kind { Lookup, Explain, Paragraphs };
    Kind kind = Kind::Lookup;
    QString text;       // the selection (Explain: the sentence)
    QString sentence;   // the sentence it appears in (context)
    QString from;       // source language code ("es"), from the book
    QString to = languages::readerLanguage();   // the reader's language (Settings > General > Your Language)
    QStringList paragraphs;   // Paragraphs only
    // Asked of this engine only, by name ("Gemini"): Ask Gemini on an answer from another engine. It answers even
    // when it is kept for Explain This Sentence; no other engine is tried.
    QString onlyProvider;
    // The lookup it belongs to (TranslationService sets it): an engine stops this lookup's question with stop(ticket).
    int ticket = 0;
    // Asked of an engine at its daily limit all the same (the owner's answer to TranslationService::limitQuestion).
    bool overLimit = false;

    bool isWord() const;     // one word (its article aside), so a dictionary entry fits
    QString cacheKey() const;
};

struct TranslationResult {
    QString text;              // the selection, as asked
    QString translation;       // the English meaning, in this sentence
    QStringList alternatives;  // other meanings of a word
    QString partOfSpeech;      // "noun, masculine"
    QString lemma;             // the dictionary form when it differs ("tener" for "tenía")
    QString definition;        // a short definition in the book's language
    QString inSentence;        // the whole sentence in English
    QString note;              // one short remark (an old meaning, an idiom), optional
    QStringList explanation;   // Explain: short notes on the sentence's grammar, idioms and unusual words
    QStringList paragraphs;    // Paragraphs: one translation per paragraph asked, in order
    // A single word: its dictionary entries, as the Dictionary card shows them. `card` is all in the reader's language
    // (but the headwords), `bookCard` all in the book's (its back, behind Flip). Empty when the engine gave none.
    DictionaryCard card;
    DictionaryCard bookCard;
    QString provider;          // shown in the pop-up: "Gemini", "LM Studio", "Offline dictionary"
    bool fromCache = false;
    bool keep = true;          // may be saved as the lasting answer (false for the offline engines' answers)

    bool isEmpty() const { return translation.isEmpty() && definition.isEmpty() && paragraphs.isEmpty(); }
    QJsonObject toJson() const;
    static TranslationResult fromJson(const QJsonObject& o);
};

// Why a provider gave no answer. The service moves on to the next provider for every one of these.
enum class TranslationFailure {
    None,
    NotSetUp,        // no key, switched off, offline-only mode
    Offline,         // no connection / server not running
    DailyLimit,      // the free allowance for today is used up
    RateLimit,       // too many requests this minute
    BadKey,          // the key was refused
    NoModel,         // LM Studio is running but has no model loaded
    NotFound,        // not in the offline dictionary
    Failed,          // anything else (bad answer, server error)
    Busy,            // the service said it was busy, or held the question without answering (every try)
};

QString failureText(TranslationFailure f);

class TranslationProvider : public QObject {
    Q_OBJECT
public:
    using Done = std::function<void(const TranslationResult& result, TranslationFailure failure, const QString& detail)>;
    using QObject::QObject;
    virtual QString name() const = 0;
    virtual bool isSetUp() const = 0;
    // True when the selected text leaves the computer (skipped in offline-only mode).
    virtual bool sendsTextOnline() const { return false; }
    // False when this provider can't take the request at all (another language's dictionary): skipped quietly.
    virtual bool handles(const TranslationRequest&) const { return true; }
    // Whether its answers are kept as the lasting answer for that text (Gemini's and LM Studio's are; the local
    // ones are instant to ask again, and keeping them would block a better answer once online again).
    virtual bool cacheable() const { return true; }
    // False: a miss (nothing found) isn't listed among the reasons when nothing answers (the Word List).
    virtual bool reportsMisses() const { return true; }
    // Calls `done` exactly once, later (never from inside this call); not at all after stop() for its ticket.
    virtual void translate(const TranslationRequest& request, Done done) = 0;
    // Stops the question asked for this ticket (TranslationRequest::ticket), if still on its way (Stop in the pop-up;
    // the owner's request, 2026-12-16): nothing more is sent for it, and its `done` isn't called.
    virtual void stop(int ticket) { Q_UNUSED(ticket); }
};

}  // namespace core
