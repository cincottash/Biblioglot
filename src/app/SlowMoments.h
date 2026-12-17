// A record of the moments the window didn't respond (the owner's report, 2026-12-16: "a lot of lag after I translate a
// word and switch to the Gemini translation", which no test showed): when the event loop is held up for a third of a
// second or more, a line goes to slow-moments.txt in the app's data folder, with how long it was and which of the
// app's own steps (the marks below) ran in it. Only names and times: never a word of a book, a translation or a key.
// The last 300 lines are kept. Nothing is recorded in tests or the screenshot modes (install() isn't called there).
#pragma once

#include <QElapsedTimer>
#include <QString>

namespace slow {

// Starts recording to this file (the app, once, when it runs for its owner).
void install(const QString& file);
bool installed();
// A line of its own (what was asked for: "Ask Gemini clicked"), so the slow moments after it can be told apart.
void note(const QString& what);

// One of the app's steps, timed from here to the end of its scope: `Mark m("showWordCard");`.
class Mark {
public:
    explicit Mark(const char* what);
    ~Mark();
    Mark(const Mark&) = delete;
    Mark& operator=(const Mark&) = delete;

private:
    const char* m_what;
    QElapsedTimer m_took;
};

}  // namespace slow
