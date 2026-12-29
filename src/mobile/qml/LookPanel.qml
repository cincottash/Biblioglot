// Text and Layout (the reader's Aa button), as on the desktop: where the changes go (all books, the book's language,
// this book), the text size, line spacing, margins, font, justification, hyphenation; the page-turn animation (all
// books); the theme.
//
// A sheet over the lower half of the screen, its bar dragged like the other sheets' (the owner's request, 2026-12-28):
// the page stays in sight above it and shows each change at once. Before, a window covered the page, so a change of the
// line spacing couldn't be seen. One line for each setting, its control at the right, and every number changed the same
// way (the owner's report, 2026-12-28: "why is the text size a plus or minus, while line spacing, page width are
// sliders? It should be consistent").
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

WordSheet {
    id: panel
    signal settingsRequested()
    property bool sliders: false   // PREVIEW ONLY: variant B
    readonly property var look: app ? app.look : ({})
    readonly property real controlWidth: Math.min(sliders ? 220 : 190, Math.max(150, (width - 56) * (sliders ? 0.6 : 0.52)))
    // What fits on a line, in the size of the text: a page width or two pages only mean something on a wide screen.
    readonly property real ems: parent && app ? (parent.width - 2 * app.margins) / (20 * app.textSize / 100) : 0

    option: "lookSheetPct"
    resizerName: "lookResizer"
    maxShare: 0.5
    dim: false

    component Row: RowLayout {
        property alias label: name.text
        Layout.fillWidth: true
        Layout.minimumHeight: 48
        spacing: 12
        Label {
            id: name
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.pixelSize: panel.theme.body
            color: panel.theme.fg
        }
    }
    component Toggle: Switch {
        padding: 0
        // Its picture ends where the controls over it end (its own box is a little wider).
        Layout.rightMargin: indicator ? indicator.x + indicator.width - width : 0
    }
    component Head: Label {
        Layout.topMargin: 10
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.pixelSize: panel.theme.px(12)
        font.weight: Font.DemiBold
        font.letterSpacing: 1
        color: panel.theme.muted
    }
    component End: AbstractButton {
        id: end
        property bool minus: false
        width: 48
        height: 40
        autoRepeat: true
        focusPolicy: Qt.NoFocus
        contentItem: Label {
            text: end.minus ? "−" : "+"
            font.pixelSize: 22
            color: panel.theme.fg
            opacity: end.enabled ? 1 : 0.35
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle { radius: 20; color: end.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.22) : "transparent" }
    }
    // A number: − value +. A finger held on either end goes on.
    component Number: Item {
        id: number
        property real value: 0
        property real from: 0
        property real to: 100
        property real step: 10
        property string unit: "%1 %"
        property string name
        signal chosen(int v)
        Layout.preferredWidth: panel.controlWidth
        Layout.preferredHeight: 40
        readonly property real shown: panel.sliders && slider.pressed ? slider.value : value
        Rectangle {
            visible: !panel.sliders
            anchors.fill: parent
            radius: 20
            color: panel.theme.surface
            border.color: panel.theme.line
            End { objectName: number.name + "Less"; minus: true; enabled: number.value > number.from; Accessible.name: "−"; onClicked: number.chosen(Math.max(number.from, Math.ceil(number.value / number.step - 1) * number.step)) }
            Label { objectName: number.name + "Value"; anchors.centerIn: parent; text: number.unit.arg(Math.round(number.value)); font.pixelSize: panel.theme.body; color: panel.theme.fg }
            End { objectName: number.name + "More"; anchors.right: parent.right; enabled: number.value < number.to; Accessible.name: "+"; onClicked: number.chosen(Math.min(number.to, Math.floor(number.value / number.step + 1) * number.step)) }
        }
        RowLayout {
            visible: panel.sliders
            anchors.fill: parent
            spacing: 4
            Slider { id: slider; Layout.fillWidth: true; from: number.from; to: number.to; stepSize: number.step; value: number.value; onMoved: number.chosen(Math.round(value)) }
            Label { Layout.preferredWidth: 48; horizontalAlignment: Text.AlignRight; text: number.unit.arg(Math.round(number.shown)); font.pixelSize: panel.theme.small; color: panel.theme.fg }
        }
    }
    component Pick: ComboBox {
        Layout.preferredWidth: panel.controlWidth
        implicitHeight: 40
        textRole: "name"
        valueRole: "key"
        font.pixelSize: panel.theme.body
        property string chosen
        currentIndex: { const m = model; for (let i = 0; i < count; ++i) if (m[i].key === chosen) return i; return 0 }
    }

    Row {
        label: qsTr("Apply To")
        Pick {
            objectName: "lookScope"
            chosen: panel.look.scope || "all"
            model: {
                const m = [{"key": "all", "name": qsTr("All Books")}]
                const l = panel.look.languageName || ""
                if (l.length > 0) m.push({"key": "language", "name": qsTr("%1 Books").arg(l)})
                if (panel.app && panel.app.reading) m.push({"key": "book", "name": qsTr("This Book")})
                return m
            }
            onActivated: (i) => panel.app.setLookScope(model[i].key)
        }
    }
    Row { label: qsTr("Text Size"); Number { name: "lookSize"; from: 60; to: 250; step: 10; value: panel.app.textSize; onChosen: (v) => panel.app.textSize = v } }
    Row { label: qsTr("Line Spacing"); Number { name: "lookSpacing"; from: 100; to: 250; step: 10; value: panel.look.line_spacing_pct || 150; onChosen: (v) => panel.app.setLook("line_spacing_pct", v) } }
    Row { label: qsTr("Margins"); Number { name: "lookMargins"; from: 0; to: 80; step: 4; unit: "%1"; value: panel.app.margins; onChosen: (v) => panel.app.margins = v } }
    Row {
        label: qsTr("Page Width")
        visible: panel.ems > 32
        Number { name: "lookPageWidth"; from: 16; to: 60; step: 2; unit: "%1"; value: panel.look.page_width_em || 33; onChosen: (v) => panel.app.setLook("page_width_em", v) }
    }
    Row {
        label: qsTr("Font")
        Pick {
            objectName: "lookFont"
            chosen: panel.look.font || ""
            model: panel.opened && panel.app ? panel.app.fonts() : []
            onActivated: (i) => panel.app.setLook("font", model[i].key)
        }
    }
    Row { label: qsTr("Justify Text"); Toggle { objectName: "lookJustify"; checked: panel.look.justify === true; onToggled: panel.app.setLook("justify", checked) } }
    Row { label: qsTr("Hyphenate"); Toggle { objectName: "lookHyphenate"; checked: panel.look.hyphenate === true; onToggled: panel.app.setLook("hyphenate", checked) } }
    // Two pages side by side when the screen is wide enough (a tablet, a phone turned on its side).
    Row {
        label: qsTr("Pages Side by Side")
        visible: panel.ems > 32
        Pick {
            objectName: "lookColumns"
            chosen: panel.look.columns || "auto"
            model: [{"key": "auto", "name": qsTr("Automatic")}, {"key": "one", "name": qsTr("One")}, {"key": "two", "name": qsTr("Two")}]
            onActivated: (i) => panel.app.setLook("columns", model[i].key)
        }
    }
    Button { objectName: "resetBook"; Layout.fillWidth: true; visible: panel.look.bookOwn === true; text: qsTr("Reset This Book"); onClicked: panel.app.resetLook("book") }
    Button { objectName: "resetLanguage"; Layout.fillWidth: true; visible: panel.look.languageOwn === true; text: qsTr("Reset %1 Books").arg(panel.look.languageName || ""); onClicked: panel.app.resetLook("language") }

    Head { text: qsTr("PAGE TURNS (ALL BOOKS)") }
    Row {
        label: qsTr("Animation")
        Pick {
            objectName: "turnStyle"
            chosen: panel.look.pageTurn || "none"
            model: panel.app ? panel.app.pageTurnStyles() : []
            onActivated: (i) => panel.app.setPageTurn(model[i].key, panel.look.pageTurnMs, panel.look.pageTurnMotion)
        }
    }
    Row {
        label: qsTr("Duration")
        visible: panel.look.pageTurn !== "none"
        Number { name: "turnDuration"; from: 100; to: 1000; step: 50; unit: "%1 ms"; value: panel.look.pageTurnMs || 300; onChosen: (v) => panel.app.setPageTurn(panel.look.pageTurn, v, panel.look.pageTurnMotion) }
    }
    Row {
        label: qsTr("Motion")
        visible: panel.look.pageTurn !== "none"
        Pick {
            objectName: "turnMotion"
            chosen: panel.look.pageTurnMotion || "smooth"
            model: panel.app ? panel.app.pageTurnMotions() : []
            onActivated: (i) => panel.app.setPageTurn(panel.look.pageTurn, panel.look.pageTurnMs, model[i].key)
        }
    }

    Head { text: qsTr("THEME") }
    // Made once the sheet is up (60 themes).
    Loader {
        id: themes
        property bool wanted: false
        Connections { target: panel; function onOpened() { themes.wanted = true } }
        Layout.fillWidth: true
        Layout.preferredHeight: item ? item.contentHeight : 0
        active: wanted
        asynchronous: true
        sourceComponent: ThemeList {
            objectName: "themeList"
            interactive: false
            app: panel.app
            theme: panel.theme
        }
    }
    Button { text: qsTr("Settings…"); flat: true; onClicked: { panel.close(); panel.settingsRequested() } }
}
