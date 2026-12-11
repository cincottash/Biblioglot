// The sentence around a place in a chapter's text, as the Word List keeps it (a Kindle import's highlights, and Redefine
// in Context reading the sentence of a place that had none).
#pragma once

#include <QString>

namespace layout {

struct ChapterFlow;

// The sentence [start, end) is in: from the sentence boundary before `start` to the one after `end`, spaces simplified,
// at most 600 characters (then "…"). Empty when the place isn't in the chapter's text.
QString sentenceAt(const ChapterFlow& flow, int start, int end);

}  // namespace layout
