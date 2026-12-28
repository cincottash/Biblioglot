// Statistics (as on the desktop, the owner's request, 2026-12-07): the dashboard's cards, two or more to a row (a wide
// one across two), over the days chosen and every book or one. A tap opens a card: a large chart (a tap on it says
// what is there), the other ways to show it, every figure. A long press picks a card up: it follows the finger and
// the others slide out of its way. Customize chooses the cards, how each is shown and its width, and locks them.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: stats
    property MobileApp app
    property Theme theme
    signal closeRequested()
    property var byId: ({})          // the cards shown, by id (app.dashboard())
    property var books: []
    property int bookId: 0
    property string opened: ""       // the card opened; empty: the cards
    readonly property var openedCard: opened !== "" && byId[opened] ? byId[opened] : null
    property var table: ({})
    property bool empty: false
    property bool customizing: false
    property var choices: []
    property double movedAt: 0       // when a carried card last took another's place (ms)
    readonly property int columns: Math.max(2, Math.floor((width - 24) / 190))
    readonly property int rangeDays: stats.app ? (stats.app.options.statsRangeDays !== undefined ? stats.app.options.statsRangeDays : 30) : 30
    readonly property bool locked: stats.app ? stats.app.options.statsLocked === true : false

    function rangeName(days) {
        return days === 7 ? qsTr("Last 7 Days") : days === 30 ? qsTr("Last 30 Days") : days === 90 ? qsTr("Last 90 Days")
             : days === 365 ? qsTr("Last Year") : qsTr("All Time")
    }
    function bookName() {
        for (let i = 0; i < books.length; ++i)
            if (books[i].id === bookId) return books[i].title
        return qsTr("All Books")
    }
    function refresh() {
        const list = stats.app.dashboard(stats.bookId)
        const map = {}
        for (let i = 0; i < list.length; ++i) map[list[i].id] = list[i]
        byId = map
        books = stats.app.statsBooks()
        empty = stats.app.statistics().empty === true
        // The cards keep their items: one hidden is taken out, one shown is put in, the rest are moved into the order
        // (so the others slide into place, and nothing is made again).
        for (let i = cardModel.count - 1; i >= 0; --i)
            if (!map[cardModel.get(i).cid]) cardModel.remove(i)
        for (let i = 0; i < list.length; ++i) {
            let j = -1
            for (let k = i; k < cardModel.count; ++k)
                if (cardModel.get(k).cid === list[i].id) { j = k; break }
            if (j < 0) cardModel.insert(i, { "cid": list[i].id })
            else if (j !== i) cardModel.move(j, i, 1)
        }
        if (opened !== "" && !map[opened]) opened = ""
        if (opened !== "") table = stats.app.statsTable(map[opened])
    }
    function open(id) {
        opened = id
        table = byId[id] ? stats.app.statsTable(byId[id]) : ({})
        bigChart.hover = -1
        markLabel.text = ""
        detail.contentY = 0
    }
    function step(by) {
        for (let i = 0; i < cardModel.count; ++i)
            if (cardModel.get(i).cid === opened) {
                const j = i + by
                if (j >= 0 && j < cardModel.count) open(cardModel.get(j).cid)
                return
            }
    }
    function saveOrder() {
        const ids = []
        for (let i = 0; i < cardModel.count; ++i) ids.push(cardModel.get(i).cid)
        stats.app.setStatsOrder(ids)
    }
    // Android's Back inside this screen first (Main.goBack): Customize closes, an opened card goes back to the cards.
    function backInside() {
        if (customizing) { customizing = false; return true }
        if (opened !== "") { opened = ""; return true }
        return false
    }
    Component.onCompleted: refresh()
    Connections {
        target: stats.app
        function onStatsLayoutChanged() { stats.refresh() }
    }

    ListModel { id: cardModel }

    background: Rectangle { color: stats.theme.bg }
    header: Rectangle {
        height: 56
        color: stats.theme.surface
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 4
            anchors.rightMargin: 4
            BarButton {
                objectName: "statsBack"
                text: stats.opened !== "" ? qsTr("‹ Cards") : qsTr("‹ Back")
                theme: stats.theme
                onClicked: stats.opened !== "" ? stats.opened = "" : stats.closeRequested()
            }
            Label {
                text: stats.openedCard ? stats.openedCard.title : qsTr("Statistics")
                font.pixelSize: stats.theme.title
                font.weight: Font.DemiBold
                color: stats.theme.fg
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            IconButton {
                objectName: "statsPrevious"
                visible: stats.opened !== ""
                theme: stats.theme
                iconName: "chevronLeft"
                text: qsTr("Previous Card")
                onClicked: stats.step(-1)
            }
            IconButton {
                objectName: "statsNext"
                visible: stats.opened !== ""
                theme: stats.theme
                iconName: "chevronRight"
                text: qsTr("Next Card")
                onClicked: stats.step(1)
            }
            IconButton {
                objectName: "statsCustomize"
                visible: stats.opened === ""
                theme: stats.theme
                iconName: "tune"
                text: qsTr("Choose the Cards")
                onClicked: {
                    stats.choices = stats.app.dashboardChoices()
                    stats.customizing = true
                }
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: stats.theme.line }
    }

    // A chip that opens a menu (the days counted, the book).
    component Chip: Button {
        id: chip
        flat: true
        font.pixelSize: stats.theme.px(14)
        implicitHeight: 40
        Layout.fillWidth: true   // narrower when the two have no room side by side
        Layout.maximumWidth: implicitWidth
        contentItem: RowLayout {
            spacing: 4
            Label {
                text: chip.text
                font: chip.font
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 12
                verticalAlignment: Text.AlignVCenter
                color: stats.theme.fg
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.maximumWidth: Math.min(220, implicitWidth)
            }
            Icon { name: "chevronDown"; color: stats.theme.muted; width: 16; height: 16 }
        }
        background: Rectangle { radius: 20; color: stats.theme.pop; border.color: stats.theme.line }
    }

    // ---------------------------------------------------------------- the cards
    Flickable {
        id: flick
        objectName: "statsCards"
        anchors.fill: parent
        // Left shown under an opened card (which covers it): hiding it left bits of its line icons drawn over the
        // header in the off-screen test pictures.
        enabled: stats.opened === ""
        contentHeight: body.implicitHeight + 32
        clip: true
        ColumnLayout {
            id: body
            x: 12
            y: 10
            width: parent.width - 24
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Chip {
                    objectName: "statsRange"
                    text: stats.rangeName(stats.rangeDays)
                    onClicked: rangeMenu.popup()
                    Menu {
                        id: rangeMenu
                        Repeater {
                            model: [7, 30, 90, 365, 0]
                            delegate: MenuItem {
                                required property int modelData
                                text: stats.rangeName(modelData)
                                checkable: true
                                checked: stats.rangeDays === modelData
                                onTriggered: {
                                    stats.app.setOption("statsRangeDays", modelData)
                                    stats.refresh()
                                }
                            }
                        }
                    }
                }
                Chip {
                    objectName: "statsBook"
                    text: stats.bookName()
                    onClicked: bookMenu.popup()
                    Menu {
                        id: bookMenu
                        MenuItem {
                            text: qsTr("All Books")
                            onTriggered: { stats.bookId = 0; stats.refresh() }
                        }
                        Repeater {
                            model: stats.books
                            delegate: MenuItem {
                                required property var modelData
                                text: modelData.title
                                onTriggered: { stats.bookId = modelData.id; stats.refresh() }
                            }
                        }
                    }
                }
            }

            Label {
                objectName: "statsEmpty"
                Layout.fillWidth: true
                visible: stats.empty
                wrapMode: Text.Wrap
                color: stats.theme.muted
                text: qsTr("Nothing yet. Reading time is counted as you turn pages; words come from translating and highlighting.")
            }

            Flow {
                id: flow
                Layout.fillWidth: true
                spacing: 10
                // The others slide out of the way of a card carried, and into the places of one hidden.
                move: Transition { NumberAnimation { properties: "x,y"; duration: 180; easing.type: Easing.OutCubic } }
                Repeater {
                    model: cardModel
                    delegate: Item {
                        id: slot
                        required property int index
                        required property string cid
                        readonly property var card: stats.byId[cid] || ({})
                        readonly property string value: card.value || ""   // (tests)
                        readonly property real unit: (flow.width - (stats.columns - 1) * flow.spacing) / stats.columns
                        objectName: "statCard:" + cid
                        width: card.wideNow ? Math.min(flow.width, unit * 2 + flow.spacing) : unit
                        height: Math.round(188 * (1 + (stats.theme.fontScale - 1) * 0.5))   // room for larger text

                        // Where it will land while it is carried.
                        Rectangle {
                            anchors.fill: parent
                            visible: area.held
                            radius: 14
                            color: Qt.rgba(stats.theme.accent.r, stats.theme.accent.g, stats.theme.accent.b, 0.08)
                            border.color: stats.theme.accent
                            border.width: 2
                        }
                        MouseArea {
                            id: area
                            property bool held: false
                            anchors.fill: parent
                            pressAndHoldInterval: 400
                            // (No preventStealing: with it MouseArea never starts its own drag. The page doesn't scroll
                            // while a card is carried: flick.interactive is off then.)
                            drag.target: held ? face : undefined
                            onClicked: if (!held) stats.open(slot.cid)
                            onPressAndHold: {
                                if (stats.locked) return
                                held = true
                                flick.interactive = false
                                stats.app.haptic("tick")
                            }
                            onReleased: if (held) drop()
                            onCanceled: if (held) drop()
                            function drop() {
                                held = false
                                flick.interactive = true
                                stats.saveOrder()
                            }

                            Rectangle {
                                id: face
                                width: slot.width
                                height: slot.height
                                radius: 14
                                color: stats.theme.pop
                                border.color: stats.theme.line
                                opacity: area.held ? 0.9 : 1
                                scale: area.held ? 1.04 : 1
                                Behavior on scale { NumberAnimation { duration: 120 } }
                                Drag.active: area.held
                                Drag.source: slot
                                Drag.hotSpot.x: width / 2
                                Drag.hotSpot.y: height / 2
                                states: State {
                                    when: area.held
                                    ParentChange { target: face; parent: stats.contentItem }
                                }
                                // Back onto its place, gliding.
                                transitions: Transition {
                                    ParentAnimation { NumberAnimation { properties: "x,y"; duration: 180; easing.type: Easing.OutCubic } }
                                }

                                Label {
                                    x: 14
                                    y: 12
                                    width: parent.width - 58
                                    text: slot.card.title || ""
                                    elide: Text.ElideRight
                                    fontSizeMode: Text.HorizontalFit
                                    minimumPixelSize: 11
                                    font.pixelSize: stats.theme.px(14)
                                    font.weight: Font.DemiBold
                                    color: stats.theme.fg
                                }
                                StatChart {
                                    x: 14
                                    y: 42
                                    width: parent.width - 28
                                    height: parent.height - 54
                                    card: slot.card
                                    style: slot.card.chosen || ""
                                    fg: stats.theme.fg
                                    muted: stats.theme.muted
                                    line: stats.theme.line
                                    accent: stats.theme.accent
                                    behind: stats.theme.pop
                                    dark: stats.theme.dark
                                    textScale: stats.theme.fontScale
                                }
                                IconButton {
                                    objectName: "statCardMenu"
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    width: 44
                                    height: 44
                                    theme: stats.theme
                                    iconName: "more"
                                    iconColor: stats.theme.muted
                                    text: qsTr("Card Options")
                                    onClicked: cardMenu.popup()
                                }
                            }
                        }
                        // A card carried over this one: it takes this one's place.
                        DropArea {
                            anchors.fill: parent
                            onEntered: (drag) => {
                                // Not while the others are still sliding: the card just passed would slide under the
                                // finger on its way and swap back.
                                if (Date.now() - stats.movedAt < 260) return
                                const from = drag.source.index
                                if (from === undefined || from === slot.index) return
                                cardModel.move(from, slot.index, 1)
                                stats.movedAt = Date.now()
                            }
                        }
                        Menu {
                            id: cardMenu
                            MenuItem { text: qsTr("Open"); onTriggered: stats.open(slot.cid) }
                            Menu {
                                title: qsTr("Show As")
                                enabled: (slot.card.styles || []).length > 1
                                Repeater {
                                    model: slot.card.styles || []
                                    delegate: MenuItem {
                                        required property var modelData
                                        text: modelData.name
                                        checkable: true
                                        checked: slot.card.chosen === modelData.key
                                        onTriggered: stats.app.setStatsCardStyle(slot.cid, modelData.key)
                                    }
                                }
                            }
                            MenuItem {
                                text: qsTr("Wide")
                                checkable: true
                                checked: slot.card.wideNow === true
                                onTriggered: stats.app.setStatsCardWide(slot.cid, checked)
                            }
                            MenuItem { text: qsTr("Move to the Start"); onTriggered: stats.app.moveStatsCard(slot.cid, true) }
                            MenuItem { text: qsTr("Move to the End"); onTriggered: stats.app.moveStatsCard(slot.cid, false) }
                            MenuItem { text: qsTr("Hide"); onTriggered: stats.app.setStatsCardShown(slot.cid, false) }
                        }
                    }
                }
            }
        }
    }
    // Near the top or bottom while carrying a card, the page scrolls.
    Timer {
        interval: 16
        repeat: true
        running: !flick.interactive && stats.opened === ""
        onTriggered: {
            for (let i = 0; i < flow.children.length; ++i) {
                const s = flow.children[i]
                if (!s.cid) continue
                for (let k = 0; k < s.children.length; ++k) {
                    const a = s.children[k]
                    if (a.held === true) {
                        const p = a.mapToItem(flick, a.mouseX, a.mouseY)
                        if (p.y < 60) flick.contentY = Math.max(0, flick.contentY - 8)
                        else if (p.y > flick.height - 60) flick.contentY = Math.min(flick.contentHeight - flick.height, flick.contentY + 8)
                    }
                }
            }
        }
    }

    // ---------------------------------------------------------------- a card opened
    Rectangle {
        anchors.fill: parent
        visible: stats.opened !== ""
        color: stats.theme.bg
        z: 1
    }
    Flickable {
        id: detail
        anchors.fill: parent
        visible: stats.opened !== ""
        z: 2
        contentHeight: detailBody.implicitHeight + 32
        clip: true
        ColumnLayout {
            id: detailBody
            x: 16
            y: 12
            width: parent.width - 32
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: stats.openedCard ? stats.openedCard.about : ""
                wrapMode: Text.Wrap
                color: stats.theme.muted
                font.pixelSize: stats.theme.px(14)
            }
            Flow {
                Layout.fillWidth: true
                spacing: 8
                visible: stats.openedCard !== null && (stats.openedCard.styles || []).length > 1
                Repeater {
                    model: stats.openedCard ? stats.openedCard.styles : []
                    delegate: Button {
                        required property var modelData
                        objectName: "statsStyle:" + modelData.key
                        text: modelData.name
                        flat: true
                        font.pixelSize: stats.theme.px(14)
                        implicitHeight: 40
                        readonly property bool chosen: stats.openedCard && stats.openedCard.chosen === modelData.key
                        contentItem: Label { text: parent.text; font: parent.font; color: stats.theme.fg; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                        background: Rectangle {
                            radius: 20
                            color: parent.chosen ? Qt.rgba(stats.theme.accent.r, stats.theme.accent.g, stats.theme.accent.b, 0.22) : stats.theme.pop
                            border.color: parent.chosen ? stats.theme.accent : stats.theme.line
                        }
                        onClicked: stats.app.setStatsCardStyle(stats.opened, modelData.key)
                    }
                }
            }
            StatChart {
                id: bigChart
                objectName: "statsBigChart"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(360, Math.max(260, stats.height * 0.42))
                card: stats.openedCard || ({})
                style: stats.openedCard ? stats.openedCard.chosen : ""
                large: true
                fg: stats.theme.fg
                muted: stats.theme.muted
                line: stats.theme.line
                accent: stats.theme.accent
                behind: stats.theme.bg
                dark: stats.theme.dark
                textScale: stats.theme.fontScale
                // A tap says what is under the finger.
                TapHandler {
                    onTapped: (point) => {
                        const i = bigChart.markAt(point.position.x, point.position.y)
                        bigChart.hover = i
                        markLabel.text = bigChart.markText(i)
                    }
                }
            }
            Label {
                id: markLabel
                objectName: "statsMark"
                Layout.fillWidth: true
                visible: text !== ""
                wrapMode: Text.Wrap
                color: stats.theme.fg
                font.pixelSize: stats.theme.px(15)
                font.weight: Font.DemiBold
            }
            // Every figure.
            Rectangle { Layout.fillWidth: true; height: 1; color: stats.theme.line }
            RowLayout {
                Layout.fillWidth: true
                Repeater {
                    model: stats.table.columns || []
                    delegate: Label {
                        required property string modelData
                        required property int index
                        Layout.fillWidth: index === 0
                        Layout.preferredWidth: index === 0 ? -1 : 90
                        horizontalAlignment: index > 0 && stats.table.numbers ? Text.AlignRight : Text.AlignLeft
                        text: modelData
                        color: stats.theme.muted
                        font.pixelSize: stats.theme.px(13)
                        elide: Text.ElideRight
                    }
                }
            }
            Repeater {
                objectName: "statsTable"
                model: stats.table.rows || []
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Repeater {
                        model: parent.modelData
                        delegate: Label {
                            required property string modelData
                            required property int index
                            Layout.fillWidth: index === 0
                            Layout.preferredWidth: index === 0 ? -1 : 90
                            horizontalAlignment: index > 0 && stats.table.numbers ? Text.AlignRight : Text.AlignLeft
                            text: modelData
                            color: index === 0 ? stats.theme.fg : stats.theme.muted
                            font.pixelSize: stats.theme.px(14)
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }

    // ---------------------------------------------------------------- Customize
    Popup {
        id: customize
        objectName: "statsCustomizeSheet"
        parent: Overlay.overlay
        x: 0
        y: parent ? parent.height - height : 0
        width: parent ? parent.width : 0
        height: parent ? parent.height * 0.85 : 0
        modal: true
        visible: stats.customizing
        onClosed: stats.customizing = false
        padding: 0
        leftPadding: stats.app ? stats.app.safeLeft : 0
        rightPadding: stats.app ? stats.app.safeRight : 0
        background: Rectangle { color: stats.theme.surface; radius: 16 }
        contentItem: Flickable {
            contentHeight: sheet.implicitHeight + 32
            clip: true
            ColumnLayout {
                id: sheet
                x: 16
                y: 12
                width: parent.width - 32
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("CARDS"); color: stats.theme.muted; font.pixelSize: stats.theme.px(12); font.weight: Font.DemiBold; font.letterSpacing: 1; Layout.fillWidth: true }
                    BarButton { text: qsTr("Done"); theme: stats.theme; onClicked: customize.close() }
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: stats.theme.muted
                    font.pixelSize: stats.theme.px(13)
                    text: qsTr("Hold a card to move it; tap it to open it. Each card's menu has these choices too.")
                }
                Switch {
                    objectName: "statsLock"
                    text: qsTr("Lock the Cards")
                    checked: stats.locked
                    onToggled: stats.app.setOption("statsLocked", checked)
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 4
                    // (The list below is read again after these: its switches change all at once.)
                    BarButton {
                        objectName: "statsShowAll"
                        text: qsTr("Show All")
                        theme: stats.theme
                        onClicked: { stats.app.showAllStatsCards(true); stats.choices = stats.app.dashboardChoices() }
                    }
                    BarButton {
                        objectName: "statsHideAll"
                        text: qsTr("Hide All")
                        theme: stats.theme
                        onClicked: { stats.app.showAllStatsCards(false); stats.choices = stats.app.dashboardChoices() }
                    }
                    BarButton {
                        objectName: "statsReset"
                        text: qsTr("Reset Layout")
                        theme: stats.theme
                        onClicked: { stats.app.resetStatsLayout(); stats.choices = stats.app.dashboardChoices() }
                    }
                }
                Repeater {
                    model: stats.choices
                    delegate: ColumnLayout {
                        id: choice
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 0
                        Label {
                            visible: choice.index === 0 || stats.choices[choice.index - 1].group !== choice.modelData.group
                            Layout.topMargin: 14
                            text: choice.modelData.group.toUpperCase()
                            color: stats.theme.muted
                            font.pixelSize: stats.theme.px(12)
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1
                        }
                        Switch {
                            objectName: "statsShow:" + choice.modelData.id
                            Layout.fillWidth: true
                            text: choice.modelData.title
                            checked: choice.modelData.shown
                            onToggled: stats.app.setStatsCardShown(choice.modelData.id, checked)
                        }
                        RowLayout {
                            Layout.leftMargin: 12
                            spacing: 12
                            ComboBox {
                                objectName: "statsStyle:" + choice.modelData.id
                                visible: choice.modelData.styles.length > 1
                                model: choice.modelData.styles
                                textRole: "name"
                                valueRole: "key"
                                Component.onCompleted: currentIndex = indexOfValue(choice.modelData.chosen)
                                onActivated: stats.app.setStatsCardStyle(choice.modelData.id, currentValue)
                            }
                            CheckBox {
                                objectName: "statsWide:" + choice.modelData.id
                                text: qsTr("Wide")
                                checked: choice.modelData.wideNow
                                onToggled: stats.app.setStatsCardWide(choice.modelData.id, checked)
                            }
                        }
                    }
                }
            }
        }
    }
}
