// Which Spanish a book is written in, Spain's or Latin America's, for its Details (the owner's request, 2026-12-29: "it
// says its language is in Spanish, but I don't know if that's Latin American Spanish or Spain"). Told from its words: the
// files say only "es", and one that said "es-es" was a Latin American translation. Speaking to several people is
// "vosotros habéis" in Spain and "ustedes han" in Latin America, all through a book. No answer where the words don't
// settle it, for other languages, and for old books: until about 1950 "vosotros" was written in Latin America too.
#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

#include <atomic>

namespace core {

class Book;

struct Dialect {
    enum Region { Unknown, Spain, LatinAmerica };
    Region region = Unknown;
    QStringList words;       // what it was told from, as in the book: "vosotros", "habéis", "os"
    int vosotros = 0;        // how often it has "vosotros" or "vosotras"

    QString regionName() const;                             // "Spain", empty when unknown
    QString reason() const;                                 // "From its words: “vosotros”, “habéis”, “os”"
    // "Spanish (Spain)" for a language's name; the name alone when unknown.
    QString named(const QString& language) const;
};

// Goes through a book's text, chapter by chapter.
class DialectWords {
public:
    void add(const QString& text);
    Dialect result() const;

    int count(const QString& word) const { return m_count.value(word); }
    int toSeveral() const { return m_toSeveral; }           // Spain's forms: vosotros, os, sois, habéis, tenéis…
    int voseo() const { return m_voseo; }                   // tenés, querés, podés…
    int oldSpelling() const { return m_old; }               // fué, dió, vió: before the spelling of 1959

private:
    QHash<QString, int> m_count;                            // of the words that tell something
    int m_toSeveral = 0, m_voseo = 0, m_old = 0;
};

// The whole book's, for one in Spanish; unknown for the others and for Project Gutenberg's, which are old. Slow (a few
// tenths of a second): on another thread. `stop` ends it early, with unknown.
Dialect dialectOf(const Book& book, const QString& language, const std::atomic<bool>* stop = nullptr);

}  // namespace core
