// Settings, grouped as the desktop's Settings window (the owner's request, 2026-12-15: "make the phone setting have the
// same regrouping as the desktop"): General, Reading, Translation, Audio and Sync, each a few framed sections under
// their titles, then About. The buttons at the top go to a group.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: settings
    property MobileApp app
    property Theme theme
    signal closeRequested()
    signal recentlyDeletedRequested()

    background: Rectangle { color: settings.theme.bg }
    // The groups, in the order they come down the page: {key, name, the group's title on the page}.
    readonly property var groups: [
        // "Reading" as the desktop's Settings menu has it ("Reading…" without the dots): "Reading" alone is the library's
        // filter for the books being read, which reads differently in other languages.
        {"key": "general", "name": qsTr("General"), "item": groupGeneral}, {"key": "reading", "name": qsTr("Reading…").replace("…", ""), "item": groupReading},
        {"key": "translation", "name": qsTr("Translation"), "item": groupTranslation}, {"key": "audio", "name": qsTr("Audio"), "item": groupAudio},
        {"key": "sync", "name": qsTr("Sync"), "item": groupSync}, {"key": "about", "name": qsTr("About"), "item": groupAbout}]
    // The group the page shows now: the last one whose title has reached the top (the last of all at the page's end).
    readonly property int currentGroup: {
        if (flick.contentHeight > flick.height && flick.contentY >= flick.contentHeight - flick.height - 1) return groups.length - 1
        let at = 0
        for (let i = 0; i < groups.length; ++i)
            if (groups[i].item.y - 16 <= flick.contentY) at = i
        return at
    }

    header: Rectangle {
        height: 56 + 52
        color: settings.theme.surface
        RowLayout {
            x: 4
            width: parent.width - 4
            height: 56
            BarButton {
                text: qsTr("‹ Back")
                theme: settings.theme
                onClicked: settings.closeRequested()
            }
            Label { text: qsTr("Settings"); font.pixelSize: settings.theme.title; font.weight: Font.DemiBold; color: settings.theme.fg; Layout.fillWidth: true }
        }
        // The groups in one row of pills, as the app's other choices (Practice / Word List / Translate): the one the
        // page shows filled in the accent color; the row is swiped sideways for the ones that don't fit, and a tap goes
        // to a group (the owner's request and choice, 2026-12-20: they were plain words on two lines, not in columns;
        // "they need boxes or something ... make it have the same or similar UI as the rest of the app").
        ListView {
            id: groupsRow
            objectName: "settingsGroups"
            y: 56
            width: parent.width
            height: 40
            orientation: ListView.Horizontal
            spacing: 8
            leftMargin: 12
            rightMargin: 12
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            cacheBuffer: 2000   // all six made, also the ones still outside the row
            model: settings.groups
            currentIndex: settings.currentGroup
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            delegate: AbstractButton {
                id: pill
                required property var modelData
                required property int index
                readonly property bool current: settings.currentGroup === index
                objectName: "settingsJump-" + modelData.key
                text: modelData.name
                height: 36
                leftPadding: 16
                rightPadding: 16
                contentItem: Label {
                    text: pill.text
                    font.pixelSize: settings.theme.small + 1
                    font.weight: Font.DemiBold
                    verticalAlignment: Text.AlignVCenter
                    color: pill.current ? settings.theme.accentText : settings.theme.fg
                }
                background: Rectangle {
                    radius: height / 2
                    color: pill.current ? settings.theme.accent : pill.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : settings.theme.pop
                    border.color: pill.current ? settings.theme.accent : settings.theme.line
                }
                onClicked: settings.jumpTo(modelData.item)
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: settings.theme.line }
    }

    // A group of sections (the desktop's tabs).
    component Group: Label {
        Layout.topMargin: 26
        font.pixelSize: 18
        font.weight: Font.DemiBold
        color: settings.theme.fg
    }
    // A section's title, above its frame.
    component Section: Label {
        Layout.topMargin: 8
        font.pixelSize: 12
        font.weight: Font.DemiBold
        font.letterSpacing: 1
        color: settings.theme.muted
    }
    // A section's frame: what belongs together, seen together (as the desktop's framed sections).
    component Card: Rectangle {
        default property alias content: inner.data
        Layout.fillWidth: true
        implicitHeight: inner.implicitHeight + 28
        radius: 10
        color: settings.theme.surface
        border.color: settings.theme.line
        ColumnLayout {
            id: inner
            x: 14
            y: 14
            width: parent.width - 28
            spacing: 10
        }
    }
    component Note: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.pixelSize: settings.theme.small
        color: settings.theme.muted
    }

    // Goes to a group (the buttons at the top).
    function jumpTo(item) {
        flick.contentY = Math.max(0, Math.min(item.y - 8, flick.contentHeight - flick.height))
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 40
        clip: true
        ColumnLayout {
            id: col
            x: 20
            width: parent.width - 40
            spacing: 10

            // ---- General
            Group { id: groupGeneral; objectName: "settingsGeneral"; text: qsTr("General"); Layout.topMargin: 16 }
            // Your language: the app's text and every answer in it (as on the desktop, Settings › General).
            Section { text: qsTr("LANGUAGE") }
            Card {
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Repeater {
                        model: settings.app.readerLanguages()
                        delegate: Button {
                            required property var modelData
                            objectName: "language-" + modelData.code
                            Layout.fillWidth: true
                            text: modelData.name
                            highlighted: settings.app.readerLanguage === modelData.code
                            onClicked: settings.app.readerLanguage = modelData.code
                        }
                    }
                }
                Note { text: qsTr("Your language: the app's text, and the language of the translations and explanations.") }
            }

            // ---- Reading
            Group { id: groupReading; objectName: "settingsReading"; text: qsTr("Reading…").replace("…", "") }
            Section { text: qsTr("TEXT AND LAYOUT") }
            Card {
                Label { text: qsTr("Text Size: %1 %").arg(settings.app.textSize); color: settings.theme.fg }
                Slider { Layout.fillWidth: true; from: 60; to: 250; stepSize: 10; value: settings.app.textSize; onMoved: settings.app.textSize = value }
                Label { text: qsTr("Margins: %1 px").arg(settings.app.margins); color: settings.theme.fg }
                Slider { Layout.fillWidth: true; from: 8; to: 80; stepSize: 4; value: settings.app.margins; onMoved: settings.app.margins = value }
                // The theme: one line with the current one, folded by default; a tap opens every theme (the owner's
                // request, 2026-11-27: the whole list was in the way of the settings below it).
                ItemDelegate {
                    id: themeToggle
                    objectName: "settingsThemeToggle"
                    property bool open: false
                    Layout.fillWidth: true
                    leftPadding: 0
                    rightPadding: 4
                    onClicked: open = !open
                    contentItem: RowLayout {
                        spacing: 8
                        Label { text: qsTr("Theme"); color: settings.theme.fg; Layout.fillWidth: true }
                        Label {
                            objectName: "settingsThemeName"
                            text: {
                                const list = settings.app ? settings.app.themes : []
                                for (let i = 0; i < list.length; ++i)
                                    if (list[i].key === settings.app.theme) return list[i].name
                                return ""
                            }
                            color: settings.theme.accent
                        }
                        Icon {
                            name: themeToggle.open ? "chevronUp" : "chevronDown"
                            color: settings.theme.muted
                            implicitWidth: 18
                            implicitHeight: 18
                        }
                    }
                    background: Rectangle { color: themeToggle.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent"; radius: 6 }
                }
                ThemeList {
                    // Every theme shown when open, the page scrolling (a list of its own 300 px high hid Green Tea and the
                    // groups after it behind a second scroll inside the page, 2026-11-27).
                    objectName: "settingsThemes"
                    visible: themeToggle.open
                    Layout.fillWidth: true
                    Layout.preferredHeight: visible ? contentHeight : 0
                    interactive: false
                    app: settings.app
                    theme: settings.theme
                }
            }
            Section { text: qsTr("WHILE READING") }
            Card {
                Switch {
                    objectName: "optTapSelectsWord"
                    text: qsTr("Tap a Word to Select It")
                    checked: settings.app.options.tapSelectsWord === true
                    onToggled: settings.app.setOption("tapSelectsWord", checked)
                }
                Note {
                    text: settings.app.options.tapSelectsWord === true
                          ? qsTr("Tap a word to select it; press and hold, then drag, for several words. Tap where there are no words for the menu.")
                          : qsTr("Press and hold a word to select it (drag for several). A tap shows the menu.")
                }
                Switch {
                    objectName: "optAskBookmarkOnClose"
                    text: qsTr("Ask to Leave a Bookmark When Closing a Book")
                    Layout.fillWidth: true
                    checked: settings.app.options.askBookmarkOnClose === true
                    onToggled: settings.app.setOption("askBookmarkOnClose", checked)
                    contentItem: Label {
                        leftPadding: parent.indicator.width + parent.spacing
                        text: parent.text
                        wrapMode: Text.Wrap
                        color: settings.theme.fg
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Note { text: qsTr("Asked on a page nothing was selected, looked up or marked on, and that has no bookmark.") }
                Switch {
                    objectName: "optLockPageWhilePracticing"
                    text: qsTr("Lock the Page While Practicing")
                    Layout.fillWidth: true
                    checked: settings.app.options.lockPageWhilePracticing === true
                    onToggled: settings.app.setOption("lockPageWhilePracticing", checked)
                    contentItem: Label {
                        leftPadding: parent.indicator.width + parent.spacing
                        text: parent.text
                        wrapMode: Text.Wrap
                        color: settings.theme.fg
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Note { text: qsTr("While Practice, the Word List or Translate is open under the book, a swipe doesn't turn its page.") }
            }
            // What joins the Word List (on the Practice screen before 2026-12-10, as on the desktop: now in Settings).
            Section { text: qsTr("WORD LIST") }
            Card {
                Switch {
                    objectName: "practiceHighlights"
                    text: qsTr("Add Highlighted Words to the Word List")
                    checked: settings.app.options.practiceHighlights === true
                    onToggled: settings.app.setOption("practiceHighlights", checked)
                }
                Switch {
                    objectName: "practiceLookups"
                    text: qsTr("Add Looked-Up Words to the Word List")
                    checked: settings.app.options.practiceLookups === true
                    onToggled: settings.app.setOption("practiceLookups", checked)
                }
                // New words defined as Redefine in Context does, a moment after they join (the owner's choice, 2026-12-10).
                Switch {
                    objectName: "defineInContext"
                    text: qsTr("Define New Words in Context")
                    checked: settings.app.options.defineInContext === true
                    onToggled: settings.app.setOption("defineInContext", checked)
                }
                Note { text: qsTr("A few seconds after a word joins the Word List, Gemini Flash says what it means in its sentence. Needs a Gemini key.") }
            }

            // ---- Translation
            Group { id: groupTranslation; objectName: "settingsTranslation"; text: qsTr("Translation") }
            // The order the engines are asked in: the first that answers is shown (the owner's request, 2026-12-06).
            Section { text: qsTr("TRANSLATION ORDER") }
            Card {
                Note { text: qsTr("A single word starts with the offline dictionary. Everything else goes to the first engine; when it has no answer, or doesn't answer in time, the next one is asked. The Word List always comes last.") }
                Repeater {
                    id: orderRows
                    objectName: "translationOrder"
                    model: settings.app.options.translationOrder || []
                    delegate: RowLayout {
                        id: orderRow
                        required property string modelData
                        required property int index
                        objectName: "order_" + modelData
                        Layout.fillWidth: true
                        spacing: 4
                        function move(by) {
                            const list = (settings.app.options.translationOrder || []).slice()
                            const to = index + by
                            if (to < 0 || to >= list.length) return
                            list.splice(index, 1)
                            list.splice(to, 0, modelData)
                            settings.app.setOption("translationOrder", list)
                        }
                        Label {
                            text: (orderRow.index + 1) + ".  " + (orderRow.modelData === "gemini" ? qsTr("Gemini")
                                                                : orderRow.modelData === "lmstudio" ? qsTr("LM Studio")
                                                                : orderRow.modelData === "translator" ? qsTr("Offline Translator")
                                                                : qsTr("Offline Dictionaries"))
                            color: settings.theme.fg
                            font.pixelSize: settings.theme.body
                            Layout.fillWidth: true
                        }
                        IconButton {
                            objectName: "orderUp_" + orderRow.modelData
                            theme: settings.theme
                            iconName: "chevronUp"
                            text: qsTr("Earlier")
                            enabled: orderRow.index > 0
                            opacity: enabled ? 1 : 0.3
                            onClicked: orderRow.move(-1)
                        }
                        IconButton {
                            objectName: "orderDown_" + orderRow.modelData
                            theme: settings.theme
                            iconName: "chevronDown"
                            text: qsTr("Later")
                            enabled: orderRow.index < orderRows.count - 1
                            opacity: enabled ? 1 : 0.3
                            onClicked: orderRow.move(1)
                        }
                    }
                }
            }

            Section { text: qsTr("GEMINI (GOOGLE, ONLINE)") }
            Card {
                Note {
                    text: settings.app.keyStoreAvailable
                          ? qsTr("Translates words and sentences in context. The free tier needs no card. The key is kept in the phone's key store.")
                          : qsTr("Translates words and sentences in context. The free tier needs no card. This phone's key store isn't available yet, so a key works until the app closes.")
                }
                // The same switches as the desktop's Settings › Translation.
                Switch {
                    objectName: "optUseGemini"
                    text: qsTr("Use Gemini")
                    checked: settings.app.options.useGemini === true
                    onToggled: settings.app.setOption("useGemini", checked)
                }
                Switch {
                    objectName: "optExplainOnly"
                    text: qsTr("Use Gemini Only for Explain This Sentence")
                    enabled: settings.app.options.useGemini === true
                    checked: settings.app.options.geminiExplainOnly === true
                    onToggled: settings.app.setOption("geminiExplainOnly", checked)
                    Layout.fillWidth: true
                    contentItem: Label {
                        leftPadding: parent.indicator.width + parent.spacing
                        text: parent.text
                        wrapMode: Text.Wrap
                        color: settings.theme.fg
                        opacity: parent.enabled ? 1 : 0.5
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Note {
                    visible: settings.app.options.geminiExplainOnly === true && settings.app.options.useGemini === true
                    text: qsTr("Gemini then answers only Explain This Sentence. Words and sentences come from LM Studio (when set up below) and the offline dictionaries.")
                }
                Switch {
                    objectName: "optBookOffline"
                    visible: settings.app.reading
                    text: qsTr("Keep This Book Offline")
                    enabled: settings.app.options.useGemini === true
                    checked: settings.app.options.bookOffline === true
                    onToggled: settings.app.setOption("bookOffline", checked)
                }
                Note {
                    visible: settings.app.reading
                    text: qsTr("Open now: %1. Text from a book kept offline is never sent to Gemini.").arg(settings.app.bookTitle)
                }
                Label { text: settings.app.hasGeminiKey ? qsTr("A key is saved.") : qsTr("No key yet."); color: settings.theme.fg }
                TextField {
                    id: keyField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Paste a Gemini API Key")
                    echoMode: TextInput.Password
                    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        text: qsTr("Save Key")
                        onClicked: { keyMessage.text = settings.app.saveGeminiKey(keyField.text) || qsTr("Saved."); keyField.clear() }
                    }
                    Button { text: qsTr("Remove Key"); enabled: settings.app.hasGeminiKey; onClicked: settings.app.removeGeminiKey() }
                    Button { text: qsTr("Get a Free Key"); flat: true; onClicked: settings.app.openLink("https://aistudio.google.com/apikey") }
                }
                Note { id: keyMessage; visible: text.length > 0 }
                Label { text: qsTr("Model"); color: settings.theme.fg }
                ComboBox {
                    objectName: "optGeminiModel"
                    Layout.fillWidth: true
                    editable: true
                    model: ["gemini-flash-lite-latest", "gemini-3.5-flash-lite", "gemini-3.1-flash-lite", "gemini-flash-latest"]
                    Component.onCompleted: editText = settings.app.options.geminiModel
                    onAccepted: settings.app.setOption("geminiModel", editText)
                    onActivated: settings.app.setOption("geminiModel", currentText)
                }
                Note { text: qsTr("gemini-flash-lite-latest always uses Google's newest Flash-Lite model, which has the most free lookups a day.") }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("Wait"); color: settings.theme.fg; Layout.fillWidth: true }
                    SpinBox {
                        objectName: "optGeminiWait"
                        from: 0
                        to: 300
                        stepSize: 5
                        value: Math.round((settings.app.options.geminiWaitSec || 0) * 10)
                        textFromValue: (v) => v === 0 ? qsTr("No Limit") : qsTr("%1 s").arg((v / 10).toLocaleString(Qt.locale(), 'f', 1))
                        valueFromText: (t) => Math.round(Number.fromLocaleString(Qt.locale(), t.replace(/[^0-9.,]/g, "")) * 10)
                        onValueModified: settings.app.setOption("geminiWaitSec", value / 10)
                    }
                }
                Note { text: qsTr("A word or passage Gemini hasn't answered by then is answered by the next engine; Gemini's answer, when it comes, is kept for next time.") }
                RowLayout {
                    Layout.fillWidth: true
                    Button {
                        objectName: "testGemini"
                        text: qsTr("Test")
                        enabled: settings.app.hasGeminiKey
                        onClicked: { testResult.text = qsTr("Testing…"); settings.app.testGemini() }
                    }
                    Note { id: testResult; Layout.fillWidth: true }
                }
                Connections {
                    target: settings.app
                    function onGeminiTested(result) { testResult.text = result }
                    function onLmStudioChecked(result, models) {
                        lmResult.text = result
                        if (models.length > 0) lmModel.model = models
                    }
                }
            }

            // LM Studio on a computer in the same Wi-Fi (as on the desktop; after Gemini, before the dictionaries).
            Section { text: qsTr("LM STUDIO (A COMPUTER ON THIS WI-FI)") }
            Card {
                Note { text: qsTr("Translations from a model running on your computer, free and private. In LM Studio on the computer: Developer › Start Server, with Serve on Local Network on; then type the address it shows.") }
                Switch {
                    objectName: "optUseLmStudio"
                    text: qsTr("Use LM Studio")
                    checked: settings.app.options.useLmStudio === true
                    onToggled: settings.app.setOption("useLmStudio", checked)
                }
                TextField {
                    id: lmAddress
                    objectName: "optLmAddress"
                    Layout.fillWidth: true
                    enabled: settings.app.options.useLmStudio === true
                    placeholderText: qsTr("LM Studio's Address (http://192.168.1.20:1234)")
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    text: settings.app.options.lmStudioAddress || ""
                    color: settings.theme.fg
                    onEditingFinished: settings.app.setOption("lmStudioAddress", text)
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("Model"); color: settings.theme.fg }
                    ComboBox {
                        id: lmModel
                        objectName: "optLmModel"
                        Layout.fillWidth: true
                        enabled: settings.app.options.useLmStudio === true
                        textRole: "label"
                        valueRole: "id"
                        model: [{ "id": settings.app.options.lmStudioModel || "",
                                  "label": (settings.app.options.lmStudioModel || "").length > 0 ? settings.app.options.lmStudioModel : qsTr("The Model Loaded in LM Studio") }]
                        onActivated: (i) => settings.app.setOption("lmStudioModel", model[i].id)
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Button {
                        objectName: "checkLmStudio"
                        text: qsTr("Check")
                        enabled: settings.app.options.useLmStudio === true
                        onClicked: { lmResult.text = qsTr("Checking…"); settings.app.checkLmStudio(lmAddress.text) }
                    }
                    Note { id: lmResult; objectName: "lmResult"; Layout.fillWidth: true }
                }
            }

            Section { text: qsTr("OFFLINE DICTIONARIES") }
            Card {
                // What happened with the last download (installed, or why it failed).
                Label {
                    objectName: "settingsMessage"
                    Layout.fillWidth: true
                    visible: settings.app.message.length > 0
                    text: settings.app.message
                    wrapMode: Text.Wrap
                    font.pixelSize: settings.theme.small
                    font.weight: Font.DemiBold
                    color: settings.theme.fg
                }
                Note { text: qsTr("Optional downloads that work with no internet. Each is made from free data (Wiktionary, CC BY-SA 4.0; Open English WordNet, CC BY 4.0).") }
                Switch {
                    objectName: "optUseDictionary"
                    text: qsTr("Use the Offline Dictionaries")
                    checked: settings.app.options.useDictionary === true
                    onToggled: settings.app.setOption("useDictionary", checked)
                }
                Repeater {
                    model: settings.app.dictionaries
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 4
                        Label { text: modelData.title; font.weight: Font.DemiBold; color: settings.theme.fg }
                        Note { text: modelData.about + " " + modelData.status }
                        ProgressBar { Layout.fillWidth: true; visible: modelData.downloading; value: Math.max(0, modelData.progress) }
                        RowLayout {
                            Button {
                                objectName: "download-" + modelData.key
                                visible: !modelData.installed
                                text: modelData.downloading ? qsTr("Cancel Download") : qsTr("Download (%1 MB)").arg(modelData.sizeMb)
                                onClicked: modelData.downloading ? settings.app.cancelDownload(modelData.key) : settings.app.downloadDictionary(modelData.key)
                            }
                            Button {
                                visible: modelData.installed
                                text: qsTr("Remove")
                                onClicked: settings.app.removeDictionary(modelData.key)
                            }
                        }
                    }
                }
            }

            // Whole sentences without the internet (the owner's request, 2026-12-28), as on the desktop.
            Section { visible: settings.app.translatorModels.length > 0; text: qsTr("OFFLINE TRANSLATOR") }
            Card {
                objectName: "offlineTranslatorCard"
                visible: settings.app.translatorModels.length > 0
                Note { text: qsTr("Translates sentences and passages on this phone, with no internet: Bergamot, the engine Firefox translates with, and Mozilla's models (MPL 2.0).") }
                Switch {
                    objectName: "optUseOfflineTranslator"
                    text: qsTr("Use the Offline Translator")
                    checked: settings.app.options.useOfflineTranslator === true
                    onToggled: settings.app.setOption("useOfflineTranslator", checked)
                }
                Repeater {
                    model: settings.app.translatorModels
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 4
                        Label { text: modelData.title; font.weight: Font.DemiBold; color: settings.theme.fg }
                        Note { text: modelData.status }
                        ProgressBar { Layout.fillWidth: true; visible: modelData.downloading; value: Math.max(0, modelData.progress) }
                        Button {
                            objectName: "model-" + modelData.key
                            enabled: !modelData.waits
                            text: modelData.downloading ? qsTr("Cancel Download")
                                  : modelData.installed ? qsTr("Remove")
                                                        : qsTr("Download (%1 MB)").arg(modelData.sizeMb)
                            onClicked: modelData.downloading ? settings.app.cancelTranslatorModel()
                                       : modelData.installed ? settings.app.removeTranslatorModel(modelData.key)
                                                             : settings.app.downloadTranslatorModel(modelData.key)
                        }
                    }
                }
            }

            // ---- Audio: Hear Pronunciation and Listen, with the phone's own voices (the desktop's Settings › Audio).
            Group { id: groupAudio; objectName: "settingsAudio"; text: qsTr("Audio") }
            Section { text: qsTr("READ ALOUD AND PRONUNCIATION") }
            Card {
                Label {
                    text: qsTr("Speed: %1").arg(speedSlider.value === 0 ? qsTr("Normal") : (speedSlider.value > 0 ? "+" : "") + Math.round(speedSlider.value) + " %")
                    color: settings.theme.fg
                }
                Slider {
                    id: speedSlider
                    objectName: "optSpeechRate"
                    Layout.fillWidth: true
                    from: -100; to: 100; stepSize: 1
                    value: settings.app.options.speechRate || 0
                    onMoved: settings.app.setOption("speechRate", Math.round(value))
                }
                Label { text: qsTr("Volume: %1 %").arg(Math.round(volumeSlider.value)); color: settings.theme.fg }
                Slider {
                    id: volumeSlider
                    objectName: "optSpeechVolume"
                    Layout.fillWidth: true
                    from: 0; to: 100; stepSize: 1
                    value: settings.app.options.speechVolume === undefined ? 100 : settings.app.options.speechVolume
                    onMoved: settings.app.setOption("speechVolume", Math.round(value))
                }
                Switch {
                    objectName: "optReadWordsAloud"
                    text: qsTr("Read Words Aloud When Translated")
                    checked: settings.app.options.readWordsAloud === true
                    onToggled: settings.app.setOption("readWordsAloud", checked)
                }
                Note { text: qsTr("A word, or a phrase of up to four, is read aloud when it is looked up. Passages aren't.") }
            }
            Section { text: qsTr("VOICES") }
            Card {
                Repeater {
                    // A voice for each language (the phone's choice unless one is picked); Test says a sentence with it.
                    model: settings.app.voiceLanguages()
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Label { text: qsTr("%1 Voice").arg(modelData.name); color: settings.theme.fg; Layout.preferredWidth: 100; wrapMode: Text.Wrap }
                        ComboBox {
                            objectName: "voice-" + modelData.code
                            Layout.fillWidth: true
                            textRole: "detail"
                            valueRole: "name"
                            // Again once the phone's voices are known (read after the screen opens).
                            model: { settings.app.voicesRevision; return settings.app.voicesFor(modelData.code) }
                            currentIndex: { const v = settings.app.voiceFor(modelData.code); for (let i = 0; i < count; ++i) if (model[i].name === v) return i; return 0 }
                            onActivated: (i) => settings.app.setVoice(modelData.code, model[i].name)
                        }
                        Button { objectName: "testVoice-" + modelData.code; text: qsTr("Test"); onClicked: settings.app.testVoice(modelData.code) }
                    }
                }
                Note { text: qsTr("More voices (free): the phone's Settings › General management › Text-to-speech.") }
            }

            // ---- Sync with the user's own Google Drive (as the desktop's Settings > Sync).
            Group { id: groupSync; objectName: "settingsSync"; text: qsTr("Sync") }
            Note {
                text: qsTr("Keep your books' places, highlights, notes, bookmarks, Word List, flashcards and reading statistics the same on all your devices, such as this computer and your phone. They are kept in a hidden folder of your own Google Drive that only Biblioglot can see. Your API keys stay on each device.")
            }
            Section { text: qsTr("GOOGLE ACCOUNT") }
            Card {
                Label {
                    objectName: "syncStatus"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: settings.theme.fg
                    text: settings.app.sync.signingIn === true ? qsTr("Waiting for Google's sign-in page in your browser…")
                          : settings.app.sync.signedIn === true
                            ? qsTr("Signed in as %1.").arg((settings.app.sync.account || "").length > 0 ? settings.app.sync.account : qsTr("your Google account"))
                            : qsTr("Not signed in. Sign in with the same Google account on each device.")
                }
                Note {
                    objectName: "syncProblem"
                    visible: (settings.app.sync.problem || "").length > 0
                    text: settings.app.sync.problem || ""
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        objectName: "syncSignIn"
                        visible: settings.app.sync.signedIn !== true
                        enabled: settings.app.sync.configured === true && settings.app.sync.signingIn !== true
                        highlighted: true
                        text: qsTr("Sign In With Google")
                        onClicked: settings.app.signInGoogle()
                    }
                    Button {
                        objectName: "syncNow"
                        visible: settings.app.sync.signedIn === true
                        enabled: settings.app.sync.running !== true
                        text: qsTr("Sync Now")
                        onClicked: settings.app.syncNow()
                    }
                    Button {
                        objectName: "syncSignOut"
                        visible: settings.app.sync.signedIn === true
                        flat: true
                        text: qsTr("Sign Out")
                        onClicked: settings.app.signOutGoogle()
                    }
                }
                Note {
                    objectName: "syncLast"
                    visible: text.length > 0
                    text: settings.app.sync.last || ""
                }
                Switch {
                    objectName: "syncAuto"
                    visible: settings.app.sync.signedIn === true
                    text: qsTr("Sync Automatically")
                    checked: settings.app.sync.auto === true
                    onToggled: settings.app.setOption("syncAuto", checked)
                }
                Label { visible: settings.app.sync.signedIn === true; text: qsTr("This Device's Name"); color: settings.theme.fg }
                TextField {
                    objectName: "syncDeviceName"
                    visible: settings.app.sync.signedIn === true
                    Layout.fillWidth: true
                    placeholderText: qsTr("Phone")
                    text: settings.app.options.syncDeviceName || ""
                    onEditingFinished: settings.app.setOption("syncDeviceName", text)
                }
            }
            // The books themselves: uploaded once, downloaded when opened or all; on Wi-Fi unless mobile data is allowed.
            Section { text: qsTr("BOOKS") }
            Card {
                Switch {
                    objectName: "syncUploadBooks"
                    visible: settings.app.sync.signedIn === true
                    text: qsTr("Upload Books")
                    checked: settings.app.options.syncUploadBooks === true
                    onToggled: settings.app.setOption("syncUploadBooks", checked)
                }
                Switch {
                    objectName: "syncDownloadAll"
                    visible: settings.app.sync.signedIn === true
                    text: qsTr("Download All Books")
                    checked: settings.app.options.syncDownloadAll === true
                    onToggled: settings.app.setOption("syncDownloadAll", checked)
                }
                Switch {
                    objectName: "syncMobileData"
                    visible: settings.app.sync.signedIn === true
                    text: qsTr("Use Mobile Data for Books")
                    checked: settings.app.options.syncMobileData === true
                    onToggled: settings.app.setOption("syncMobileData", checked)
                }
                Note {
                    objectName: "syncBooksStatus"
                    visible: text.length > 0
                    text: settings.app.sync.books || ""
                }
                Note {
                    text: qsTr("Books from your other devices show in the library marked On Google Drive; tapping one downloads it. Without mobile data, books move only on Wi-Fi (one being opened always comes).")
                }
            }

            // The guards (the owner's request, 2026-11-29: "no highlights ever get deleted").
            Section { text: qsTr("SAFETY") }
            Card {
                Note {
                    text: qsTr("Highlights, notes and bookmarks deleted on any device stay in Recently Deleted. A sync that would delete more than %1 of them at once, or a book, waits until you say so.").arg(settings.app.sync.deletionLimit || 10)
                }
                Label {
                    objectName: "syncHeld"
                    visible: text.length > 0
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: settings.theme.fg
                    text: settings.app.sync.held || ""
                }
                Flow {
                    visible: (settings.app.sync.held || "").length > 0
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        objectName: "syncDeleteHeld"
                        text: qsTr("Delete Them Here Too")
                        onClicked: settings.app.deleteHeld()
                    }
                    Button {
                        objectName: "syncKeepHeld"
                        highlighted: true
                        text: qsTr("Keep Them")
                        onClicked: settings.app.keepHeld()
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        objectName: "syncRecentlyDeleted"
                        text: qsTr("Recently Deleted")
                        onClicked: settings.recentlyDeletedRequested()
                    }
                    Button {
                        objectName: "syncUndo"
                        enabled: settings.app.sync.canUndo === true
                        text: qsTr("Undo Last Sync")
                        onClicked: undoDone.text = settings.app.undoLastSync()
                    }
                }
                Note {
                    id: undoDone
                    objectName: "syncUndoDone"
                    visible: text.length > 0
                }
                Note {
                    objectName: "syncUndoText"
                    text: settings.app.sync.undo || ""
                }
            }

            // ---- About
            Group { id: groupAbout; objectName: "settingsAbout"; text: qsTr("About") }
            Card {
                Note { text: qsTr("Biblioglot %1 · © cincottash · for DRM-free books.").arg(settings.app.version) }
            }
        }
    }
}
