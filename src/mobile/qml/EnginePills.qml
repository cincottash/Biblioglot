// Translate With (the owner's request, 2026-12-28, as on the desktop): the engines that can translate this word or
// passage; the one whose answer shows is filled. Hidden when there is no other to choose.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: pills
    property var theme
    property var engines: []      // {key, provider, label, current}
    property string prefix: ""    // the tests' names
    signal chosen(string provider)

    objectName: prefix + "Engines"
    visible: (engines || []).some(e => e.current !== true)
    spacing: 4
    Label {
        text: qsTr("Translate With")
        font.pixelSize: 12
        color: pills.theme ? pills.theme.muted : "gray"
    }
    Flow {
        Layout.fillWidth: true
        spacing: 8
        Repeater {
            model: pills.engines || []
            delegate: Button {
                required property var modelData
                objectName: pills.prefix + "Engine-" + modelData.key
                text: modelData.label
                highlighted: modelData.current === true
                onClicked: if (modelData.current !== true) pills.chosen(modelData.provider)
            }
        }
    }
}
