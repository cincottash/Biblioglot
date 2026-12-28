// A word's entry, laid out like a printed dictionary, in the Dictionary card and the translation sheet. A word of the
// entry is looked up in the language of the side showing (the owner's request, 2026-12-15: a word of a Spanish
// definition one didn't know). As on the page (the owner's request, 2026-12-16): a tap selects the word, and its bar has
// Look Up and Copy; press and hold, then drag, for several words. Read-only text that knows where a tap is.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

ColumnLayout {
    id: view
    property MobileApp app
    property var theme
    property string html: ""
    property bool missing: false     // no entry: the words say why
    property string prefix: "card"   // the tests' names
    signal lookUpRequested(string word)

    spacing: 8
    TextEdit {
        id: body
        objectName: view.prefix + "Body"
        Layout.fillWidth: true
        // Its sizes are written for the usual text size: as large as the phone's.
        text: view.html.replace(/font-size: (\d\d)px/g, (all, n) => "font-size: " + view.theme.px(Number(n)) + "px")
        textFormat: TextEdit.RichText
        wrapMode: TextEdit.Wrap
        readOnly: true
        selectByMouse: false
        activeFocusOnPress: false
        color: view.theme.fg
        selectionColor: view.theme.accent
        selectedTextColor: view.theme.bg
        font.pixelSize: view.theme.px(14)   // words outside the entry (a TextEdit takes no size from the window)
        onTextChanged: deselect()
        // The word at a point: its start and end in the entry's text ({start: -1} when no word is there).
        function wordRangeAt(x, y) {
            const all = body.getText(0, body.length)
            const at = body.positionAt(x, y)
            const w = view.app.wordAround(all, at)
            if (w.length === 0) return {start: -1, end: -1}
            let s = all.lastIndexOf(w, at)
            if (s < 0 || s + w.length < at) s = all.indexOf(w, Math.max(0, at - w.length))
            return s < 0 ? {start: -1, end: -1} : {start: s, end: s + w.length}
        }
        function selectWordAt(x, y) {
            const r = wordRangeAt(x, y)
            if (r.start < 0) {
                deselect()
                return false
            }
            select(r.start, r.end)
            return true
        }
        // Over all of the entry (a drag still scrolls a long entry: the sheet's Flickable takes it over, except
        // after a press and hold, when the drag selects).
        MouseArea {
            objectName: view.prefix + "WordTap"
            anchors.fill: parent
            property int anchorStart: -1
            onClicked: (mouse) => body.selectWordAt(mouse.x, mouse.y)
            onPressAndHold: (mouse) => {
                const r = body.wordRangeAt(mouse.x, mouse.y)
                if (r.start < 0) return
                anchorStart = r.start
                body.select(r.start, r.end)
                preventStealing = true
                view.app.haptic("tick")
            }
            onPositionChanged: (mouse) => {
                if (anchorStart < 0) return
                const r = body.wordRangeAt(mouse.x, mouse.y)
                if (r.start < 0) return
                if (r.start >= anchorStart) body.select(anchorStart, r.end)
                else body.select(r.start, anchorStart + 1)
            }
            onReleased: {
                anchorStart = -1
                preventStealing = false
            }
            onCanceled: {
                anchorStart = -1
                preventStealing = false
            }
        }
        // The selection's bar: Look Up (its own entry) and Copy.
        Rectangle {
            id: wordBar
            objectName: view.prefix + "WordBar"
            visible: body.selectedText.trim().length > 0
            z: 5
            readonly property rect at: visible ? body.positionToRectangle(body.selectionEnd) : Qt.rect(0, 0, 0, 0)
            x: Math.max(0, Math.min(body.width - width, body.positionToRectangle(body.selectionStart).x - 8))
            y: at.y + at.height + 6
            width: barRow.implicitWidth + 8
            height: barRow.implicitHeight + 8
            radius: 12
            color: view.theme.pop
            border.color: view.theme.line
            Row {
                id: barRow
                anchors.centerIn: parent
                spacing: 2
                Button {
                    objectName: view.prefix + "WordLookUp"
                    text: qsTr("Look Up")
                    highlighted: true
                    onClicked: {
                        const w = body.selectedText.replace(/\s+/g, " ").trim()
                        body.deselect()
                        if (w.length > 0) view.lookUpRequested(w)
                    }
                }
                Button {
                    objectName: view.prefix + "WordCopy"
                    text: qsTr("Copy")
                    flat: true
                    onClicked: {
                        body.copy()
                        body.deselect()
                    }
                }
            }
        }
    }
    Label {
        objectName: view.prefix + "EntryHint"
        Layout.fillWidth: true
        visible: !view.missing
        // Room under the entry for the selection's bar.
        Layout.topMargin: wordBar.visible ? wordBar.height : 0
        text: qsTr("Tap a word of the entry to select it, then Look Up for its own entry. Press and hold, then drag, for several words.")
        color: view.theme.muted
        font.pixelSize: view.theme.px(12)
        wrapMode: Text.Wrap
    }
}
