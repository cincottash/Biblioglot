// Translate With (the owner's request, 2026-12-28, as on the desktop): the engines that can translate this word or
// passage; the one whose answer shows is filled. Hidden when there is no other to choose. They stay at the sheet's
// bottom, also under a long entry (WordSheet's foot; the owner's choice, 2026-12-28).
import QtQuick
import QtQuick.Controls

Flow {
    id: pills
    property var theme
    property var engines: []      // {key, provider, label, current}
    property string prefix: ""    // the tests' names
    signal chosen(string provider)

    objectName: prefix + "Engines"
    visible: (engines || []).some(e => e.current !== true)
    spacing: 8
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Translate With")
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
