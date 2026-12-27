import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1080
    height: 720
    minimumWidth: 820
    minimumHeight: 580
    visible: typeof startInTray === "undefined" ? true : !startInTray
    title: qsTr("MK170")
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color panelColor: theme.colors.lighter_background || (theme.light ? "#f0f2f5" : "#181b20")
    readonly property color borderColor: theme.colors.selection || (theme.light ? "#d0d5dd" : "#2c313a")
    readonly property color mutedText: theme.colors.muted || (theme.light ? "#5f6672" : "#8b929e")
    readonly property color dangerColor: theme.colors.red || "#e05252"
    readonly property color successColor: theme.colors.green || "#46a758"

    // 0: Lighting, 1: Per-Key RGB, 2: Key Remap, 3: System
    property int activeTab: 0
    property string keyFilterGroup: "All"
    property bool quitting: false

    readonly property bool typing: helpPopup.opened || quitDialog.opened || resetDialog.opened || marqueeField.activeFocus

    readonly property var colorSwatches: [
        "#ff3b30", "#ff9500", "#ffd60a", "#34c759",
        "#00c7be", "#00b4ff", "#007aff", "#5856d6",
        "#af52de", "#ff2d55", "#ffffff", "#000000"
    ]

    function modeDisplayName(rawName) {
        switch (rawName) {
        case "Off": return qsTr("Off")
        case "Wave": return qsTr("Wave")
        case "Cloud": return qsTr("Cloud")
        case "Vortex": return qsTr("Vortex")
        case "Spectrum": return qsTr("Spectrum")
        case "Breathing": return qsTr("Breathing")
        case "Static": return qsTr("Static")
        case "Trail": return qsTr("Trail")
        case "Ripple": return qsTr("Ripple")
        case "Laser": return qsTr("Laser")
        case "Stars": return qsTr("Stars")
        case "Fireworks": return qsTr("Fireworks")
        case "Roll": return qsTr("Roll")
        case "Wave Bar": return qsTr("Wave Bar")
        case "Supernova": return qsTr("Supernova")
        case "Rain": return qsTr("Rain")
        case "Scan": return qsTr("Scan")
        case "Saturation": return qsTr("Saturation")
        case "Speed": return qsTr("Speed")
        case "Custom": return qsTr("Custom")
        default: return rawName
        }
    }

    function keyGroupLabel(group) {
        switch (group) {
        case "All": return qsTr("All")
        case "Letters": return qsTr("Letters")
        case "Digits": return qsTr("Digits")
        case "Function": return qsTr("Function")
        case "Modifiers": return qsTr("Modifiers")
        case "Nav": return qsTr("Nav")
        case "Numpad": return qsTr("Numpad")
        case "Symbols": return qsTr("Symbols")
        case "Control": return qsTr("Control")
        case "Media": return qsTr("Media")
        case "Special": return qsTr("Special")
        default: return group
        }
    }

    function filteredAssignOptions() {
        const all = backend.keyAssignModel
        if (win.keyFilterGroup === "All")
            return all
        return all.filter(function(opt) { return opt.group === win.keyFilterGroup })
    }

    function statusBannerText() {
        if (backend.connected) {
            return backend.firmwareVersion.length > 0
                   ? qsTr("Connected · FW %1").arg(backend.firmwareVersion)
                   : qsTr("Connected")
        }
        if (backend.permissionDenied)
            return qsTr("No USB permission")
        if (backend.statusCode === "io_error")
            return qsTr("I/O error")
        return qsTr("Offline")
    }

    Shortcut { sequence: "1"; enabled: !win.typing; onActivated: win.activeTab = 0 }
    Shortcut { sequence: "2"; enabled: !win.typing; onActivated: win.activeTab = 1 }
    Shortcut { sequence: "3"; enabled: !win.typing; onActivated: win.activeTab = 2 }
    Shortcut { sequence: "4"; enabled: !win.typing; onActivated: win.activeTab = 3 }
    Shortcut { sequence: "R"; enabled: !win.typing; onActivated: backend.refreshDevice() }
    Shortcut { sequence: "Ctrl+S"; enabled: !win.typing; onActivated: backend.applyToKeyboard() }
    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: helpPopup.open() }
    Shortcut { sequence: "F1"; enabled: !win.typing; onActivated: helpPopup.open() }
    Shortcut {
        sequence: "Q"
        enabled: !win.typing
        onActivated: {
            if (backend.dirty) {
                quitDialog.open()
            } else {
                quitDialog.forceQuit = true
                Qt.quit()
            }
        }
    }
    Shortcut {
        sequence: "Ctrl+Q"
        onActivated: {
            quitDialog.forceQuit = true
            Qt.quit()
        }
    }
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (helpPopup.opened)
                helpPopup.close()
            else if (quitDialog.opened)
                quitDialog.close()
            else if (resetDialog.opened)
                resetDialog.close()
        }
    }

    onClosing: (close) => {
        if (win.quitting || quitDialog.forceQuit)
            return
        if (backend.closeToTray && typeof trayAvailable !== "undefined" && trayAvailable) {
            close.accepted = false
            win.hide()
            return
        }
        if (backend.dirty) {
            close.accepted = false
            quitDialog.open()
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // --- Header bar ---
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                color: win.panelColor

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    spacing: 14

                    Label {
                        text: qsTr("MK170")
                        font.pixelSize: 18
                        font.bold: true
                        color: theme.foreground
                    }

                    // Status pill
                    Rectangle {
                        Layout.preferredHeight: 26
                        Layout.preferredWidth: statusRow.implicitWidth + 20
                        radius: Math.min(13, theme.radius === 0 ? 0 : 13)
                        color: backend.connected
                               ? Qt.rgba(win.successColor.r, win.successColor.g, win.successColor.b, 0.16)
                               : (backend.permissionDenied
                                  ? Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.18)
                                  : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08))
                        border.width: 1
                        border.color: backend.connected
                                      ? win.successColor
                                      : (backend.permissionDenied ? win.dangerColor : win.borderColor)

                        RowLayout {
                            id: statusRow
                            anchors.centerIn: parent
                            spacing: 6
                            Rectangle {
                                Layout.preferredWidth: 8
                                Layout.preferredHeight: 8
                                radius: 4
                                color: backend.connected
                                       ? win.successColor
                                       : (backend.permissionDenied ? win.dangerColor : win.mutedText)
                            }
                            Label {
                                text: win.statusBannerText()
                                font.pixelSize: 12
                                color: theme.foreground
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Profile switcher (3 onboard profiles)
                    Label {
                        text: qsTr("Profile")
                        font.pixelSize: 12
                        color: win.mutedText
                    }
                    RowLayout {
                        spacing: 4
                        Repeater {
                            model: 3
                            Button {
                                required property int index
                                Layout.preferredWidth: 34
                                Layout.preferredHeight: 30
                                padding: 0
                                flat: backend.profileIndex !== index
                                highlighted: backend.profileIndex === index
                                Material.roundedScale: theme.radius
                                onClicked: backend.setProfileIndex(index)
                                contentItem: Label {
                                    text: String(index + 1)
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    font.bold: backend.profileIndex === index
                                    color: backend.profileIndex === index ? theme.accentForeground : theme.foreground
                                }
                            }
                        }
                    }

                    Button {
                        text: qsTr("Refresh")
                        flat: true
                        Material.roundedScale: theme.radius
                        onClicked: backend.refreshDevice()
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: win.borderColor
                }
            }

            // --- Tab bar ---
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                color: theme.background

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    spacing: 4

                    Repeater {
                        model: [
                            qsTr("Lighting"),
                            qsTr("Per-Key RGB"),
                            qsTr("Key Remap"),
                            qsTr("System")
                        ]
                        Button {
                            required property int index
                            required property string modelData
                            flat: true
                            Layout.fillHeight: true
                            Material.roundedScale: theme.radius
                            onClicked: win.activeTab = index
                            contentItem: Label {
                                text: modelData
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                font.pixelSize: 13
                                font.bold: win.activeTab === index
                                color: win.activeTab === index ? theme.accent : win.mutedText
                            }
                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 2
                                visible: win.activeTab === index
                                color: theme.accent
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Label {
                        objectName: "unsavedLabel"
                        visible: backend.dirty
                        text: qsTr("Unsaved changes")
                        font.pixelSize: 12
                        color: theme.accent
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: win.borderColor
                }
            }

            // --- Permission warning banner (explicit, never silent) ---
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: permissionRow.implicitHeight + 16
                visible: backend.permissionDenied
                color: Qt.rgba(win.dangerColor.r, win.dangerColor.g, win.dangerColor.b, 0.12)

                RowLayout {
                    id: permissionRow
                    anchors.fill: parent
                    anchors.margins: 10
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    spacing: 12

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                        color: theme.foreground
                        text: qsTr("Cannot open %1 without udev permissions for 320f:505b.").arg(backend.devicePath)
                    }
                    Button {
                        id: copyUdevBannerBtn
                        text: qsTr("Copy udev command")
                        highlighted: true
                        Material.roundedScale: theme.radius
                        onClicked: backend.copyUdevCommand()
                        contentItem: Label {
                            text: copyUdevBannerBtn.text
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: theme.accentForeground
                            font.pixelSize: 12
                            font.bold: true
                        }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: win.dangerColor
                }
            }

            // --- Main content ---
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: win.activeTab

                // =========================================================
                // Tab 0: Lighting Effects
                // =========================================================
                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 16

                        KeyboardView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 200
                            mode: "lighting"
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 256
                            spacing: 16

                            // Effects grid
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                color: win.panelColor
                                border.width: 1
                                border.color: win.borderColor
                                radius: theme.radius

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 14
                                    spacing: 6

                                    Label {
                                        text: qsTr("Lighting effect")
                                        font.pixelSize: 13
                                        font.bold: true
                                        color: theme.foreground
                                    }

                                    Flickable {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        contentHeight: modeGrid.implicitHeight
                                        clip: true

                                        GridLayout {
                                            id: modeGrid
                                            width: parent.width
                                            columns: 4
                                            columnSpacing: 6
                                            rowSpacing: 6

                                            Repeater {
                                                model: backend.lightModesModel
                                                Button {
                                                    id: modeBtn
                                                    required property var modelData
                                                    readonly property bool active: backend.lightMode === modelData.id
                                                    Layout.fillWidth: true
                                                    Layout.preferredHeight: 32
                                                    flat: !active
                                                    highlighted: active
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.setLightMode(modelData.id)
                                                    background: Rectangle {
                                                        radius: Math.min(4, theme.radius)
                                                        color: modeBtn.active
                                                               ? theme.accent
                                                               : (modeBtn.hovered
                                                                  ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                                                  : theme.background)
                                                        border.width: 1
                                                        border.color: modeBtn.active ? theme.accent : win.borderColor
                                                    }
                                                    contentItem: Label {
                                                        text: win.modeDisplayName(modeBtn.modelData.name)
                                                        horizontalAlignment: Text.AlignHCenter
                                                        verticalAlignment: Text.AlignVCenter
                                                        font.pixelSize: 12
                                                        font.bold: modeBtn.active
                                                        elide: Text.ElideRight
                                                        color: modeBtn.active ? theme.accentForeground : theme.foreground
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Brightness, Speed, Color controls
                            Rectangle {
                                Layout.preferredWidth: 344
                                Layout.fillHeight: true
                                color: win.panelColor
                                border.width: 1
                                border.color: win.borderColor
                                radius: theme.radius

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 14
                                    spacing: 6

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            text: qsTr("Brightness")
                                            font.pixelSize: 12
                                            color: win.mutedText
                                        }
                                        Item { Layout.fillWidth: true }
                                        Label {
                                            text: qsTr("%1 / 4").arg(backend.brightness)
                                            font.pixelSize: 12
                                            color: theme.foreground
                                        }
                                    }
                                    Slider {
                                        Layout.fillWidth: true
                                        from: 0
                                        to: 4
                                        stepSize: 1
                                        snapMode: Slider.SnapAlways
                                        value: backend.brightness
                                        onMoved: backend.setBrightness(Math.round(value))
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            text: qsTr("Speed")
                                            font.pixelSize: 12
                                            color: win.mutedText
                                        }
                                        Item { Layout.fillWidth: true }
                                        Label {
                                            text: qsTr("%1 / 4").arg(backend.speed)
                                            font.pixelSize: 12
                                            color: theme.foreground
                                        }
                                    }
                                    Slider {
                                        Layout.fillWidth: true
                                        enabled: backend.modeSupportsSpeed
                                        from: 0
                                        to: 4
                                        stepSize: 1
                                        snapMode: Slider.SnapAlways
                                        value: backend.speed
                                        onMoved: backend.setSpeed(Math.round(value))
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Switch {
                                            text: qsTr("Rainbow")
                                            enabled: backend.modeSupportsRainbow
                                            checked: backend.multicolor
                                            onToggled: backend.setMulticolor(checked)
                                        }
                                        Item { Layout.fillWidth: true }
                                        Rectangle {
                                            Layout.preferredWidth: 24
                                            Layout.preferredHeight: 24
                                            radius: Math.min(4, theme.radius)
                                            color: backend.color
                                            border.width: 1
                                            border.color: win.borderColor
                                        }
                                    }

                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 5
                                        enabled: backend.modeSupportsColor && !backend.multicolor
                                        opacity: enabled ? 1.0 : 0.4
                                        Repeater {
                                            model: win.colorSwatches
                                            Rectangle {
                                                required property string modelData
                                                width: 20
                                                height: 20
                                                radius: Math.min(4, theme.radius)
                                                color: modelData
                                                border.width: backend.color.toString().toLowerCase() === modelData.toLowerCase() ? 2 : 1
                                                border.color: backend.color.toString().toLowerCase() === modelData.toLowerCase()
                                                              ? theme.accent : win.borderColor
                                                MouseArea {
                                                    anchors.fill: parent
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: backend.setColor(modelData)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // =========================================================
                // Tab 1: Per-Key RGB
                // =========================================================
                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 16

                        KeyboardView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 200
                            mode: "paint"
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 164
                            color: win.panelColor
                            border.width: 1
                            border.color: win.borderColor
                            radius: theme.radius

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 16
                                spacing: 24

                                ColumnLayout {
                                    Layout.preferredWidth: 260
                                    spacing: 10
                                    Label {
                                        text: qsTr("Click or drag across keys to paint them")
                                        font.pixelSize: 12
                                        color: win.mutedText
                                        wrapMode: Text.Wrap
                                        Layout.fillWidth: true
                                    }
                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 8
                                        Repeater {
                                            model: win.colorSwatches
                                            Rectangle {
                                                required property string modelData
                                                width: 28
                                                height: 28
                                                radius: Math.min(4, theme.radius)
                                                color: modelData
                                                border.width: backend.paintColor.toString().toLowerCase() === modelData.toLowerCase() ? 2 : 1
                                                border.color: backend.paintColor.toString().toLowerCase() === modelData.toLowerCase()
                                                              ? theme.accent : win.borderColor
                                                MouseArea {
                                                    anchors.fill: parent
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: backend.setPaintColor(modelData)
                                                }
                                            }
                                        }
                                    }
                                }

                                ColumnLayout {
                                    spacing: 8
                                    Label {
                                        text: qsTr("Custom slot")
                                        font.pixelSize: 12
                                        color: win.mutedText
                                    }
                                    RowLayout {
                                        spacing: 4
                                        Repeater {
                                            model: 3
                                            Button {
                                                required property int index
                                                Layout.preferredWidth: 42
                                                Layout.preferredHeight: 32
                                                flat: backend.customGroup !== index
                                                highlighted: backend.customGroup === index
                                                Material.roundedScale: theme.radius
                                                onClicked: backend.setCustomGroup(index)
                                                contentItem: Label {
                                                    text: qsTr("C%1").arg(index + 1)
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                    color: backend.customGroup === index ? theme.accentForeground : theme.foreground
                                                    font.bold: backend.customGroup === index
                                                }
                                            }
                                        }
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Label {
                                        text: qsTr("Actions")
                                        font.pixelSize: 12
                                        color: win.mutedText
                                    }
                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 8
                                        Button {
                                            text: qsTr("Fill all")
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.fillCustomRgb(backend.paintColor)
                                        }
                                        Button {
                                            text: qsTr("Clear all")
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.clearCustomRgb()
                                        }
                                        Button {
                                            id: useCustomBtn
                                            text: qsTr("Use custom mode")
                                            highlighted: backend.lightMode !== 20
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.setLightMode(20)
                                            contentItem: Label {
                                                text: useCustomBtn.text
                                                horizontalAlignment: Text.AlignHCenter
                                                verticalAlignment: Text.AlignVCenter
                                                color: backend.lightMode !== 20 ? theme.accentForeground : theme.foreground
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // =========================================================
                // Tab 2: Key Remapping
                // =========================================================
                Item {
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 16

                        KeyboardView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 200
                            mode: "remap"
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 220
                            color: win.panelColor
                            border.width: 1
                            border.color: win.borderColor
                            radius: theme.radius

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 10

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12

                                    Label {
                                        text: qsTr("Key: %1").arg(backend.selectedKeyName)
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: theme.foreground
                                    }
                                    Label {
                                        text: qsTr("Assigned: %1").arg(backend.selectedKeyCurrentLabel)
                                        font.pixelSize: 12
                                        color: theme.accent
                                    }
                                    Label {
                                        text: qsTr("Default: %1").arg(backend.selectedKeyDefaultLabel)
                                        font.pixelSize: 12
                                        color: win.mutedText
                                    }
                                    Item { Layout.fillWidth: true }
                                    Button {
                                        text: qsTr("Reset key")
                                        enabled: backend.selectedKeyModified
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.resetKey(backend.selectedKey)
                                    }
                                    Button {
                                        text: qsTr("Reset all keys")
                                        enabled: backend.modifiedKeyCount > 0
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.resetAllKeys()
                                    }
                                }

                                // Category filter row
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Repeater {
                                        model: ["All", "Letters", "Digits", "Function", "Modifiers", "Nav", "Numpad", "Symbols", "Control", "Media", "Special"]
                                        Button {
                                            id: catBtn
                                            required property string modelData
                                            readonly property bool active: win.keyFilterGroup === modelData
                                            height: 26
                                            padding: 8
                                            flat: !active
                                            highlighted: active
                                            Material.roundedScale: theme.radius
                                            onClicked: win.keyFilterGroup = modelData
                                            contentItem: Label {
                                                text: win.keyGroupLabel(catBtn.modelData)
                                                font.pixelSize: 11
                                                horizontalAlignment: Text.AlignHCenter
                                                verticalAlignment: Text.AlignVCenter
                                                color: catBtn.active ? theme.accentForeground : theme.foreground
                                            }
                                        }
                                    }
                                }

                                // Assignment options grid
                                Flickable {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    contentHeight: assignGrid.implicitHeight
                                    clip: true

                                    Flow {
                                        id: assignGrid
                                        width: parent.width
                                        spacing: 5
                                        Repeater {
                                            model: win.filteredAssignOptions()
                                            Button {
                                                id: assignBtn
                                                required property var modelData
                                                readonly property bool active: backend.selectedKeyCode === modelData.code
                                                height: 28
                                                padding: 10
                                                Material.roundedScale: theme.radius
                                                onClicked: backend.assignKey(backend.selectedKey, modelData.code)
                                                background: Rectangle {
                                                    radius: Math.min(4, theme.radius)
                                                    color: assignBtn.active
                                                           ? theme.accent
                                                           : (assignBtn.hovered
                                                              ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                                                              : theme.background)
                                                    border.width: 1
                                                    border.color: assignBtn.active ? theme.accent : win.borderColor
                                                }
                                                contentItem: Label {
                                                    text: assignBtn.modelData.label
                                                    font.pixelSize: 12
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                    color: assignBtn.active ? theme.accentForeground : theme.foreground
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // =========================================================
                // Tab 3: System & Hardware Settings
                // =========================================================
                Item {
                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 16
                        contentHeight: sysCol.implicitHeight
                        clip: true

                        ColumnLayout {
                            id: sysCol
                            width: parent.width
                            spacing: 10

                            // Polling rate card
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: pollCol.implicitHeight + 24
                                color: win.panelColor
                                border.width: 1
                                border.color: win.borderColor
                                radius: theme.radius

                                ColumnLayout {
                                    id: pollCol
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 6

                                    Label {
                                        text: qsTr("USB polling rate")
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: theme.foreground
                                    }
                                    RowLayout {
                                        spacing: 8
                                        Repeater {
                                            model: [
                                                { rate: 0, label: "1000 Hz" },
                                                { rate: 1, label: "500 Hz" },
                                                { rate: 2, label: "250 Hz" },
                                                { rate: 3, label: "125 Hz" }
                                            ]
                                            Button {
                                                id: pollBtn
                                                required property var modelData
                                                readonly property bool active: backend.pollingRate === modelData.rate
                                                Layout.preferredWidth: 104
                                                highlighted: active
                                                flat: !active
                                                Material.roundedScale: theme.radius
                                                onClicked: backend.setPollingRate(modelData.rate)
                                                contentItem: Label {
                                                    text: pollBtn.modelData.label
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                    font.bold: pollBtn.active
                                                    color: pollBtn.active ? theme.accentForeground : theme.foreground
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Toggles card
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: toggleCol.implicitHeight + 24
                                color: win.panelColor
                                border.width: 1
                                border.color: win.borderColor
                                radius: theme.radius

                                ColumnLayout {
                                    id: toggleCol
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 0

                                    Label {
                                        text: qsTr("Keyboard behavior")
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: theme.foreground
                                    }
                                    Switch {
                                        text: qsTr("N-Key Rollover (disable for 6-Key mode)")
                                        checked: backend.nkro
                                        onToggled: backend.setNkro(checked)
                                    }
                                    Switch {
                                        text: qsTr("Lock Windows / Super key")
                                        checked: backend.winLock
                                        onToggled: backend.setWinLock(checked)
                                    }
                                    Switch {
                                        text: qsTr("Swap WASD and Arrow keys")
                                        checked: backend.wasdSwap
                                        onToggled: backend.setWasdSwap(checked)
                                    }
                                }
                            }

                            // Background companion & idle screensaver card
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: compCol.implicitHeight + 24
                                color: win.panelColor
                                border.width: 1
                                border.color: win.borderColor
                                radius: theme.radius

                                ColumnLayout {
                                    id: compCol
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 6

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            text: qsTr("Background companion & keyboard screensaver")
                                            font.pixelSize: 14
                                            font.bold: true
                                            color: theme.foreground
                                        }
                                        Item { Layout.fillWidth: true }
                                        Label {
                                            font.pixelSize: 11
                                            color: backend.screensaverActive ? theme.accent : win.mutedText
                                            text: backend.screensaverActive
                                                  ? qsTr("Screensaver active")
                                                  : (backend.idleMonitorAvailable
                                                     ? qsTr("Wayland idle ready")
                                                     : qsTr("Idle monitor unavailable"))
                                        }
                                    }

                                    Switch {
                                        text: qsTr("Switch to screensaver profile when idle")
                                        checked: backend.screensaverEnabled
                                        onToggled: backend.setScreensaverEnabled(checked)
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            text: qsTr("Idle timeout")
                                            font.pixelSize: 12
                                            color: win.mutedText
                                        }
                                        Slider {
                                            Layout.fillWidth: true
                                            from: 1
                                            to: 60
                                            stepSize: 1
                                            value: backend.screensaverTimeout
                                            onMoved: backend.setScreensaverTimeout(Math.round(value))
                                        }
                                        Label {
                                            Layout.preferredWidth: 64
                                            horizontalAlignment: Text.AlignRight
                                            text: qsTr("%1 min").arg(backend.screensaverTimeout)
                                            font.pixelSize: 12
                                            color: theme.foreground
                                        }
                                    }

                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 16

                                        RowLayout {
                                            spacing: 4
                                            Label {
                                                text: qsTr("Main profile:")
                                                font.pixelSize: 12
                                                color: win.mutedText
                                            }
                                            Repeater {
                                                model: 3
                                                Button {
                                                    id: workProfBtn
                                                    required property int index
                                                    Layout.preferredWidth: 34
                                                    Layout.preferredHeight: 28
                                                    padding: 0
                                                    flat: backend.activeWorkProfile !== index
                                                    highlighted: backend.activeWorkProfile === index
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.setActiveWorkProfile(index)
                                                    contentItem: Label {
                                                        text: String(workProfBtn.index + 1)
                                                        horizontalAlignment: Text.AlignHCenter
                                                        verticalAlignment: Text.AlignVCenter
                                                        color: backend.activeWorkProfile === workProfBtn.index ? theme.accentForeground : theme.foreground
                                                    }
                                                }
                                            }
                                        }

                                        RowLayout {
                                            spacing: 4
                                            Label {
                                                text: qsTr("Screensaver profile:")
                                                font.pixelSize: 12
                                                color: win.mutedText
                                            }
                                            Repeater {
                                                model: 3
                                                Button {
                                                    id: idleProfBtn
                                                    required property int index
                                                    Layout.preferredWidth: 34
                                                    Layout.preferredHeight: 28
                                                    padding: 0
                                                    flat: backend.screensaverProfile !== index
                                                    highlighted: backend.screensaverProfile === index
                                                    Material.roundedScale: theme.radius
                                                    onClicked: backend.setScreensaverProfile(index)
                                                    contentItem: Label {
                                                        text: String(idleProfBtn.index + 1)
                                                        horizontalAlignment: Text.AlignHCenter
                                                        verticalAlignment: Text.AlignVCenter
                                                        color: backend.screensaverProfile === idleProfBtn.index ? theme.accentForeground : theme.foreground
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 12
                                        Switch {
                                            text: qsTr("Keep running in tray when closed")
                                            checked: backend.closeToTray
                                            onToggled: backend.setCloseToTray(checked)
                                        }
                                        Switch {
                                            text: qsTr("Start in tray on login")
                                            checked: backend.autostartEnabled
                                            onToggled: backend.setAutostartEnabled(checked)
                                        }
                                        Switch {
                                            text: qsTr("Volume OSD on keys 1–0")
                                            checked: backend.volumeOsdEnabled
                                            onToggled: backend.setVolumeOsdEnabled(checked)
                                        }
                                        Switch {
                                            text: backend.activeLayoutCode.length > 0
                                                  ? qsTr("Language flag on F1–F3 (%1)").arg(backend.activeLayoutCode.toUpperCase())
                                                  : qsTr("Language flag on F1–F3")
                                            checked: backend.layoutFlagEnabled
                                            onToggled: backend.setLayoutFlagEnabled(checked)
                                        }
                                        Button {
                                            text: backend.screensaverActive ? qsTr("Restore main profile") : qsTr("Test screensaver")
                                            enabled: backend.connected
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.toggleScreensaverPreview()
                                        }
                                        Button {
                                            text: qsTr("Test volume (%1%)").arg(backend.currentVolume)
                                            enabled: backend.connected && backend.volumeOsdEnabled
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.previewVolumeOsd()
                                        }
                                    }
                                }
                            }

                            // Per-key live RAM animation card (cmd 0x12)
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: animCol.implicitHeight + 24
                                color: win.panelColor
                                border.width: 1
                                border.color: win.borderColor
                                radius: theme.radius

                                ColumnLayout {
                                    id: animCol
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 8

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            text: qsTr("Per-key animated presets (live RAM)")
                                            font.pixelSize: 14
                                            font.bold: true
                                            color: theme.foreground
                                        }
                                        Item { Layout.fillWidth: true }
                                        Button {
                                            id: liveAnimToggleBtn
                                            text: backend.liveAnimRunning ? qsTr("Stop animation") : qsTr("Start animation")
                                            highlighted: backend.liveAnimRunning
                                            enabled: backend.connected && backend.liveAnimPreset > 0
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.setLiveAnimRunning(!backend.liveAnimRunning)
                                            contentItem: Label {
                                                text: liveAnimToggleBtn.text
                                                horizontalAlignment: Text.AlignHCenter
                                                verticalAlignment: Text.AlignVCenter
                                                color: backend.liveAnimRunning ? theme.accentForeground : theme.foreground
                                            }
                                        }
                                    }

                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Repeater {
                                            model: [
                                                { id: 0, label: qsTr("Off") },
                                                { id: 1, label: qsTr("Pulse WASD & Arrows") },
                                                { id: 2, label: qsTr("Breathing custom layout") },
                                                { id: 3, label: qsTr("Rainbow F-row") },
                                                { id: 4, label: qsTr("Twinkle custom layout") },
                                                { id: 5, label: qsTr("Scrolling text") }
                                            ]
                                            Button {
                                                id: animPresetBtn
                                                required property var modelData
                                                readonly property bool active: backend.liveAnimPreset === modelData.id
                                                height: 30
                                                padding: 10
                                                flat: !active
                                                highlighted: active
                                                Material.roundedScale: theme.radius
                                                onClicked: backend.setLiveAnimPreset(modelData.id)
                                                contentItem: Label {
                                                    text: animPresetBtn.modelData.label
                                                    font.pixelSize: 12
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                    color: animPresetBtn.active ? theme.accentForeground : theme.foreground
                                                }
                                            }
                                        }
                                    }

                                    // Scrolling pixel-text marquee input
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 10
                                        visible: backend.liveAnimPreset === 5

                                        TextField {
                                            id: marqueeField
                                            Layout.fillWidth: true
                                            placeholderText: qsTr("Marquee text (Latin / Ukrainian)")
                                            text: backend.marqueeText
                                            onTextEdited: backend.setMarqueeText(text)
                                            onAccepted: {
                                                backend.setLiveAnimPreset(5)
                                                backend.setLiveAnimRunning(true)
                                                focus = false
                                            }
                                        }
                                        Switch {
                                            text: qsTr("Rainbow")
                                            checked: backend.marqueeRainbow
                                            onToggled: backend.setMarqueeRainbow(checked)
                                        }
                                        Button {
                                            text: qsTr("Run text")
                                            enabled: backend.connected
                                            Material.roundedScale: theme.radius
                                            onClicked: {
                                                backend.setLiveAnimPreset(5)
                                                backend.setLiveAnimRunning(true)
                                            }
                                        }
                                    }
                                }
                            }

                            // Music-reactive audio visualizer card (cmd 0x12)
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: musicCol.implicitHeight + 24
                                color: win.panelColor
                                border.width: 1
                                border.color: win.borderColor
                                radius: theme.radius

                                ColumnLayout {
                                    id: musicCol
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 8

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            text: qsTr("Music reactive (live RAM)")
                                            font.pixelSize: 14
                                            font.bold: true
                                            color: theme.foreground
                                        }
                                        Label {
                                            visible: !backend.audioAvailable
                                            text: qsTr("parec unavailable")
                                            font.pixelSize: 11
                                            color: win.mutedText
                                        }
                                        Item { Layout.fillWidth: true }
                                        Button {
                                            id: musicToggleBtn
                                            text: backend.musicRunning ? qsTr("Stop music") : qsTr("Start music")
                                            highlighted: backend.musicRunning
                                            enabled: backend.connected && backend.audioAvailable
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.setMusicRunning(!backend.musicRunning)
                                            contentItem: Label {
                                                text: musicToggleBtn.text
                                                horizontalAlignment: Text.AlignHCenter
                                                verticalAlignment: Text.AlignVCenter
                                                color: backend.musicRunning ? theme.accentForeground : theme.foreground
                                            }
                                        }
                                    }

                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Repeater {
                                            model: [
                                                { id: 0, label: qsTr("Equalizer") },
                                                { id: 1, label: qsTr("Center VU") },
                                                { id: 2, label: qsTr("Horizontal EQ") },
                                                { id: 3, label: qsTr("Dual horizontal EQ") },
                                                { id: 4, label: qsTr("Radial pulse") },
                                                { id: 5, label: qsTr("Beat ripples") },
                                                { id: 6, label: qsTr("Scrolling wave") }
                                            ]
                                            Button {
                                                id: musicModeBtn
                                                required property var modelData
                                                readonly property bool active: backend.musicMode === modelData.id
                                                height: 30
                                                padding: 10
                                                flat: !active
                                                highlighted: active
                                                Material.roundedScale: theme.radius
                                                onClicked: backend.setMusicMode(modelData.id)
                                                contentItem: Label {
                                                    text: musicModeBtn.modelData.label
                                                    font.pixelSize: 12
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                    color: musicModeBtn.active ? theme.accentForeground : theme.foreground
                                                }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 12

                                        Label {
                                            Layout.preferredWidth: 110
                                            text: qsTr("Sensitivity")
                                            color: win.mutedText
                                        }
                                        Slider {
                                            Layout.fillWidth: true
                                            from: 50
                                            to: 250
                                            stepSize: 10
                                            value: backend.musicSensitivity
                                            onMoved: backend.setMusicSensitivity(Math.round(value))
                                        }
                                        Label {
                                            Layout.preferredWidth: 44
                                            horizontalAlignment: Text.AlignRight
                                            text: qsTr("%1%").arg(backend.musicSensitivity)
                                            color: theme.foreground
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 12

                                        Label {
                                            Layout.preferredWidth: 110
                                            text: qsTr("Intensity")
                                            color: win.mutedText
                                        }
                                        Slider {
                                            Layout.fillWidth: true
                                            from: 20
                                            to: 150
                                            stepSize: 5
                                            value: backend.musicIntensity
                                            onMoved: backend.setMusicIntensity(Math.round(value))
                                        }
                                        Label {
                                            Layout.preferredWidth: 44
                                            horizontalAlignment: Text.AlignRight
                                            text: qsTr("%1%").arg(backend.musicIntensity)
                                            color: theme.foreground
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        Label {
                                            text: qsTr("Colors:")
                                            color: win.mutedText
                                            Layout.rightMargin: 4
                                        }
                                        Repeater {
                                            model: [
                                                { id: 0, label: qsTr("Default") },
                                                { id: 1, label: qsTr("Rainbow") },
                                                { id: 2, label: qsTr("Single color") }
                                            ]
                                            Button {
                                                id: musicColorModeBtn
                                                required property var modelData
                                                readonly property bool active: backend.musicColorMode === modelData.id
                                                height: 28
                                                padding: 10
                                                flat: !active
                                                highlighted: active
                                                Material.roundedScale: theme.radius
                                                onClicked: backend.setMusicColorMode(modelData.id)
                                                contentItem: Label {
                                                    text: musicColorModeBtn.modelData.label
                                                    font.pixelSize: 12
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                    color: musicColorModeBtn.active ? theme.accentForeground : theme.foreground
                                                }
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                    }

                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        visible: backend.musicColorMode === 2

                                        Repeater {
                                            model: win.colorSwatches.slice(0, 11)
                                            Rectangle {
                                                id: musicSwatch
                                                required property string modelData
                                                readonly property bool selected: backend.musicColor.toString().toLowerCase() === modelData.toLowerCase()
                                                width: 24
                                                height: 24
                                                radius: Math.min(4, theme.radius)
                                                color: modelData
                                                border.width: selected ? 2 : 1
                                                border.color: selected ? theme.foreground : win.borderColor

                                                MouseArea {
                                                    anchors.fill: parent
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: backend.setMusicColor(musicSwatch.modelData)
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Device info & udev rule card
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: infoCol.implicitHeight + 24
                                color: win.panelColor
                                border.width: 1
                                border.color: win.borderColor
                                radius: theme.radius

                                ColumnLayout {
                                    id: infoCol
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 6

                                    Label {
                                        text: qsTr("Device information")
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: theme.foreground
                                    }
                                    Label {
                                        text: qsTr("Hardware ID: Evision MK170 (320f:505b, HID 0xFF1C:0x92)")
                                        font.pixelSize: 12
                                        color: win.mutedText
                                    }
                                    Label {
                                        text: backend.devicePath.length > 0
                                              ? qsTr("Interface path: %1").arg(backend.devicePath)
                                              : qsTr("Interface path: not detected")
                                        font.pixelSize: 12
                                        color: win.mutedText
                                    }
                                    Label {
                                        text: qsTr("Linux udev rule for non-root access:")
                                        font.pixelSize: 12
                                        color: theme.foreground
                                    }
                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: ruleLabel.implicitHeight + 16
                                        color: theme.background
                                        border.width: 1
                                        border.color: win.borderColor
                                        radius: Math.min(4, theme.radius)

                                        Label {
                                            id: ruleLabel
                                            anchors.fill: parent
                                            anchors.margins: 8
                                            wrapMode: Text.WrapAnywhere
                                            font.family: "monospace"
                                            font.pixelSize: 11
                                            color: theme.foreground
                                            text: backend.udevRule.trim()
                                        }
                                    }
                                    RowLayout {
                                        spacing: 8
                                        Button {
                                            text: qsTr("Copy udev command")
                                            Material.roundedScale: theme.radius
                                            onClicked: backend.copyUdevCommand()
                                        }
                                        Button {
                                            text: qsTr("Reset profile to defaults")
                                            Material.roundedScale: theme.radius
                                            onClicked: resetDialog.open()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // --- Footer action bar ---
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 54
                color: win.panelColor

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: 1
                    color: win.borderColor
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    spacing: 10

                    Label {
                        objectName: "statusMessage"
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        font.pixelSize: 12
                        color: backend.lastMessageError ? win.dangerColor : win.mutedText
                        text: backend.lastMessage
                    }

                    Button {
                        text: qsTr("Shortcuts (?)")
                        flat: true
                        Material.roundedScale: theme.radius
                        onClicked: helpPopup.open()
                    }
                    Button {
                        text: qsTr("Quit")
                        flat: true
                        Material.roundedScale: theme.radius
                        onClicked: {
                            if (backend.dirty) {
                                quitDialog.open()
                            } else {
                                quitDialog.forceQuit = true
                                Qt.quit()
                            }
                        }
                    }
                    Button {
                        text: qsTr("Revert")
                        enabled: backend.dirty && !backend.busy
                        Material.roundedScale: theme.radius
                        onClicked: backend.revertChanges()
                    }
                    Button {
                        id: applyBtn
                        objectName: "applyButton"
                        text: backend.connected ? qsTr("Apply to keyboard") : qsTr("Save locally")
                        highlighted: true
                        enabled: !backend.busy
                        Material.roundedScale: theme.radius
                        onClicked: backend.applyToKeyboard()
                        contentItem: Label {
                            text: applyBtn.text
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            font.bold: true
                            color: theme.accentForeground
                        }
                    }
                }
            }
        }
    }

    // --- Shortcuts popup ---
    Popup {
        id: helpPopup
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        padding: 20
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }

        ColumnLayout {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            spacing: 8

            Label {
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: 15
                font.bold: true
                color: theme.foreground
            }
            GridLayout {
                columns: 2
                columnSpacing: 24
                rowSpacing: 6
                Label { text: "1 – 4"; font.bold: true; color: theme.accent }
                Label { text: qsTr("Switch tabs"); color: theme.foreground }
                Label { text: "Ctrl+S"; font.bold: true; color: theme.accent }
                Label { text: qsTr("Apply to keyboard"); color: theme.foreground }
                Label { text: "R"; font.bold: true; color: theme.accent }
                Label { text: qsTr("Reconnect keyboard"); color: theme.foreground }
                Label { text: "? / F1"; font.bold: true; color: theme.accent }
                Label { text: qsTr("Show shortcuts"); color: theme.foreground }
                Label { text: "Q"; font.bold: true; color: theme.accent }
                Label { text: qsTr("Quit"); color: theme.foreground }
            }
        }
    }

    // --- Unsaved quit dialog ---
    Dialog {
        id: quitDialog
        property bool forceQuit: false
        anchors.centerIn: Overlay.overlay
        width: 380
        modal: true
        title: qsTr("Unsaved changes")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }
        standardButtons: Dialog.Discard | Dialog.Cancel | Dialog.Save
        onDiscarded: {
            forceQuit = true
            Qt.quit()
        }
        onAccepted: {
            backend.applyToKeyboard()
            forceQuit = true
            Qt.quit()
        }

        contentItem: Label {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            wrapMode: Text.Wrap
            color: theme.foreground
            text: qsTr("You have unapplied changes. Save them before quitting?")
        }
    }

    // --- Reset confirmation dialog ---
    Dialog {
        id: resetDialog
        anchors.centerIn: Overlay.overlay
        width: 380
        modal: true
        title: qsTr("Reset profile")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: backend.resetProfileToDefaults()

        contentItem: Label {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            wrapMode: Text.Wrap
            color: theme.foreground
            text: qsTr("Reset lighting, custom colors, and key mappings for the active profile to factory defaults?")
        }
    }
}
