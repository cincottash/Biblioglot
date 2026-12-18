// The read-aloud settings, the same as Settings › Audio, for one language: the speed, the volume, the voice, and a
// switch for what is read aloud by itself. In the translation sheet (the owner's request, 2026-12-06) and on a
// flashcard (2026-12-16: "make it the same UI settings as while reading for the voice stuff").
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

ColumnLayout {
    id: voice
    property MobileApp app
    property Theme theme
    property string language: ""
    // The names its parts are found by ("lookupVoice": lookupVoiceSpeed, lookupVoiceVolume, lookupVoice).
    property string prefix: "voice"
    // The switch: the option it turns on and off, its words and its own name.
    property string autoKey: "readWordsAloud"
    property string autoText: qsTr("Read Words Aloud When Translated")
    property string autoName: "readAloud"
    // Shown: the voices are listed only then.
    property bool open: true
    spacing: 2

    Label {
        text: qsTr("Speed: %1").arg(voSpeed.value === 0 ? qsTr("Normal") : (voSpeed.value > 0 ? "+" : "") + Math.round(voSpeed.value) + " %")
        font.pixelSize: voice.theme.small
        color: voice.theme.muted
    }
    Slider {
        id: voSpeed
        objectName: voice.prefix + "Speed"
        Layout.fillWidth: true
        from: -100; to: 100; stepSize: 10
        value: voice.app ? (voice.app.options.speechRate || 0) : 0
        onMoved: voice.app.setOption("speechRate", Math.round(value))
    }
    Label {
        text: qsTr("Volume: %1 %").arg(Math.round(voVolume.value))
        font.pixelSize: voice.theme.small
        color: voice.theme.muted
    }
    Slider {
        id: voVolume
        objectName: voice.prefix + "Volume"
        Layout.fillWidth: true
        from: 0; to: 100; stepSize: 1
        value: voice.app && voice.app.options.speechVolume !== undefined ? voice.app.options.speechVolume : 100
        onMoved: voice.app.setOption("speechVolume", Math.round(value))
    }
    RowLayout {
        Layout.fillWidth: true
        visible: voice.language.length > 0
        Label { text: qsTr("Voice"); font.pixelSize: voice.theme.small; color: voice.theme.muted }
        ComboBox {
            objectName: voice.prefix
            Layout.fillWidth: true
            textRole: "detail"
            valueRole: "name"
            model: { if (!voice.app || !voice.open) return []; voice.app.voicesRevision; return voice.app.voicesFor(voice.language) }
            currentIndex: { const v = voice.app ? voice.app.voiceFor(voice.language) : ""; for (let i = 0; i < count; ++i) if (model[i].name === v) return i; return 0 }
            onActivated: (i) => voice.app.setVoice(voice.language, model[i].name)
        }
    }
    Switch {
        objectName: voice.autoName
        Layout.fillWidth: true
        text: voice.autoText
        checked: voice.app ? voice.app.options[voice.autoKey] === true : false
        onToggled: voice.app.setOption(voice.autoKey, checked)
    }
}
