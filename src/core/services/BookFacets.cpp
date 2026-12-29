#include "BookFacets.h"

#include <algorithm>

namespace core {

int BookFacets::addEntry(int group)
{
    m_group << qBound(0, group, kGroups - 1);
    m_choice << Off;
    m_count << 0;
    return int(m_group.size()) - 1;
}

void BookFacets::addBook(int id, const QList<int>& entries)
{
    m_at.insert(id, m_list.size());
    m_list << quint16(entries.size());
    for (const int e : entries) m_list << quint16(e);
}

void BookFacets::clearBooks()
{
    m_at.clear();
    m_list.clear();
}

void BookFacets::choose(int entry, Choice c)
{
    if (entry < 0 || entry >= m_group.size() || m_choice.at(entry) == c) return;
    if (m_choice.at(entry) == Only) --m_only[m_group.at(entry)];
    if (c == Only) ++m_only[m_group.at(entry)];
    m_choice[entry] = c;
}

void BookFacets::clearChoices()
{
    for (int e = 0; e < entries(); ++e) choose(e, Off);
}

bool BookFacets::anyChosen() const
{
    return std::any_of(m_choice.cbegin(), m_choice.cend(), [](Choice c) { return c != Off; });
}

void BookFacets::begin() { std::fill(m_count.begin(), m_count.end(), 0); }

bool BookFacets::take(int id)
{
    const auto at = m_at.constFind(id);
    const quint16* first = at == m_at.constEnd() ? nullptr : m_list.constData() + *at + 1;
    const int n = first ? first[-1] : 0;
    bool shown[kGroups] = {}, left[kGroups] = {};
    for (int k = 0; k < n; ++k) {
        const Choice c = m_choice.at(first[k]);
        if (c == Only) shown[m_group.at(first[k])] = true;
        else if (c == Without) left[m_group.at(first[k])] = true;
    }
    int against = 0, which = -1;
    for (int g = 0; g < kGroups; ++g)
        if (left[g] || (m_only[g] > 0 && !shown[g])) {
            ++against;
            which = g;
        }
    // Counted where only its own group is against it: chosen there, the book would be shown.
    if (against <= 1)
        for (int k = 0; k < n; ++k)
            if (against == 0 || m_group.at(first[k]) == which) ++m_count[first[k]];
    return against == 0;
}

}  // namespace core
