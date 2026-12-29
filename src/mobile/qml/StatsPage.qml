// Statistics (as on the desktop, the owner's request, 2026-12-07; its look: the one chosen on 2026-12-29): a sentence
// that sums the days up, and under it the dashboard's cards, each in its topic's color, a whole row wide or half of one
// (on a tablet as on the desktop), over the days chosen and every book or one. A tap opens a card: its picture larger
// (a tap on it says what is there), buttons for its other charts, three figures. A long press picks a card up: it follows
// the finger and the others slide out of its way; let go where it was, its menu opens. Customize chooses the cards, how
// each is shown and its width, and locks them.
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
    property var opening: ({})       // what the opened card shows: its charts, the one chosen, its figures (app.statsOpened())
    property bool empty: false
    property bool customizing: false
    property var choices: []
    property string headline: ""
    property var places: ({})        // the cards' places, by id: {x, y, width, height}
    property real cardsHeight: 0
    property bool sliding: false     // a card moved: the others slide (not when the page turns or a range is chosen)
    property var carried: null       // the card carried (its slot)
    property double movedAt: 0       // when it last took another's place (ms), where the finger was then, and whose it was
    property point movedFrom
    property string under: ""
    readonly property real side: width < 600 ? 16 : 28
    readonly property real cardsWidth: Math.max(1, Math.min(1180, width - 2 * side))
    readonly property bool narrow: cardsWidth < 600
    readonly property bool halves: stats.app && stats.theme ? stats.app.statsHalves(cardsWidth, stats.theme.fontScale) : true
    readonly property int rangeDays: stats.app ? (stats.app.options.statsRangeDays !== undefined ? stats.app.options.statsRangeDays : 30) : 30
    readonly property bool locked: stats.app ? stats.app.options.statsLocked === true : false
    readonly property var colors: stats.app && stats.theme ? stats.app.statsColors(stats.theme.bg, stats.theme.fg, stats.theme.muted, stats.theme.dark)
                                                           : ({ "ground": "gray", "text": "white", "dim": "white", "chosen": "white", "ink": "black", "quiet": "gray" })

    function rangeName(days) {
        return days === 7 ? qsTr("Last 7 Days") : days === 30 ? qsTr("Last 30 Days") : days === 90 ? qsTr("Last 90 Days")
             : days === 365 ? qsTr("Last Year") : qsTr("All Time")
    }
    function rangeShort(days) {
        return days === 365 ? qsTr("Year") : days === 0 ? qsTr("All") : stats.width < 480 ? qsTr("%1 D").arg(days) : qsTr("%1 Days").arg(days)
    }
    function bookName() {
        for (let i = 0; i < books.length; ++i)
            if (books[i].id === bookId) return books[i].title
        return qsTr("All Books")
    }
    function refresh() {
        const list = stats.app.dashboard(stats.bookId, stats.narrow, stats.halves)
        const map = {}
        for (let i = 0; i < list.length; ++i) map[list[i].id] = list[i]
        byId = map
        headline = stats.app.statsHeadline()
        books = stats.app.statsBooks()
        empty = stats.app.statsEmpty()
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
        place()
        if (opened !== "" && !map[opened]) opened = ""
        if (opened !== "") opening = stats.app.statsOpened(opened, stats.narrow)
    }
    function showChart(chart) {
        stats.app.setStatsChart(opened, chart)
        opening = stats.app.statsOpened(opened, stats.narrow)
        clearMark()
    }
    function clearMark() {
        bigChart.hover = -1
        markLabel.text = ""
    }
    // Where each card lies, in the order they are in now.
    function place() {
        const ids = []
        for (let i = 0; i < cardModel.count; ++i) ids.push(cardModel.get(i).cid)
        const at = stats.app.statsPlaces(ids, stats.cardsWidth, stats.theme.fontScale)
        places = at.places
        cardsHeight = at.height
    }
    // The card carried is over `p` (in the cards' coordinates): it takes the place of the card that lies there. Not twice in
    // a moment, nor without the finger moving on, nor back from the card just passed: cards of different sizes would flip
    // back and forth under it.
    function carryTo(p) {
        if (Date.now() - movedAt < 200 || Math.abs(p.x - movedFrom.x) + Math.abs(p.y - movedFrom.y) < 6) return
        let from = -1, to = -1
        for (let i = 0; i < cardModel.count; ++i) {
            const id = cardModel.get(i).cid, r = places[id]
            if (id === carried.cid) from = i
            if (r && p.x >= r.x && p.x < r.x + r.width && p.y >= r.y && p.y < r.y + r.height) to = i
        }
        if (to < 0 || from < 0) return
        if (to === from) { under = ""; return }
        const over = cardModel.get(to).cid
        if (over === under) return
        cardModel.move(from, to, 1)
        under = over
        movedAt = Date.now()
        movedFrom = p
        place()
    }
    function open(id) {
        opened = id
        opening = byId[id] ? stats.app.statsOpened(id, stats.narrow) : ({})
        clearMark()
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
    onNarrowChanged: if (cardModel.count) refresh()
    onHalvesChanged: if (cardModel.count) refresh()
    onCardsWidthChanged: if (cardModel.count) place()
    Connections {
        target: stats.app
        function onStatsLayoutChanged() {
            stats.sliding = true
            stats.refresh()
            slid.restart()
        }
    }
    Timer { id: slid; interval: 260; onTriggered: stats.sliding = carrying }
    property bool carrying: false

    ListModel { id: cardModel }

    background: Rectangle { color: stats.theme.bg }
    header: Rectangle {
        height: 56
        color: stats.theme.bg
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 4
            anchors.rightMargin: 4
            spacing: 0
            IconButton {
                objectName: "statsBack"
                theme: stats.theme
                iconName: "back"
                text: stats.opened !== "" ? qsTr("Back to the Cards") : qsTr("Back")
                onClicked: stats.opened !== "" ? stats.opened = "" : stats.closeRequested()
            }
            Label {
                Layout.leftMargin: 4
                text: stats.openedCard ? stats.openedCard.title : qsTr("Statistics")
                font.pixelSize: stats.theme.px(17)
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
                objectName: "statsBook"
                visible: stats.opened === "" && stats.books.length > 0
                theme: stats.theme
                iconName: "dictionary"
                iconColor: stats.bookId > 0 ? stats.theme.accent : stats.theme.fg
                text: qsTr("Every book, or one")
                onClicked: bookMenu.popup()
                Menu {
                    id: bookMenu
                    MenuItem {
                        text: qsTr("All Books")
                        checkable: true
                        checked: stats.bookId === 0
                        onTriggered: { stats.bookId = 0; stats.refresh() }
                    }
                    Repeater {
                        model: stats.books
                        delegate: MenuItem {
                            required property var modelData
                            text: modelData.title
                            checkable: true
                            checked: stats.bookId === modelData.id
                            onTriggered: { stats.bookId = modelData.id; stats.refresh() }
                        }
                    }
                }
            }
            IconButton {
                objectName: "statsCustomize"
                visible: stats.opened === ""
                theme: stats.theme
                iconName: "tune"
                text: qsTr("Choose the Cards")
                onClicked: {
                    stats.choices = stats.app.dashboardChoices(stats.narrow, stats.halves)
                    stats.customizing = true
                }
            }
        }
    }

    // ---------------------------------------------------------------- the cards
    Flickable {
        id: flick
        objectName: "statsCards"
        anchors.fill: parent
        // Left shown under an opened card (which covers it): hiding it left bits of its line icons drawn over the
        // header in the off-screen test pictures. (A screen reader is told to pass over it then: `covered`.)
        readonly property bool covered: stats.opened !== ""
        enabled: stats.opened === ""
        contentHeight: body.height + 40
        clip: true
        Column {
            id: body
            x: (parent.width - width) / 2
            y: 8
            width: stats.cardsWidth

            // The days counted.
            Rectangle {
                id: ranges
                objectName: "statsRange"
                width: Math.min(parent.width, 520)
                height: 44
                radius: 22
                color: stats.colors.ground
                Row {
                    x: 4
                    y: 4
                    Repeater {
                        model: [7, 30, 90, 365, 0]
                        delegate: AbstractButton {
                            id: range
                            required property int modelData
                            readonly property bool chosen: stats.rangeDays === modelData
                            objectName: "statsRange:" + modelData
                            width: (ranges.width - 8) / 5
                            height: 36
                            Accessible.name: stats.rangeName(modelData)
                            Accessible.ignored: flick.covered
                            background: Rectangle { radius: 18; color: range.chosen ? stats.colors.chosen : "transparent" }
                            contentItem: Label {
                                Accessible.ignored: true   // (the button says it)
                                text: stats.rangeShort(range.modelData)
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                fontSizeMode: Text.HorizontalFit
                                minimumPixelSize: 11
                                font.pixelSize: stats.theme.px(14)
                                font.weight: Font.DemiBold
                                color: range.chosen ? stats.colors.ink : stats.colors.dim
                            }
                            onClicked: {
                                if (range.chosen) return
                                stats.app.setOption("statsRangeDays", modelData)
                                stats.refresh()
                            }
                        }
                    }
                }
            }

            // One book chosen: its name, and a way back to all of them.
            Item {
                width: parent.width
                height: 52
                visible: stats.bookId > 0
                Rectangle {
                    y: 10
                    width: Math.min(parent.width, oneBook.implicitWidth + 60)
                    height: 40
                    radius: 20
                    color: stats.colors.ground
                    Label {
                        id: oneBook
                        x: 16
                        width: parent.width - 58
                        height: parent.height
                        verticalAlignment: Text.AlignVCenter
                        text: stats.bookName()
                        elide: Text.ElideRight
                        color: stats.colors.text
                        font.pixelSize: stats.theme.px(14)
                        font.weight: Font.DemiBold
                    }
                    IconButton {
                        objectName: "statsAllBooks"
                        anchors.right: parent.right
                        width: 40
                        height: 40
                        theme: stats.theme
                        iconName: "close"
                        iconColor: stats.colors.dim
                        text: qsTr("All Books")
                        onClicked: { stats.bookId = 0; stats.refresh() }
                    }
                }
            }

            // The sentence over the cards: its words quiet, its figures strong.
            Text {
                objectName: "statsHeadline"
                Accessible.ignored: flick.covered
                width: Math.min(parent.width, 860)
                topPadding: 18
                bottomPadding: 20
                text: stats.headline.replace(/<b>/g, "<font color=\"" + stats.theme.fg + "\">").replace(/<\/b>/g, "</font>")
                textFormat: Text.StyledText
                wrapMode: Text.Wrap
                color: stats.colors.quiet
                font.family: "Inter Stats Heavy"
                readonly property int size: stats.theme.px(stats.narrow ? 28 : 34)
                font.pixelSize: size
                font.letterSpacing: -0.03 * size
                lineHeight: 1.02
            }

            Label {
                objectName: "statsEmpty"
                width: parent.width
                visible: stats.empty
                bottomPadding: 18
                wrapMode: Text.Wrap
                color: stats.theme.muted
                font.pixelSize: stats.theme.px(15)
                text: qsTr("Nothing yet. Reading time is counted as you turn pages; words come from translating and highlighting.")
            }

            Item {
                id: cards
                width: parent.width
                height: stats.cardsHeight
                Repeater {
                    id: slots
                    model: cardModel
                    delegate: Item {
                        id: slot
                        required property int index
                        required property string cid
                        readonly property var card: stats.byId[cid] || ({})
                        readonly property string value: card.value || ""   // (tests)
                        readonly property var place: stats.places[cid] || ({ "x": 0, "y": 0, "width": 1, "height": 1 })
                        // Drawn when it is on the screen or about to be (a card's picture takes memory).
                        readonly property Item face: face
                        property point grabbed           // where on the card the finger is
                        readonly property bool near: y + height > flick.contentY - cards.y - flick.height * 0.7 && y < flick.contentY - cards.y + flick.height * 1.7
                        objectName: "statCard:" + cid
                        x: place.x
                        y: place.y
                        width: place.width
                        height: place.height
                        // The others slide out of the way of a card carried, and into the places of one hidden.
                        Behavior on x { enabled: stats.sliding; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                        Behavior on y { enabled: stats.sliding; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

                        // Where it will land while it is carried.
                        Rectangle {
                            anchors.fill: parent
                            visible: area.held
                            radius: 26
                            color: Qt.rgba(stats.theme.accent.r, stats.theme.accent.g, stats.theme.accent.b, 0.08)
                            border.color: stats.theme.accent
                            border.width: 2
                        }
                        MouseArea {
                            id: area
                            property bool held: false
                            property bool waiting: false    // held with the cards locked: only its menu
                            property point from
                            property bool moved: false
                            anchors.fill: parent
                            pressAndHoldInterval: 400
                            Accessible.role: Accessible.Button
                            Accessible.name: (slot.card.title || "") + ", " + slot.value
                            Accessible.ignored: flick.covered
                            Accessible.onPressAction: stats.open(slot.cid)
                            // (No preventStealing: with it MouseArea never starts its own drag. The page doesn't scroll
                            // while a card is carried: flick.interactive is off then.)
                            drag.target: held ? face : undefined
                            onPressed: { from = area.mapToItem(stats.contentItem, mouseX, mouseY); moved = false; waiting = false }
                            onPositionChanged: {
                                const at = area.mapToItem(stats.contentItem, mouseX, mouseY)
                                if (Math.abs(at.x - from.x) + Math.abs(at.y - from.y) > 14) moved = true
                            }
                            onClicked: if (!held && !waiting) stats.open(slot.cid)
                            onPressAndHold: {
                                stats.app.haptic("tick")
                                if (stats.locked) { waiting = true; return }
                                held = true
                                slot.grabbed = Qt.point(mouseX, mouseY)
                                stats.under = ""
                                stats.movedAt = 0
                                stats.movedFrom = Qt.point(-100, -100)
                                stats.carried = slot
                                stats.carrying = true
                                stats.sliding = true
                                flick.interactive = false
                            }
                            onReleased: {
                                const menu = (held || waiting) && !moved
                                if (held) drop()
                                if (menu) cardMenu.show(slot.cid, area.mapToItem(stats.contentItem, mouseX, mouseY))
                            }
                            onCanceled: { if (held) drop(); waiting = false }
                            function drop() {
                                stats.movedAt = 0   // (let go right after passing a card)
                                if (moved) stats.carryTo(face.mapToItem(cards, slot.grabbed.x, slot.grabbed.y))
                                held = false
                                stats.carried = null
                                stats.carrying = false
                                slid.restart()
                                flick.interactive = true
                                stats.saveOrder()
                            }

                            Item {
                                id: face
                                width: slot.width
                                height: slot.height
                                opacity: area.held ? 0.92 : 1
                                scale: area.held ? 1.03 : area.pressed ? 0.985 : 1
                                Behavior on scale { NumberAnimation { duration: 120 } }
                                states: State {
                                    when: area.held
                                    ParentChange { target: face; parent: stats.contentItem }
                                }
                                // Back onto its place, gliding.
                                transitions: Transition {
                                    ParentAnimation { NumberAnimation { properties: "x,y"; duration: 180; easing.type: Easing.OutCubic } }
                                }
                                StatChart {
                                    anchors.fill: parent
                                    visible: slot.near || area.held
                                    app: stats.app
                                    card: slot.card
                                    style: slot.card.chosen || ""
                                    page: stats.theme.bg
                                    fg: stats.theme.fg
                                    muted: stats.theme.muted
                                    dark: stats.theme.dark
                                    textScale: stats.theme.fontScale
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    // The menu of the card held (one for all of them: forty menus took longer to make than the page).
    Menu {
        id: cardMenu
        property string cid: ""
        readonly property var card: stats.byId[cid] || ({})
        objectName: "statCardMenu:" + cid
        function show(id, at) {
            cid = ""   // (the marks are set anew: a tap on one ends its binding)
            cid = id
            wide.checked = card.wideNow === true || card.halfFits !== true
            popup(stats.contentItem, at.x, at.y)
        }
        MenuItem { text: qsTr("Open"); onTriggered: stats.open(cardMenu.cid) }
        Menu {
            title: qsTr("Show As")
            enabled: (cardMenu.card.styles || []).length > 1
            Repeater {
                model: cardMenu.card.styles || []
                delegate: MenuItem {
                    required property var modelData
                    text: modelData.name
                    checkable: true
                    checked: cardMenu.card.chosen === modelData.key
                    onTriggered: stats.app.setStatsCardStyle(cardMenu.cid, modelData.key)
                }
            }
        }
        MenuItem {
            id: wide
            text: qsTr("Wide")
            enabled: cardMenu.card.halfFits === true
            checkable: true
            onTriggered: stats.app.setStatsCardWide(cardMenu.cid, checked)
        }
        MenuItem { text: qsTr("Move to the Start"); onTriggered: stats.app.moveStatsCard(cardMenu.cid, true) }
        MenuItem { text: qsTr("Move to the End"); onTriggered: stats.app.moveStatsCard(cardMenu.cid, false) }
        MenuItem { text: qsTr("Hide"); onTriggered: stats.app.setStatsCardShown(cardMenu.cid, false) }
    }
    // While a card is carried: the others make room, and near the top or bottom the page scrolls.
    Timer {
        interval: 16
        repeat: true
        running: stats.carried !== null && stats.opened === ""
        onTriggered: {
            const slot = stats.carried
            const p = slot.face.mapToItem(flick, slot.grabbed.x, slot.grabbed.y)
            if (p.y < 60) flick.contentY = Math.max(0, flick.contentY - 8)
            else if (p.y > flick.height - 60) flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY + 8))
            stats.carryTo(slot.face.mapToItem(cards, slot.grabbed.x, slot.grabbed.y))
        }
    }

    // ---------------------------------------------------------------- a card opened
    Rectangle {
        anchors.fill: parent
        visible: stats.opened !== ""
        color: stats.theme.bg
        z: 1
    }
    FontMetrics { id: markLine; font.pixelSize: stats.theme.px(15) }
    Flickable {
        id: detail
        anchors.fill: parent
        visible: stats.opened !== ""
        z: 2
        contentHeight: detailBody.implicitHeight + 24
        clip: true
        ColumnLayout {
            id: detailBody
            x: (parent.width - width) / 2
            y: 4
            width: stats.cardsWidth
            spacing: 14
            Label {
                id: aboutLabel
                Layout.fillWidth: true
                text: stats.openedCard ? stats.openedCard.about : ""
                wrapMode: Text.Wrap
                color: stats.colors.quiet
                font.pixelSize: stats.theme.px(14)
            }
            Flow {
                id: chartPills
                Layout.fillWidth: true
                spacing: 8
                visible: (stats.opening.charts || []).length > 1
                Repeater {
                    model: stats.opening.charts || []
                    delegate: Button {
                        id: pill
                        required property var modelData
                        objectName: "statsStyle:" + modelData.key
                        text: modelData.name
                        flat: true
                        font.pixelSize: stats.theme.px(14)
                        font.weight: Font.DemiBold
                        implicitHeight: 40
                        leftPadding: 13
                        rightPadding: 15
                        readonly property bool chosen: stats.opening.chosen === modelData.key
                        contentItem: Row {
                            spacing: 7
                            IconShape {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 18
                                height: 18
                                path: pill.modelData.icon
                                color: pill.chosen ? stats.colors.ink : stats.colors.dim
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                text: pill.text
                                font: pill.font
                                color: pill.chosen ? stats.colors.ink : stats.colors.dim
                            }
                        }
                        background: Rectangle { radius: 20; color: pill.chosen ? stats.colors.chosen : stats.colors.ground }
                        onClicked: stats.showChart(modelData.key)
                    }
                }
            }
            StatChart {
                id: bigChart
                objectName: "statsBigChart"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(120, needed)
                // As high as the page has room for beside the rest, a line for what a tap says among it.
                room: detail.height - aboutLabel.height - (chartPills.visible ? chartPills.height + 14 : 0) - factGrid.implicitHeight
                      - markLine.height - 4 * 14 - 24
                app: stats.app
                card: stats.opening.card || ({})
                style: stats.opening.chosen || ""
                large: true
                page: stats.theme.bg
                fg: stats.theme.fg
                muted: stats.theme.muted
                dark: stats.theme.dark
                textScale: stats.theme.fontScale
                Accessible.role: Accessible.Chart
                Accessible.name: card.title ? card.title + ": " + card.value + (card.detail ? " (" + card.detail + ")" : "") : ""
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
            // Three figures: next to each other, equally high; on a phone held upright one above another.
            GridLayout {
                id: factGrid
                Layout.fillWidth: true
                columns: stats.narrow ? 1 : 3
                rowSpacing: 10
                columnSpacing: 14
                uniformCellWidths: true
                Repeater {
                    model: stats.opening.facts || []
                    delegate: StatChart {
                        required property var modelData
                        objectName: "statsFact:" + modelData.title
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: needed
                        card: modelData
                        style: modelData.own
                        large: true
                        page: stats.theme.bg
                        fg: stats.theme.fg
                        muted: stats.theme.muted
                        dark: stats.theme.dark
                        textScale: stats.theme.fontScale
                        Accessible.role: Accessible.StaticText
                        Accessible.name: modelData.title + ": " + modelData.value + " (" + modelData.detail + ")"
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
        background: Rectangle { color: stats.theme.surface; radius: 26 }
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
                    text: qsTr("Tap a card to open it. Hold it to move it, or let it go for its menu, which has these choices too.")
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
                        onClicked: { stats.app.showAllStatsCards(true); stats.choices = stats.app.dashboardChoices(stats.narrow, stats.halves) }
                    }
                    BarButton {
                        objectName: "statsHideAll"
                        text: qsTr("Hide All")
                        theme: stats.theme
                        onClicked: { stats.app.showAllStatsCards(false); stats.choices = stats.app.dashboardChoices(stats.narrow, stats.halves) }
                    }
                    BarButton {
                        objectName: "statsReset"
                        text: qsTr("Reset Layout")
                        theme: stats.theme
                        onClicked: { stats.app.resetStatsLayout(); stats.choices = stats.app.dashboardChoices(stats.narrow, stats.halves) }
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
                                enabled: choice.modelData.halfFits
                                checked: choice.modelData.wideNow || !choice.modelData.halfFits
                                onToggled: stats.app.setStatsCardWide(choice.modelData.id, checked)
                            }
                        }
                    }
                }
            }
        }
    }
}
