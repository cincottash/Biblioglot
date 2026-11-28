// Line icons from the mock-up, drawn from SVG in the theme's text color.
#pragma once

#include <QColor>
#include <QIcon>

namespace icons {

// back, search, toc, bookmark, panel, commands, fullscreen, exitFullscreen, chevronLeft, chevronRight, close, open
QIcon icon(const char* name, const QColor& color, int size = 20);
// A round dot of a highlight color (the pop-ups' Highlight button); `ring`: an outline around it (highlighted now).
QIcon dot(const QColor& color, const QColor& ring = QColor());
// A four-pointed sparkle, blue to violet, the size of the dot (the pop-ups' Ask Gemini button, beside Highlight).
QIcon sparkle();

}  // namespace icons
