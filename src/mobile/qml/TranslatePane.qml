// Words > Translate (the desktop's Practice > Translate; the owner's request, 2026-11-28: "a google translate esque
// tool"): type or paste, and the translation appears below as you type. Spanish and English either way, a button to
// swap them (the translation becomes what is translated); Hear on both sides, Copy, Add to Word List for a word or a
// short phrase, and Ask Gemini when Gemini is kept for Explain This Sentence.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Item {
    id: pane
    property MobileApp app
    property Theme theme
    readonly property var t: app ? app.translation : ({})
    readonly property var languages: [{ code: "es", name: qsTr("Spanish") }, { code: "en", name: qsTr("English") }]
    property string from: app && app.readerLanguage === "es" ? "en" : "es"
    property string to: from === "es" ? "en" : "es"

    function nameOf(code) { return code === "es" ? qsTr("Spanish") : qsTr("English") }
    function translate(askGemini) { if (pane.app) pane.app.translateText(input.text, pane.from, pane.to, askGemini === true) }
    function swap() {
        const was = pane.from
        pane.from = pane.to
        pane.to = was
        if ((pane.t.translation || "").length > 0) input.text = pane.t.translation
        else translate(false)
    }

    // A pause in typing, then one lookup (not one a key).
    Timer {
        id: pause
        interval: 700
        onTriggered: pane.translate(false)
    }

    Flickable {
        anchors.fill: parent
        contentHeight: column.implicitHeight + 32
        clip: true
        ColumnLayout {
            id: column
            x: 16
            y: 12
            width: pane.width - 32
            spacing: 10

            // The languages: from, swap, to.
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                ComboBox {
                    id: fromBox
                    objectName: "translateFrom"
                    Layout.fillWidth: true
                    model: pane.languages
                    textRole: "name"
                    valueRole: "code"
                    currentIndex: pane.from === "es" ? 0 : 1
                    onActivated: {
                        pane.from = currentValue
                        if (pane.to === pane.from) pane.to = pane.from === "es" ? "en" : "es"
                        pane.translate(false)
                    }
                }
                IconButton {
                    objectName: "translateSwap"
                    theme: pane.theme
                    iconName: "swap"
                    text: qsTr("Swap Languages")
                    onClicked: pane.swap()
                }
                ComboBox {
                    objectName: "translateTo"
                    Layout.fillWidth: true
                    model: pane.languages
                    textRole: "name"
                    valueRole: "code"
                    currentIndex: pane.to === "es" ? 0 : 1
                    onActivated: {
                        pane.to = currentValue
                        if (pane.to === pane.from) pane.from = pane.to === "es" ? "en" : "es"
                        pane.translate(false)
                    }
                }
            }

            // The engine (the owner's request, 2026-11-29): Automatic, or one engine for Translate only.
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label { text: qsTr("Engine"); color: pane.theme.muted; font.pixelSize: pane.theme.small }
                ComboBox {
                    id: engineBox
                    objectName: "translateEngine"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "key"
                    // Listed again whenever the options change (an engine switched on or off in Settings).
                    model: pane.app ? (pane.app.options, pane.app.translateEngines()) : []
                    // The engine chosen before, while it is set up; Automatic meanwhile.
                    currentIndex: Math.max(0, indexOfValue(pane.app ? (pane.app.options.translateEngine || "") : ""))
                    onActivated: {
                        pane.app.setOption("translateEngine", currentValue)
                        if (input.text.trim().length > 0) pane.translate(false)
                    }
                }
            }

            // What is typed.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(140, input.implicitHeight + 56)
                radius: 14
                color: pane.theme.pop
                border.color: input.activeFocus ? pane.theme.accent : pane.theme.line
                TextArea {
                    id: input
                    objectName: "translateInput"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 6
                    placeholderText: qsTr("Type or Paste Text")
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: pane.theme.px(18)
                    color: pane.theme.fg
                    placeholderTextColor: pane.theme.muted
                    background: Item {}
                    onTextChanged: {
                        if (text.trim().length === 0) {
                            pause.stop()
                            pane.translate(false)   // clears the answer
                        } else {
                            pause.restart()
                        }
                    }
                }
                RowLayout {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 4
                    IconButton {
                        objectName: "translateHearIn"
                        visible: input.text.trim().length > 0
                        theme: pane.theme
                        iconName: "speaker"
                        iconColor: pane.theme.muted
                        text: qsTr("Hear Pronunciation")
                        onClicked: pane.app.hearIn(input.text.trim(), pane.from)
                    }
                    Item { Layout.fillWidth: true }
                    Label {
                        text: input.text.length + " / 4000"
                        font.pixelSize: pane.theme.px(11)
                        color: pane.theme.muted
                    }
                    IconButton {
                        objectName: "translateClear"
                        visible: input.text.length > 0
                        theme: pane.theme
                        iconName: "close"
                        iconColor: pane.theme.muted
                        text: qsTr("Clear")
                        onClicked: input.text = ""
                    }
                }
            }

            // Its translation.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: result.implicitHeight + 24
                radius: 14
                color: pane.theme.surface
                border.color: pane.theme.line
                ColumnLayout {
                    id: result
                    x: 14
                    y: 12
                    width: parent.width - 28
                    spacing: 6
                    Label {
                        objectName: "translateOutput"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: pane.theme.px(18)
                        text: pane.t.loading === true ? qsTr("Translating…")
                              : (pane.t.translation || "").length > 0 ? pane.t.translation
                              : (pane.t.nothing || "").length > 0 ? qsTr("No translation.")
                              : qsTr("Translation")
                        color: (pane.t.translation || "").length > 0 && pane.t.loading !== true ? pane.theme.fg : pane.theme.muted
                    }
                    Label {
                        objectName: "translateDetails"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: pane.theme.small
                        color: pane.theme.muted
                        visible: text.length > 0 && pane.t.loading !== true
                        text: (pane.t.nothing || "").length > 0 ? pane.t.nothing
                              : [pane.t.partOfSpeech || "", (pane.t.lemma || "").length > 0 ? qsTr("from %1").arg(pane.t.lemma) : ""]
                                    .filter(function (s) { return s.length > 0 }).join(" · ")
                                + ((pane.t.alternatives || "").length > 0 ? "\n" + qsTr("Also: %1").arg(pane.t.alternatives) : "")
                    }
                    Label {
                        objectName: "translateSource"
                        visible: (pane.t.source || "").length > 0 && pane.t.loading !== true
                        text: pane.t.source || ""
                        font.pixelSize: pane.theme.px(11)
                        color: pane.theme.muted
                    }
                    // No answer, and the offline translator's model for these two languages isn't here yet: a download
                    // away (as on the desktop).
                    ColumnLayout {
                        id: offer
                        objectName: "translateModelOffer"
                        readonly property var model: pane.app ? pane.app.translatorModels.find(function (m) { return m.key === pane.from + "-" + pane.to }) : undefined
                        // Downloaded: the text that had no answer is translated at once.
                        readonly property bool ready: model !== undefined && model.installed
                        onReadyChanged: if (ready && (pane.t.nothing || "").length > 0) pane.translate(false)
                        Layout.fillWidth: true
                        spacing: 6
                        visible: pane.t.loading !== true && (pane.t.nothing || "").length > 0 && model !== undefined && !model.installed
                                 && pane.app.options.useOfflineTranslator === true
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font.pixelSize: pane.theme.small
                            color: pane.theme.muted
                            text: qsTr("The offline translator works with no internet.")
                        }
                        ProgressBar {
                            Layout.fillWidth: true
                            visible: offer.model !== undefined && offer.model.downloading
                            value: offer.model !== undefined ? Math.max(0, offer.model.progress) : 0
                        }
                        Button {
                            objectName: "translateGetModel"
                            enabled: offer.model !== undefined && !offer.model.waits
                            text: offer.model !== undefined && offer.model.downloading ? qsTr("Cancel Download")
                                  : qsTr("Download (%1 MB)").arg(offer.model !== undefined ? offer.model.sizeMb : 0)
                            onClicked: offer.model.downloading ? pane.app.cancelTranslatorModel() : pane.app.downloadTranslatorModel(offer.model.key)
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 6
                        visible: pane.t.loading !== true
                        IconButton {
                            objectName: "translateHearOut"
                            visible: (pane.t.translation || "").length > 0
                            theme: pane.theme
                            iconName: "speaker"
                            iconColor: pane.theme.muted
                            text: qsTr("Hear Pronunciation")
                            onClicked: pane.app.hearIn(pane.t.translation, pane.to)
                        }
                        Button {
                            objectName: "translateCopy"
                            visible: (pane.t.translation || "").length > 0
                            text: qsTr("Copy")
                            onClicked: pane.app.copyText(pane.t.translation)
                        }
                        Button {
                            objectName: "translateAdd"
                            visible: pane.t.canAdd === true
                            enabled: pane.t.added !== true
                            text: pane.t.added === true ? qsTr("Added") : qsTr("Add to Word List")
                            onClicked: pane.app.addTranslationToWordList()
                        }
                        Button {
                            objectName: "translateAskGemini"
                            visible: pane.t.askGemini === true
                            flat: true
                            text: qsTr("Ask Gemini")
                            onClicked: pane.translate(true)
                        }
                    }
                }
            }
        }
    }
}
