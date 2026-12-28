// A line icon drawn from an SVG path on a 24×24 grid (the desktop app's icon shapes), in any color and size.
import QtQuick
import FreeReaderMobile

Item {
    id: icon
    property string name
    property color color: "black"
    property bool filled: false
    implicitWidth: 24
    implicitHeight: 24

    readonly property var paths: ({
        "back": "M15 5l-7 7 7 7",
        "search": "M17.5 11a6.5 6.5 0 1 1-13 0a6.5 6.5 0 1 1 13 0M16 16l4.5 4.5",
        "toc": "M8 6h12M8 12h12M8 18h12M4 6h.01M4 12h.01M4 18h.01",
        "bookmark": "M7 4h10v16l-5-4-5 4z",
        "star": "M12 3.8l2.5 5.1 5.6.8-4 3.9.9 5.6-5-2.6-5 2.6.9-5.6-4-3.9 5.6-.8z",
        "notebook": "M6 4.5h12a2.5 2.5 0 0 1 2.5 2.5v10a2.5 2.5 0 0 1-2.5 2.5H6a2.5 2.5 0 0 1-2.5-2.5V7A2.5 2.5 0 0 1 6 4.5zM14.5 4.5v15",
        "close": "M6 6l12 12M18 6L6 18",
        "settings": "M12 9a3 3 0 1 1 0 6a3 3 0 1 1 0-6zM12 3v2.5M12 18.5V21M3 12h2.5M18.5 12H21M5.6 5.6l1.8 1.8M16.6 16.6l1.8 1.8M5.6 18.4l1.8-1.8M16.6 7.4l1.8-1.8",
        "note": "M5 19.5l1-4.5L16 5l3.5 3.5-10 10zM14 7l3.5 3.5",
        "copy": "M9 9h10v11H9zM5 15V4h10",
        "dictionary": "M5 4.5h9.5a2 2 0 0 1 2 2V20H7a2 2 0 0 1-2-2zM5 18a2 2 0 0 1 2-2h9.5M19 7v13",
        "translate": "M4 6h9M8.5 4v2M6 6c.5 3 2.5 5.5 5 7M11 6c-.5 3-2.5 5.5-5.5 7.5M13 20l3.5-8 3.5 8M14.2 17.3h4.6",
        "trash": "M5 7h14M10 7V5h4v2M7 7l1 13h8l1-13",
        "plus": "M12 5v14M5 12h14",
        "theme": "M12 4.5a7.5 7.5 0 1 1 0 15a7.5 7.5 0 1 1 0-15z",
        "explain": "M4 5h16v11H10l-5 4v-4H4zM8 9h8M8 12h5",
        "speaker": "M4 9.5h4l5-4v13l-5-4H4zM16.5 9a4.5 4.5 0 0 1 0 6M19 6.5a8.5 8.5 0 0 1 0 11",
        // Speak: a microphone, and a tick for the words that were clear.
        "mic": "M12 3.5a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0v-5a3 3 0 0 1 3-3zM5.5 11.5a6.5 6.5 0 0 0 13 0M12 18v3",
        "check": "M5 12.5l4.5 4.5L19 7.5",
        "tune": "M4 8h8M16 8h4M4 16h3M11 16h9M14 6a2 2 0 1 1 0 4a2 2 0 1 1 0-4zM9 14a2 2 0 1 1 0 4a2 2 0 1 1 0-4z",
        "stop": "M7 7h10v10H7z",
        "flip": "M4 9h13l-3-3M20 15H7l3 3",
        "chapterPrevious": "M7 6v12M17 6l-6 6 6 6",
        "chapterNext": "M17 6v12M7 6l6 6-6 6",
        "beginning": "M5 6v12M12 6l-6 6 6 6M19 6l-6 6 6 6",
        "undo": "M9 7L5 11l4 4M5 11h9a5 5 0 0 1 0 10h-3",
        "grid": "M5 5h6v6H5zM13 5h6v6h-6zM5 13h6v6H5zM13 13h6v6h-6z",
        "list": "M4 6h16M4 12h16M4 18h16",
        "cards": "M5.5 7.5h11a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2h-11a2 2 0 0 1-2-2v-8a2 2 0 0 1 2-2zM7.5 4.5h11a2 2 0 0 1 2 2v9M7.5 13.5h5",
        "swap": "M4 8h14M14.5 4.5L18 8l-3.5 3.5M20 16H6M9.5 12.5L6 16l3.5 3.5",
        "share": "M12 4v11M8 8l4-4 4 4M6 12v7h12v-7",
        "more": "M10.8 5.5a1.2 1.2 0 1 0 2.4 0a1.2 1.2 0 1 0-2.4 0zM10.8 12a1.2 1.2 0 1 0 2.4 0a1.2 1.2 0 1 0-2.4 0zM10.8 18.5a1.2 1.2 0 1 0 2.4 0a1.2 1.2 0 1 0-2.4 0z",
        // Open and closed (drawn: the phone's fonts lack ▾ and ▴, which showed as boxes, 2026-11-29).
        "chevronDown": "M6 9l6 6 6-6",
        "chevronUp": "M6 15l6-6 6 6",
        // An order's direction (the Word List's Sort): up, ascending (A to Z); down, descending (Z to A).
        "sortUp": "M12 19V5M6.5 10.5L12 5l5.5 5.5",
        "sortDown": "M12 5v14M6.5 13.5L12 19l5.5-5.5",
        "chevronLeft": "M14.5 6l-6 6 6 6",
        "chevronRight": "M9.5 6l6 6-6 6",
        // A padlock, shut or open: the statistics cards locked in place, or free to move.
        "lock": "M7 11h10a2 2 0 0 1 2 2v5.5a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V13a2 2 0 0 1 2-2zM8 11V8a4 4 0 0 1 8 0v3",
        // Audiobooks: the desktop's shapes.
        "headphones": "M4.5 17v-4a7.5 7.5 0 0 1 15 0v4M5.1 14h.8a1.6 1.6 0 0 1 1.6 1.6v2.8a1.6 1.6 0 0 1-1.6 1.6h-.8a1.6 1.6 0 0 1-1.6-1.6v-2.8a1.6 1.6 0 0 1 1.6-1.6zM18.1 14h.8a1.6 1.6 0 0 1 1.6 1.6v2.8a1.6 1.6 0 0 1-1.6 1.6h-.8a1.6 1.6 0 0 1-1.6-1.6v-2.8a1.6 1.6 0 0 1 1.6-1.6z",
        "play": "M8 5.5l10.5 6.5L8 18.5z",
        "pause": "M9 5.5v13M15 5.5v13",
        "previousChapter": "M6 5.5v13M18.5 6v12l-9-6z",
        "nextChapter": "M18 5.5v13M5.5 6v12l9-6z",
        "skipBack": "M4.5 4.5v5h5M5.2 9.5A7.6 7.6 0 1 1 12 19.6A7.6 7.6 0 0 1 4.7 14.4",
        "skipOn": "M19.5 4.5v5h-5M18.8 9.5A7.6 7.6 0 1 0 12 19.6A7.6 7.6 0 0 0 19.3 14.4",
        "moon": "M19.5 14.2A8 8 0 0 1 9.8 4.5a8 8 0 1 0 9.7 9.7z",
        "unlock": "M7 11h10a2 2 0 0 1 2 2v5.5a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V13a2 2 0 0 1 2-2zM8 11V8a4 4 0 0 1 7.6-1.7"
    })

    IconShape {
        anchors.fill: parent
        path: icon.paths[icon.name] || ""
        color: icon.color
        filled: icon.filled
    }
}
