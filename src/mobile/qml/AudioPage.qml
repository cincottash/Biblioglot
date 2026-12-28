// Now Playing: the audiobook's cover, its place in the chapter (drag it), the chapter before and after, 15 seconds back and 30
// on, the speed and the sleep timer; its chapters in the list at the top right. Left, the sound goes on (AudioBar).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: page
    objectName: "audioPage"
    property MobileApp app
    property Theme theme
    readonly property var audio: app.audio
    readonly property bool wide: width > height   // sideways: the cover beside the buttons
    signal closeRequested()

    // Closed from Android's controls or its folder taken off the list: nothing to show here.
    Connections {
        target: page.audio
        function onChanged() { if (!page.audio.chosen) page.closeRequested() }
    }

    background: Rectangle { color: page.theme.bg }
    header: Item {
        height: 56
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 4
            anchors.rightMargin: 4
            IconButton { objectName: "audioPageClose"; theme: page.theme; iconName: "chevronDown"; text: qsTr("Back"); onClicked: page.closeRequested() }
            Label { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: qsTr("Now Playing"); elide: Text.ElideRight; font.pixelSize: page.theme.small + 1; font.weight: Font.DemiBold; color: page.theme.fg }
            IconButton {
                objectName: "audioChaptersButton"
                theme: page.theme
                iconName: "toc"
                text: qsTr("Chapters")
                enabled: page.audio.chapters.length > 1
                opacity: enabled ? 1 : 0.35
                onClicked: chapterSheet.open()
            }
        }
    }

    component SkipButton: ToolButton {
        id: skip
        property int seconds: 15
        property bool back: true
        implicitWidth: 60
        implicitHeight: 64
        enabled: page.audio.ready
        opacity: enabled ? 1 : 0.4
        Accessible.name: (back ? qsTr("%1 Seconds Back") : qsTr("%1 Seconds On")).arg(seconds)
        contentItem: Item {
            Icon { id: arrow; anchors.horizontalCenter: parent.horizontalCenter; y: 4; width: 28; height: 28; name: skip.back ? "skipBack" : "skipOn"; color: page.theme.fg }
            Label { anchors.horizontalCenter: parent.horizontalCenter; anchors.top: arrow.bottom; anchors.topMargin: 1; text: skip.seconds; font.pixelSize: 12; font.weight: Font.DemiBold; color: page.theme.fg }
        }
        background: Rectangle { radius: 16; color: skip.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.18) : "transparent" }
        onClicked: page.audio.skip(back ? -seconds : seconds)
    }
    component Pill: Button {
        id: pill
        property string iconName: ""
        implicitHeight: 46
        leftPadding: 18
        rightPadding: 18
        font.pixelSize: page.theme.body
        font.weight: Font.Medium
        enabled: page.audio.ready
        contentItem: Item {
            implicitWidth: face.implicitWidth
            implicitHeight: face.implicitHeight
            Row {
                id: face
                anchors.centerIn: parent
                spacing: 8
                Icon { visible: pill.iconName.length > 0; anchors.verticalCenter: parent.verticalCenter; width: 18; height: 18; name: pill.iconName; color: page.theme.fg }
                Label { anchors.verticalCenter: parent.verticalCenter; text: pill.text; font: pill.font; color: page.theme.fg }
            }
        }
        background: Rectangle { radius: height / 2; color: pill.down ? page.theme.surface : "transparent"; border.color: page.theme.line; opacity: pill.enabled ? 1 : 0.5 }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: Math.max(height, parts.implicitHeight + 24)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        GridLayout {
            id: parts
            width: Math.min(flick.width - 56, page.wide ? 860 : 480)
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(8, page.wide ? (flick.height - implicitHeight) / 2 : 16)
            columns: page.wide ? 2 : 1
            columnSpacing: 32
            rowSpacing: 0

            AudioCover {
                objectName: "audioCover"
                // As large as leaves the buttons on the screen.
                readonly property real side: page.wide ? Math.max(120, Math.min(flick.height - 24, flick.width * 0.38, 420))
                                                       : Math.max(140, Math.min(parts.width, flick.height - controls.implicitHeight - 60, 420))
                Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                Layout.preferredWidth: side
                Layout.preferredHeight: side
                theme: page.theme
                title: page.audio.title
                author: page.audio.author
                picture: page.audio.cover
            }
            ColumnLayout {
                id: controls
                Layout.fillWidth: true
                Layout.topMargin: page.wide ? 0 : 22
                spacing: 0
                Label {
                    objectName: "audioTitle"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: page.audio.title
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    font.pixelSize: page.theme.px(21)
                    font.weight: Font.DemiBold
                    color: page.theme.fg
                }
                Label {
                    objectName: "audioPlace"
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    visible: text.length > 0
                    horizontalAlignment: Text.AlignHCenter
                    text: page.audio.place
                    wrapMode: Text.Wrap
                    font.pixelSize: page.theme.body
                    color: page.theme.muted
                }
                Label {
                    objectName: "audioProblem"
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    visible: text.length > 0
                    horizontalAlignment: Text.AlignHCenter
                    text: page.audio.problem
                    wrapMode: Text.Wrap
                    font.pixelSize: page.theme.body
                    color: "#C0392B"
                }
                // The chapter's time: touched or dragged anywhere on it.
                Item {
                    id: line
                    objectName: "audioLine"
                    Layout.fillWidth: true
                    Layout.topMargin: page.wide ? 4 : 12
                    implicitHeight: 34
                    property double drag: -1
                    readonly property double shown: drag >= 0 ? drag : page.audio.length > 0 ? Math.max(0, Math.min(1, page.audio.at / page.audio.length)) : 0
                    Accessible.role: Accessible.Slider
                    Accessible.name: qsTr("Place in the Chapter")
                    Rectangle {
                        id: track
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: 6
                        radius: 3
                        color: page.theme.line
                        Rectangle { width: Math.max(height, parent.width * line.shown); height: parent.height; radius: 3; color: page.theme.accent; visible: page.audio.ready }
                        Rectangle { visible: line.drag >= 0; x: parent.width * line.shown - width / 2; anchors.verticalCenter: parent.verticalCenter; width: 18; height: 18; radius: 9; color: page.theme.accent }
                    }
                    MouseArea {
                        anchors.fill: parent
                        anchors.topMargin: -8
                        anchors.bottomMargin: -4
                        enabled: page.audio.ready && page.audio.length > 0
                        preventStealing: true
                        function part(x) { return Math.max(0, Math.min(1, x / width)) }
                        onPressed: (e) => line.drag = part(e.x)
                        onPositionChanged: (e) => line.drag = part(e.x)
                        onReleased: { const to = line.drag * page.audio.length; line.drag = -1; page.audio.goTo(to) }
                        onCanceled: line.drag = -1
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { objectName: "audioAt"; text: line.drag >= 0 ? page.audio.clock(line.drag * page.audio.length) : page.audio.atText; font.pixelSize: page.theme.small; color: page.theme.muted }
                    Item { Layout.fillWidth: true }
                    Label { objectName: "audioLength"; text: page.audio.lengthText; font.pixelSize: page.theme.small; color: page.theme.muted }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: page.wide ? 4 : 16
                    spacing: 0
                    IconButton { objectName: "audioPrevious"; theme: page.theme; iconName: "previousChapter"; text: qsTr("Previous Chapter"); enabled: page.audio.ready; onClicked: page.audio.previous() }
                    Item { Layout.fillWidth: true }
                    SkipButton { objectName: "audioBack"; back: true; seconds: 15 }
                    Item { Layout.fillWidth: true }
                    RoundButton {
                        id: play
                        objectName: "audioPlay"
                        readonly property int side: page.wide ? 64 : 76
                        Layout.preferredWidth: side
                        Layout.preferredHeight: side
                        enabled: page.audio.ready
                        Accessible.name: page.audio.playing ? qsTr("Pause") : qsTr("Play")
                        contentItem: Item { Icon { anchors.centerIn: parent; width: 34; height: 34; name: page.audio.playing ? "pause" : "play"; color: page.theme.accentText } }
                        background: Rectangle { radius: width / 2; color: page.theme.accent; opacity: !play.enabled ? 0.5 : play.down ? 0.85 : 1 }
                        onClicked: page.audio.toggle()
                    }
                    Item { Layout.fillWidth: true }
                    SkipButton { objectName: "audioOn"; back: false; seconds: 30 }
                    Item { Layout.fillWidth: true }
                    IconButton { objectName: "audioNext"; theme: page.theme; iconName: "nextChapter"; text: qsTr("Next Chapter"); enabled: page.audio.ready && page.audio.chapter + 1 < page.audio.chapters.length; opacity: enabled ? 1 : 0.35; onClicked: page.audio.next() }
                }
                Flow {
                    id: pills
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: page.wide ? 6 : 20
                    Layout.fillWidth: true   // one under the other when they have no room side by side
                    Layout.maximumWidth: Math.ceil(speedPill.implicitWidth + sleepPill.implicitWidth + spacing)
                    spacing: 10
                    Pill { id: speedPill; objectName: "audioSpeed"; text: qsTr("Speed %1").arg(page.audio.speedText); onClicked: speedMenu.popup(speedPill, 0, -speedMenu.height - 6) }
                    Pill {
                        id: sleepPill
                        objectName: "audioSleep"
                        iconName: "moon"
                        text: page.audio.sleepText.length > 0 ? qsTr("Sleep Timer: %1").arg(page.audio.sleepText) : qsTr("Sleep Timer")
                        onClicked: sleepMenu.popup(sleepPill, 0, -sleepMenu.height - 6)
                    }
                }
            }
        }
    }

    Menu {
        id: speedMenu
        objectName: "audioSpeedMenu"
        Repeater {
            model: [75, 90, 100, 110, 125, 150, 175, 200, 250, 300]
            delegate: MenuItem {
                required property int modelData
                objectName: "speed-" + modelData
                text: Number(modelData / 100).toLocaleString(Qt.locale(), "f", modelData % 10 ? 2 : 1)
                checkable: true
                checked: page.audio.speed === modelData
                onTriggered: page.audio.speed = modelData
            }
        }
    }
    Menu {
        id: sleepMenu
        objectName: "audioSleepMenu"
        MenuItem { objectName: "sleep-off"; text: qsTr("Off"); checkable: true; checked: page.audio.sleepText.length === 0; onTriggered: page.audio.sleepAfter(0) }
        Repeater {
            model: [5, 10, 15, 30, 45, 60, 90]
            delegate: MenuItem {
                required property int modelData
                objectName: "sleep-" + modelData
                text: qsTr("%1 Minutes").arg(modelData)
                onTriggered: page.audio.sleepAfter(modelData)
            }
        }
        MenuItem { objectName: "sleep-chapter"; text: qsTr("End of Chapter"); checkable: true; checked: page.audio.sleepAtChapterEnd; onTriggered: page.audio.sleepAtEndOfChapter() }
    }

    // The chapters, from the bottom of the screen: tap one to hear it.
    Drawer {
        id: chapterSheet
        objectName: "audioChapterSheet"
        edge: Qt.BottomEdge
        width: parent ? parent.width : 400
        height: parent ? Math.min(parent.height * 0.75, 90 + chapterList.count * 52 + page.app.safeBottom) : 500
        topPadding: 0
        bottomPadding: page.app.safeBottom
        leftPadding: page.app.safeLeft    // clear of the camera and of the buttons beside a phone on its side
        rightPadding: page.app.safeRight
        background: Rectangle { color: page.theme.pop; radius: 18; Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 18; color: parent.color } }
        onAboutToShow: chapterList.positionViewAtIndex(Math.max(0, page.audio.chapter), ListView.Center)
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            GrabBar { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 8; tone: page.theme.muted }
            Label { Layout.leftMargin: 18; Layout.topMargin: 8; Layout.bottomMargin: 6; text: qsTr("Chapters"); font.pixelSize: page.theme.body + 1; font.weight: Font.DemiBold; color: page.theme.fg }
            ListView {
                id: chapterList
                objectName: "audioChapterList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: page.audio.chapters
                delegate: ItemDelegate {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool now: index === page.audio.chapter
                    width: ListView.view.width
                    implicitHeight: Math.max(52, name.implicitHeight + 20)
                    leftPadding: 18
                    rightPadding: 18
                    contentItem: RowLayout {
                        spacing: 12
                        Label { id: name; Layout.fillWidth: true; text: row.modelData.name; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; font.pixelSize: page.theme.body; font.weight: row.now ? Font.DemiBold : Font.Normal; color: row.now ? page.theme.accent : page.theme.fg }
                        Label { text: row.modelData.length; font.pixelSize: page.theme.small; color: page.theme.muted }
                    }
                    background: Rectangle { color: row.now ? Qt.rgba(page.theme.accent.r, page.theme.accent.g, page.theme.accent.b, 0.14) : row.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent" }
                    onClicked: { page.audio.goToChapter(row.index); chapterSheet.close() }
                }
            }
        }
    }
}
