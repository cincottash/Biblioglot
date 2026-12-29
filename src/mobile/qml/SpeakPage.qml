// Speak (Practice > Speak; the owner's request, 2026-12-28: "Add an Ai i can talk to in order to practice my
// pronunciation", both ways chosen from the previews): Repeat After Me, a sentence from the Word List said aloud with the
// unclear words marked and what to change, and Conversation, talking live about what is being read. The microphone button
// starts and ends each recording, and the conversation. The same as the desktop's (src/app/SpeakSession.h).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: page
    property MobileApp app
    property Theme theme
    signal closeRequested()
    signal settingsRequested()
    readonly property var p: app ? app.speakPractice : ({})
    readonly property bool talk: p.mode === "talk"
    readonly property bool recording: p.state === "recording"
    readonly property bool talking: p.talking === true
    readonly property string whereItGoes: talk ? qsTr("While you talk, what the microphone hears goes to Google's Gemini. Biblioglot doesn't keep it.")
                                               : qsTr("Your recordings go to Google's Gemini to be checked. Biblioglot doesn't keep them.")
    readonly property bool wide: width > height   // sideways: the microphone beside the words, not under them
    // Without a key the microphone does nothing: on a small phone with large text it leaves its room to the sentence.
    readonly property bool noRoomForMic: (p.missing || "").length > 0 && height < (wide ? 380 : 600) * theme.fontScale
    // The conversation grows word by word while the two talk: only the turn that changed is drawn again.
    readonly property var said: p.turns || []
    onSaidChanged: takeTurns()
    ListModel { id: turns }
    function takeTurns() {
        if (turns.count > said.length) turns.remove(said.length, turns.count - said.length)
        for (let i = 0; i < said.length; ++i) {
            const now = i < turns.count ? turns.get(i) : null, next = said[i]
            if (!now) turns.append(next)
            else if (["mine", "text", "note", "translation", "meaning"].some(k => now[k] !== next[k])) turns.set(i, next)
        }
    }

    Component.onCompleted: { app.openSpeak(); takeTurns() }
    Component.onDestruction: if (app) app.leaveSpeak()

    background: Rectangle { color: page.theme.bg }
    header: Rectangle {
        height: 112
        color: page.theme.bg
        IconButton {
            id: back
            objectName: "speakBack"
            x: 4
            y: 4
            theme: page.theme
            iconName: "back"
            text: qsTr("Back")
            onClicked: page.closeRequested()
        }
        Label {
            anchors.left: back.right
            anchors.verticalCenter: back.verticalCenter
            text: qsTr("Speak")
            font.pixelSize: page.theme.title
            font.weight: Font.DemiBold
            color: page.theme.fg
        }
        // The two ways, in one segmented control (as Practice's sections).
        Rectangle {
            id: ways
            objectName: "speakWays"
            anchors.horizontalCenter: parent.horizontalCenter
            y: 56
            width: Math.min(parent.width - 32, 460)
            height: 48
            radius: height / 2
            color: page.theme.pop
            border.color: page.theme.line
            readonly property real part: (width - 8) / 2
            // Both names in one size, small enough for the longer.
            readonly property real longest: [qsTr("Repeat After Me"), qsTr("Conversation")].reduce((w, t) => Math.max(w, wayWords.advanceWidth(t)), 1)
            FontMetrics { id: wayWords; font.family: Qt.application.font.family; font.pixelSize: page.theme.small + 1; font.weight: Font.DemiBold }
            Rectangle {
                x: 4 + (page.talk ? ways.part : 0)
                y: 4
                width: ways.part
                height: ways.height - 8
                radius: height / 2
                color: page.theme.accent
                Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
            }
            Row {
                x: 4
                Repeater {
                    model: [{ mode: "repeat", text: qsTr("Repeat After Me"), id: "speakRepeat" },
                            { mode: "talk", text: qsTr("Conversation"), id: "speakConversation" }]
                    delegate: AbstractButton {
                        id: way
                        required property var modelData
                        objectName: modelData.id
                        width: ways.part
                        height: ways.height
                        background: Item {}
                        Accessible.name: modelData.text
                        contentItem: Label {
                            text: way.modelData.text
                            font.pixelSize: Math.max(9, Math.floor((page.theme.small + 1) * Math.min(1, (ways.part - 28) / ways.longest)))
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: (way.modelData.mode === "talk") === page.talk ? page.theme.accentText : page.theme.muted
                        }
                        onClicked: page.app.setSpeakMode(modelData.mode)
                    }
                }
            }
        }
    }

    component Box: Rectangle {
        default property alias content: inside.data
        width: parent ? parent.width : 0
        implicitHeight: inside.implicitHeight + 32
        radius: 14
        color: page.theme.pop
        border.color: page.theme.line
        ColumnLayout {
            id: inside
            x: 16
            y: 16
            width: parent.width - 32
            spacing: 10
        }
    }

    GridLayout {
        anchors.fill: parent
        columns: page.wide ? 2 : 1
        rowSpacing: 0
        columnSpacing: 0

        Flickable {
            id: scroll
            objectName: "speakScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: words.height + 32
            // The newest words of the conversation in view, unless earlier ones are being read.
            property bool newest: true
            readonly property bool talk: page.talk
            onTalkChanged: { newest = true; Qt.callLater(toEnd) }
            onMovementEnded: newest = contentY > contentHeight - height - 48
            onContentHeightChanged: Qt.callLater(toEnd)
            onHeightChanged: Qt.callLater(toEnd)
            function toEnd() { if (talk && newest) contentY = Math.max(0, contentHeight - height) }

            Column {
                id: words
                anchors.horizontalCenter: parent.horizontalCenter
                y: 16
                width: Math.min(parent.width - 32, 640)
                spacing: 14

                // ---- Repeat After Me
                Box {
                    visible: !page.talk
                    Label {
                        objectName: "speakFrom"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: page.p.own === true ? qsTr("A sentence to start with")
                              : (page.p.word || "").length > 0 ? qsTr("From your word list: %1").arg(page.p.word) : qsTr("From your word list")
                        font.pixelSize: page.theme.px(12)
                        font.weight: Font.DemiBold
                        color: page.theme.muted
                    }
                    Label {
                        objectName: "speakSentence"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        text: page.p.sentence || ""
                        font.family: page.theme.serif
                        font.pixelSize: page.theme.px(21)
                        lineHeight: 1.25
                        color: page.theme.fg
                    }
                    Label {
                        objectName: "speakTranslation"
                        Layout.fillWidth: true
                        visible: text.length > 0
                        wrapMode: Text.Wrap
                        text: page.p.translation || ""
                        font.pixelSize: page.theme.px(14)
                        color: page.theme.muted
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Button { objectName: "speakHearIt"; implicitHeight: 48; text: qsTr("Hear It"); enabled: !page.recording; onClicked: page.app.hearSpeakSentence() }
                        Button { objectName: "speakHearMe"; implicitHeight: 48; text: page.p.playing === true ? qsTr("Stop") : qsTr("Hear Me"); enabled: page.p.canHearMe === true; onClicked: page.app.hearMySpeaking() }
                        Button { objectName: "speakNext"; implicitHeight: 48; text: qsTr("Next Sentence"); enabled: !page.recording; onClicked: page.app.nextSpeakSentence() }
                    }
                }
                Box {
                    objectName: "speakResult"
                    visible: !page.talk && page.p.checked === true
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Icon { visible: (page.p.clear || 0) > 0; name: "check"; color: page.theme.accent; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
                        Label {
                            objectName: "speakResultTitle"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: page.p.title || ""
                            font.pixelSize: page.theme.px(16)
                            font.weight: Font.DemiBold
                            color: page.theme.fg
                        }
                    }
                    Repeater {
                        model: page.p.notes || []
                        delegate: Label {
                            required property string modelData
                            objectName: "speakNote"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            textFormat: Text.StyledText
                            text: modelData
                            font.pixelSize: page.theme.body
                            lineHeight: 1.2
                            color: page.theme.fg
                        }
                    }
                    Label {
                        objectName: "speakTipsComing"
                        visible: page.p.tipsComing === true
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Tips are on their way…")
                        font.pixelSize: page.theme.small
                        color: page.theme.muted
                    }
                }

                // ---- Conversation: mine on the right, the other side's on the left (a tap shows what it means).
                Box {
                    objectName: "speakTalkIntro"
                    visible: page.talk && turns.count === 0
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("A Live Conversation")
                        font.pixelSize: page.theme.px(18)
                        font.weight: Font.DemiBold
                        color: page.theme.fg
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Talk with Gemini as on the phone: it answers at once, and you can break in at any time. What you both say is written here.")
                        font.pixelSize: page.theme.body
                        lineHeight: 1.2
                        color: page.theme.fg
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("With a paid Gemini key, a minute costs a few cents.")
                        font.pixelSize: page.theme.small
                        color: page.theme.muted
                    }
                }
                Repeater {
                    model: turns
                    delegate: Item {
                        id: turn
                        required property int index
                        required property bool mine
                        required property string text
                        required property string note
                        required property string translation
                        required property bool meaning
                        visible: page.talk
                        width: words.width
                        height: bubble.height
                        Rectangle {
                            id: bubble
                            objectName: turn.mine ? "speakMine" : "speakTheirs"
                            readonly property real most: turn.width * 0.82
                            anchors.right: turn.mine ? parent.right : undefined
                            anchors.left: turn.mine ? undefined : parent.left
                            width: Math.min(most, Math.max(spoken.implicitWidth, under.visible ? under.implicitWidth : 0) + 28 + (turn.mine ? 0 : hear.width))
                            height: inBubble.height + 24
                            radius: 14
                            color: turn.mine ? Qt.tint(page.theme.pop, Qt.rgba(page.theme.accent.r, page.theme.accent.g, page.theme.accent.b, 0.2)) : page.theme.pop
                            border.color: page.theme.line
                            TapHandler {
                                enabled: !turn.mine
                                onTapped: page.app.toggleSpeakMeaning(turn.index)
                            }
                            Column {
                                id: inBubble
                                x: 14
                                y: 12
                                width: parent.width - 28 - (turn.mine ? 0 : hear.width - 10)
                                spacing: 8
                                Label {
                                    id: spoken
                                    objectName: "speakBubbleText"
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    text: turn.text
                                    textFormat: Text.PlainText
                                    font.pixelSize: page.theme.px(16)
                                    color: page.theme.fg
                                }
                                Rectangle { visible: under.visible; width: parent.width; height: 1; color: page.theme.line }
                                Label {
                                    id: under
                                    objectName: "speakBubbleNote"
                                    visible: turn.mine ? turn.note.length > 0 : turn.meaning
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    text: turn.mine ? turn.note : turn.translation || "…"
                                    textFormat: turn.mine ? Text.StyledText : Text.PlainText
                                    font.pixelSize: page.theme.px(13)
                                    color: turn.mine ? page.theme.fg : page.theme.muted
                                }
                            }
                            IconButton {
                                id: hear
                                objectName: "speakHearTurn"
                                visible: !turn.mine
                                anchors.right: parent.right
                                theme: page.theme
                                iconName: "speaker"
                                iconColor: page.theme.muted
                                text: qsTr("Hear It")
                                enabled: !page.talking   // the microphone would hear it
                                onClicked: page.app.hearSpeakTurn(turn.index)
                            }
                        }
                    }
                }
                Button {
                    objectName: "speakStartOver"
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: page.talk && turns.count > 0 && !page.talking
                    flat: true
                    implicitHeight: 48
                    text: qsTr("Start Over")
                    onClicked: page.app.startSpeakOver()
                }
                // Sideways the microphone's side is too low for it.
                Label {
                    objectName: "speakRecordingsBeside"
                    width: parent.width
                    visible: page.wide
                    wrapMode: Text.Wrap
                    text: page.whereItGoes
                    font.pixelSize: page.theme.px(12)
                    color: page.theme.muted
                }
            }
        }

        // ---- What went wrong, the microphone, and (upright) where the recording goes. It scrolls when it is taller than
        // its room: a small phone held sideways, with large text.
        Flickable {
            id: side
            objectName: "speakSide"
            Layout.fillWidth: !page.wide
            Layout.preferredWidth: page.wide ? 262 : -1
            Layout.fillHeight: page.wide
            Layout.preferredHeight: page.wide ? -1 : sideColumn.implicitHeight + 24
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: Math.max(height, sideColumn.implicitHeight + 24)
            interactive: contentHeight > height

            ColumnLayout {
                id: sideColumn
                x: 16
                y: 8
                width: side.width - 32
                height: page.wide ? side.contentHeight - 16 : implicitHeight
                spacing: 8
                Item { visible: page.wide; Layout.fillHeight: true }
                Label {
                    objectName: "speakProblem"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: page.p.missing || page.p.problem || page.app.message
                    font.pixelSize: page.theme.px(14)
                    color: page.theme.fg
                }
                Button {
                    objectName: "speakSettings"
                    Layout.alignment: Qt.AlignHCenter
                    visible: (page.p.missing || "").length > 0
                    implicitHeight: 48
                    text: qsTr("Settings")
                    onClicked: page.settingsRequested()
                }
                AbstractButton {
                    id: mic
                    objectName: "speakMic"
                    visible: !page.noRoomForMic
                    Layout.alignment: Qt.AlignHCenter
                    implicitWidth: 100
                    implicitHeight: 100
                    enabled: (page.p.missing || "").length === 0
                    focusPolicy: Qt.NoFocus
                    Accessible.name: page.p.button || ""
                    onClicked: page.app.speakButton()
                    background: Item {
                        // Around the button while it listens or talks: as loud as the voice.
                        Rectangle {
                            anchors.centerIn: parent
                            visible: page.recording || page.p.state === "listening" || page.p.state === "speaking"
                            width: 82 + 18 * Math.min(1, page.app.speakLevel)
                            height: width
                            radius: width / 2
                            color: page.theme.accent
                            opacity: 0.28
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 76
                            height: 76
                            radius: 38
                            color: !mic.enabled ? page.theme.line : mic.pressed ? Qt.darker(page.theme.accent, 1.12) : page.theme.accent
                        }
                    }
                    contentItem: Item {
                        Icon {
                            anchors.centerIn: parent
                            visible: page.p.state === "ready"
                            name: "mic"
                            scale: 1.4
                            color: mic.enabled ? page.theme.accentText : page.theme.muted
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            visible: page.recording || page.p.state === "listening" || page.p.state === "speaking"
                            width: 24
                            height: 24
                            radius: 5
                            color: page.theme.accentText
                        }
                        BusyIndicator {
                            anchors.centerIn: parent
                            visible: page.p.state === "asking" || page.p.state === "connecting"
                            running: visible
                            width: 44
                            height: 44
                            palette.dark: page.theme.accentText
                        }
                    }
                }
                Label {
                    objectName: "speakMicText"
                    visible: mic.visible
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: page.p.button || ""
                    font.pixelSize: page.theme.px(14)
                    color: page.theme.muted
                }
                Label {
                    objectName: "speakRecordings"
                    visible: !page.wide
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: page.whereItGoes
                    font.pixelSize: page.theme.px(12)
                    color: page.theme.muted
                }
                Item { visible: page.wide; Layout.fillHeight: true }
            }
        }
    }
}
