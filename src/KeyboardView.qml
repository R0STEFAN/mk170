import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// Interactive 97-key MK170 physical layout derived from MK170_driver's keyboarddevice.xml.
// Modes: "lighting" (live preview), "paint" (per-key RGB click/drag), "remap" (key selection).
Item {
    id: root

    property string mode: "lighting"
    property color surfaceColor: theme.colors.lighter_background || theme.background
    property color borderColor: theme.colors.selection || theme.accent

    signal keyClicked(int hwIndex)

    readonly property real pad: 12
    readonly property real scaleFactor: Math.min(
        Math.max(0.5, (width - pad * 2) / backend.keyboardWidth),
        Math.max(0.5, (height - pad * 2) / backend.keyboardHeight)
    )
    readonly property real boardW: backend.keyboardWidth * scaleFactor
    readonly property real boardH: backend.keyboardHeight * scaleFactor

    function previewColorForKey(modelData) {
        if (backend.lightMode === 0)
            return Qt.rgba(0.15, 0.15, 0.15, 0.25)
        if (backend.lightMode === 20 || root.mode === "paint") {
            const c = modelData.color
            return c
        }
        const b = Math.max(0.18, backend.brightness / 4.0)
        if (backend.multicolor || backend.lightMode === 4) {
            const hue = ((modelData.x / backend.keyboardWidth) * 0.82
                       + (modelData.y / backend.keyboardHeight) * 0.12) % 1.0
            return Qt.hsla(hue, 0.85, 0.56 * b + 0.12, 1.0)
        }
        return Qt.rgba(backend.color.r, backend.color.g, backend.color.b, 0.3 + 0.7 * b)
    }

    function keycapBg(modelData, isSelected, isHovered) {
        const base = theme.light ? "#e8eaed" : "#1d2026"
        if (root.mode === "paint") {
            const c = modelData.color
            if (c.r + c.g + c.b > 0.04)
                return c
            return base
        }
        if (root.mode === "lighting" && backend.lightMode !== 0) {
            const g = root.previewColorForKey(modelData)
            if (g.r + g.g + g.b > 0.04)
                return Qt.tint(base, Qt.rgba(g.r, g.g, g.b, theme.light ? 0.35 : 0.42))
            return base
        }
        if (root.mode === "remap" && isSelected)
            return theme.accent
        if (root.mode === "remap" && modelData.modified)
            return Qt.tint(base, Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.35))
        if (isHovered)
            return Qt.tint(base, Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.2))
        return base
    }

    function keycapTextColor(bg) {
        const lum = 0.299 * bg.r + 0.587 * bg.g + 0.114 * bg.b
        return lum > 0.55 ? "#14161a" : "#f2f4f8"
    }

    Rectangle {
        id: chassis
        width: root.boardW + root.pad * 2
        height: root.boardH + root.pad * 2
        anchors.centerIn: parent
        radius: Math.min(10, Math.max(theme.radius, 4))
        color: theme.light ? "#d5d8de" : "#121418"
        border.width: 1
        border.color: theme.colors.selection || (theme.light ? "#bcc2cc" : "#2b303a")

        // Keep physical keyboard coordinates left-to-right even in RTL locales.
        Item {
            id: keyArea
            x: root.pad
            y: root.pad
            width: root.boardW
            height: root.boardH
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true

            Repeater {
                id: keyRepeater
                model: backend.keysModel

                delegate: Rectangle {
                    id: keycap
                    required property var modelData
                    readonly property bool isSelected: root.mode === "remap" && backend.selectedKey === modelData.hwIndex
                    readonly property bool isHovered: hoverHandler.hovered
                    readonly property color glowColor: root.previewColorForKey(modelData)
                    readonly property color bgColor: root.keycapBg(modelData, isSelected, isHovered)

                    x: modelData.x * root.scaleFactor
                    y: modelData.y * root.scaleFactor
                    width: Math.max(12, modelData.w * root.scaleFactor - 1.5)
                    height: Math.max(12, modelData.h * root.scaleFactor - 1.5)
                    radius: Math.min(4, Math.max(2, theme.radius / 2))
                    color: bgColor
                    border.width: isSelected ? 2 : 1
                    border.color: {
                        if (isSelected)
                            return theme.accentForeground
                        if (root.mode === "remap" && modelData.modified)
                            return theme.accent
                        if (root.mode === "lighting" && backend.lightMode !== 0)
                            return Qt.rgba(glowColor.r, glowColor.g, glowColor.b, 0.92)
                        return theme.light ? "#9da4b0" : "#343945"
                    }

                    // Subtle bottom LED bar in lighting mode.
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: 2
                        height: Math.max(2, Math.round(2.5 * root.scaleFactor / 1.5))
                        radius: 1
                        visible: root.mode === "lighting" && backend.lightMode !== 0
                        color: keycap.glowColor
                    }

                    // Modified-key dot in remap mode.
                    Rectangle {
                        width: 5
                        height: 5
                        radius: 2.5
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: 3
                        visible: root.mode === "remap" && modelData.modified
                        color: keycap.isSelected ? theme.accentForeground : theme.accent
                    }

                    Label {
                        anchors.fill: parent
                        anchors.margins: 1
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: root.mode === "remap" && modelData.modified
                              ? modelData.assignedLabel
                              : modelData.label
                        color: keycap.isSelected ? theme.accentForeground : root.keycapTextColor(keycap.bgColor)
                        font.pixelSize: Math.max(8, Math.min(12, Math.round(7.4 * root.scaleFactor)))
                        font.bold: keycap.isSelected || (root.mode === "remap" && modelData.modified)
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }

                    HoverHandler { id: hoverHandler }

                    ToolTip.visible: isHovered
                    ToolTip.delay: 350
                    ToolTip.text: root.mode === "remap"
                                  ? modelData.fullName + " → " + modelData.assignedLabel
                                  : modelData.fullName
                }
            }

            // Single drag/click MouseArea across the key plane so paint-dragging glides smoothly.
            MouseArea {
                anchors.fill: parent
                enabled: root.mode === "paint" || root.mode === "remap"
                cursorShape: root.mode === "paint" ? Qt.CrossCursor : Qt.PointingHandCursor
                preventStealing: true

                function hitKey(px, py) {
                    const lx = px / root.scaleFactor
                    const ly = py / root.scaleFactor
                    const keys = backend.keysModel
                    for (let i = 0; i < keys.length; ++i) {
                        const k = keys[i]
                        if (lx >= k.x && lx <= k.x + k.w && ly >= k.y && ly <= k.y + k.h)
                            return k.hwIndex
                    }
                    return -1
                }

                onPressed: (mouse) => {
                    const idx = hitKey(mouse.x, mouse.y)
                    if (idx >= 0) {
                        if (root.mode === "paint")
                            backend.paintKey(idx)
                        else
                            backend.setSelectedKey(idx)
                        root.keyClicked(idx)
                    }
                }
                onPositionChanged: (mouse) => {
                    if (pressed && root.mode === "paint") {
                        const idx = hitKey(mouse.x, mouse.y)
                        if (idx >= 0)
                            backend.paintKey(idx)
                    }
                }
            }
        }
    }
}
