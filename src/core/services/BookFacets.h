// The filters beside a long list of books (Add Books From Library; the owner's request, 2026-12-29: "this needs more
// filtering options, i dont want to add ALL the books to the collection"): entries in groups ("Spanish" in Language,
// "Novels" in Topic), each one off, shown only, or left out. Within a group one of those shown is enough; every group with
// something chosen has to agree. While a list is gone through, each entry's books are counted: how many there would be with
// it, going by what is typed and by the other groups.
#pragma once

#include <QHash>
#include <QList>

namespace core {

class BookFacets {
public:
    enum Choice { Off, Only, Without };
    static constexpr int kGroups = 8;

    int addEntry(int group);                               // its number: 0, 1, 2...
    void addBook(int id, const QList<int>& entries);
    void clearBooks();                                     // the entries and what is chosen stay
    int entries() const { return int(m_group.size()); }

    void choose(int entry, Choice c);
    Choice choice(int entry) const { return m_choice.value(entry, Off); }
    void clearChoices();
    bool anyChosen() const;

    // Going through a list: begin(), then take() for each of its books, which says whether it is shown.
    void begin();
    bool take(int id);
    int count(int entry) const { return m_count.value(entry); }

private:
    QList<int> m_group;                                    // of each entry
    QList<Choice> m_choice;
    QList<int> m_count;
    int m_only[kGroups] = {};                              // entries chosen "only" in each group
    QHash<int, qsizetype> m_at;                            // book -> its place in m_list
    QList<quint16> m_list;                                 // for each book: how many entries, then those
};

}  // namespace core
