// The audiobook that plays, at the bottom of every other page (the owner's choice, 2026-12-28, "option 4B": the sound goes on
// when its page is left, with a small bar at the bottom): its name and place, 15 seconds back, play and pause. Tap it for the
// audiobook's page. While paused, × closes it; the place is kept.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Rectangle {
    id: bar
    property MobileApp app
    property Theme theme
    readonly property var audio: app.audio
    signal pageRequested()
    implicitHeight: Math.max(72, words.implicitHeight + 24)
    color: theme.surface

    Rectangle { width: parent.width; height: 1; color: bar.theme.line }
    TapHandler { onTapped: bar.pageRequested() }
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Show the Audiobook")
    Accessible.onPressAction: bar.pageRequested()

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 10
        AudioCover {
            Layout.preferredWidth: 48
            Layout.preferredHeight: 48
            theme: bar.theme
            title: bar.audio.title
            picture: bar.audio.cover
        }
        ColumnLayout {
            id: words
            Layout.fillWidth: true
            spacing: 1
            Label { objectName: "audioBarTitle"; Layout.fillWidth: true; text: bar.audio.title; elide: Text.ElideRight; font.pixelSize: bar.theme.small + 1; font.weight: Font.DemiBold; color: bar.theme.fg }
            Label { objectName: "audioBarPlace"; Layout.fillWidth: true; text: bar.audio.shortPlace; elide: Text.ElideRight; font.pixelSize: bar.theme.px(12) + 1; color: bar.theme.muted }
        }
        IconButton {
            objectName: "audioBarBack"
            theme: bar.theme
            iconName: "skipBack"
            text: qsTr("%1 Seconds Back").arg(15)
            enabled: bar.audio.ready
            onClicked: bar.audio.skip(-15)
        }
        RoundButton {
            id: play
            objectName: "audioBarPlay"
            Layout.preferredWidth: 48
            Layout.preferredHeight: 48
            enabled: bar.audio.ready
            Accessible.name: bar.audio.playing ? qsTr("Pause") : qsTr("Play")
            contentItem: Item { Icon { anchors.centerIn: parent; width: 22; height: 22; name: bar.audio.playing ? "pause" : "play"; color: bar.theme.accentText } }
            background: Rectangle { radius: width / 2; color: bar.theme.accent; opacity: !play.enabled ? 0.5 : play.down ? 0.85 : 1 }
            onClicked: bar.audio.toggle()
        }
        IconButton {
            objectName: "audioBarClose"
            visible: !bar.audio.playing
            theme: bar.theme
            iconName: "close"
            text: qsTr("Close the Audiobook")
            Layout.rightMargin: -8
            onClicked: bar.audio.close()
        }
    }
}
