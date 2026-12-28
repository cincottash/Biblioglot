// What to do with the selected words, after a long press (as in Kindle): highlight in one of four colors (the
// highlight's own color again takes it away), then Translate, Explain, the Dictionary card, Listen, a note, a word
// bookmark, Copy (the desktop's order, Translate first). It opens right above the words, the buttons next to them, so
// the finger hardly moves (the owner's choice, 2026-12-19); just below them when there's no room above.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Popup {
    id: bar
    property MobileApp app
    property Theme theme
    property BookPage page
    property bool atTop: false
    property string current: ""    // the selection's highlight color, if it is highlighted
    property bool marked: false    // the word has a word bookmark
    property bool acted: false     // closed by a choice (else the selection goes when it closes)
    signal noteRequested()
    signal dictionaryRequested()
    signal translateRequested()
    signal explainRequested()

    // The selected words' top and bottom (in the bar's parent; -1: not known, the old place by the finger's height).
    property real wordTop: -1
    property real wordBottom: -1
    readonly property real minTop: (app ? app.safeTop : 0) + 8
    readonly property real parentHeight: parent ? parent.height : 800

    function show(pressY) {
        acted = false
        current = app.highlightColorAt(page)
        marked = app.wordBookmarkAt(page)
        atTop = pressY > parentHeight / 2
        const box = page ? page.selectionBox() : Qt.rect(0, 0, 0, 0)
        if (page && parent && box.height > 0) {
            const top = page.mapToItem(parent, box.x, box.y)
            wordTop = top.y
            wordBottom = top.y + box.height
        } else {
            wordTop = wordBottom = -1
        }
        open()
    }

    x: 8
    y: {
        if (wordBottom < 0) return atTop ? 64 : parentHeight - height - 40
        const above = wordTop - height - 10
        if (above >= minTop) return above
        return Math.max(minTop, Math.min(wordBottom + 10, parentHeight - height - 8))
    }
    width: (parent ? parent.width : 400) - 16
    padding: 10
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle { color: bar.theme.pop; radius: 12; border.color: bar.theme.line }
    onClosed: if (!acted && page) page.clearSelection()

    ColumnLayout {
        width: parent.width
        spacing: 6
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 14
            Repeater {
                model: bar.app ? bar.app.highlightColors : []
                delegate: AbstractButton {
                    required property var modelData
                    implicitWidth: 40
                    implicitHeight: 40
                    Accessible.name: bar.current === modelData.key ? qsTr("Remove Highlight") : qsTr("Highlight")
                    objectName: "hl-" + modelData.key
                    contentItem: Item {}
                    background: Rectangle {
                        anchors.centerIn: parent
                        width: 28
                        height: 28
                        radius: 14
                        color: modelData.swatch
                        border.width: bar.current === modelData.key ? 3 : 0
                        border.color: bar.theme.fg
                    }
                    onClicked: {
                        bar.acted = true
                        bar.app.highlight(bar.page, modelData.key)
                        bar.close()
                    }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: bar.theme.line }
        // One row, or two where the words have no room side by side (a large font, a longer language).
        GridLayout {
            id: actions
            Layout.fillWidth: true
            columnSpacing: 0
            rowSpacing: 0
            readonly property var labels: choices.model.map(c => c.label)
            readonly property real needed: labels.reduce((w, l) => w + Math.max(22, wordSize.advanceWidth(l)) + 6, 0)
            columns: needed <= bar.availableWidth ? labels.length : Math.ceil(labels.length / 2)
            readonly property int usual: bar.theme ? bar.theme.px(11) : 11
            readonly property real longest: labels.reduce((w, l) => Math.max(w, wordSize.advanceWidth(l)), 1)
            readonly property int labelPx: columns === labels.length ? usual
                                           : Math.max(11, Math.floor(usual * Math.min(1, (bar.availableWidth / columns - 8) / longest)))
            FontMetrics { id: wordSize; font.family: bar.font.family; font.pixelSize: actions.usual }
            Repeater {
                id: choices
                model: [
                    {"icon": "translate", "label": qsTr("Translate"), "act": "translate"},
                    {"icon": "explain", "label": qsTr("Explain"), "act": "explain"},
                    {"icon": "dictionary", "label": qsTr("Dictionary"), "act": "dictionary"},
                    {"icon": "speaker", "label": qsTr("Listen"), "act": "listen"},
                    {"icon": "note", "label": qsTr("Note"), "act": "note"},
                    {"icon": "bookmark", "label": bar.marked ? qsTr("Unmark") : qsTr("Bookmark"), "act": "bookmark"},
                    {"icon": "copy", "label": qsTr("Copy"), "act": "copy"}
                ]
                delegate: AbstractButton {
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: actions.columns < actions.labels.length ? 1 : -1   // two rows: even columns
                    implicitHeight: Math.max(56, 32 + Math.ceil(wordSize.height))
                    objectName: "sel-" + modelData.act
                    contentItem: Column {
                        spacing: 2
                        Icon { anchors.horizontalCenter: parent.horizontalCenter; width: 22; height: 22; name: modelData.icon; color: bar.theme.fg }
                        Label {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: modelData.label
                            font.pixelSize: actions.labelPx   // seven choices side by side on a phone
                            color: bar.theme.fg
                        }
                    }
                    background: Rectangle { color: parent.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent"; radius: 8 }
                    onClicked: {
                        bar.acted = true
                        if (modelData.act === "note") bar.noteRequested()
                        else if (modelData.act === "bookmark") bar.app.toggleWordBookmark(bar.page)
                        else if (modelData.act === "dictionary") bar.dictionaryRequested()
                        else if (modelData.act === "translate") bar.translateRequested()
                        else if (modelData.act === "explain") bar.explainRequested()
                        else if (modelData.act === "listen") { bar.app.readAloud(bar.page); bar.page.clearSelection() }
                        else { bar.app.copyText(bar.page.selectedText); bar.page.clearSelection() }
                        bar.close()
                    }
                }
            }
        }
    }
}
