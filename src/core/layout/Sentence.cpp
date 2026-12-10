#include "Sentence.h"

#include "Flow.h"

#include <QTextBoundaryFinder>

namespace layout {

QString sentenceAt(const ChapterFlow& flow, int start, int end)
{
    for (const Block& b : flow.blocks) {
        if (b.kind != Block::Text || start < b.start || start >= b.start + b.length) continue;
        QTextBoundaryFinder f(QTextBoundaryFinder::Sentence, b.text);
        f.setPosition(start - b.start);
        int s = f.isAtBoundary() ? start - b.start : int(f.toPreviousBoundary());
        if (s < 0) s = 0;
        f.setPosition(qMin(int(b.text.size()), qMax(end - b.start, s + 1)));
        int e = f.isAtBoundary() ? f.position() : int(f.toNextBoundary());
        if (e < 0) e = int(b.text.size());
        QString sentence = QString(b.text.mid(s, e - s)).simplified();
        if (sentence.size() > 600) sentence = sentence.left(600) + QStringLiteral("…");
        return sentence;
    }
    return {};
}

}  // namespace layout
