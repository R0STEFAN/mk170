import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Window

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

    // Live animation clock for lighting effects preview. Stops when inactive,
    // on static/custom/off modes, or on non-lighting tabs.
    property real animPhase: 0.0
    readonly property bool shouldAnimate: root.visible
        && root.mode === "lighting"
        && backend.lightMode !== 0
        && backend.lightMode !== 6
        && backend.lightMode !== 20
        && (!Window.window || Window.window.active)

    Timer {
        interval: 33
        repeat: true
        running: root.shouldAnimate
        onTriggered: {
            const speedFactor = 0.015 + backend.speed * 0.014
            root.animPhase = (root.animPhase + speedFactor) % 1000.0
        }
    }

    function colorFromIntensity(baseHue, intensity, forceRainbow, t) {
        const bright = Math.max(0.22, backend.brightness / 4.0)
        const v = Math.max(0.0, Math.min(1.0, intensity))
        if (forceRainbow || backend.multicolor || backend.lightMode === 4) {
            const h = ((baseHue % 1.0) + 1.0) % 1.0
            return Qt.hsla(h, 0.92, (0.12 + 0.48 * v) * bright, 1.0)
        }
        const c = backend.color
        // Scale single color RGB by intensity and brightness.
        const k = (0.12 + 0.88 * v) * bright
        return Qt.rgba(c.r * k, c.g * k, c.b * k, 1.0)
    }

    function previewColorForKey(modelData) {
        const m = backend.lightMode
        if (m === 0)
            return Qt.rgba(0.12, 0.12, 0.12, 0.25)
        if (m === 20 || root.mode === "paint")
            return modelData.color

        const nx = (modelData.x + modelData.w * 0.5) / backend.keyboardWidth
        const ny = (modelData.y + modelData.h * 0.5) / backend.keyboardHeight
        const dx = nx - 0.5
        const dy = (ny - 0.5) * 0.6
        const dist = Math.sqrt(dx * dx + dy * dy)
        const t = root.animPhase

        switch (m) {
        case 1: // Wave
            return colorFromIntensity(nx - t * 0.5, 0.65 + 0.35 * Math.sin((nx - t * 0.8) * Math.PI * 2), false, t)
        case 2: { // Cloud
            const w = 0.5 + 0.5 * Math.sin((nx * 3.1 + ny * 2.3 - t * 0.55) * Math.PI)
                    * Math.cos((nx * 1.9 - ny * 2.7 + t * 0.35) * Math.PI)
            return colorFromIntensity(nx * 0.6 + ny * 0.4 + t * 0.18, 0.25 + 0.75 * w, false, t)
        }
        case 3: { // Vortex
            const ang = Math.atan2(dy, dx) / (Math.PI * 2) + 0.5
            const swirl = 0.5 + 0.5 * Math.sin((ang * 2.0 + dist * 4.0 - t * 1.1) * Math.PI * 2)
            return colorFromIntensity(ang + dist * 0.8 - t * 0.4, 0.3 + 0.7 * swirl, false, t)
        }
        case 4: // Spectrum
            return colorFromIntensity(t * 0.28, 1.0, true, t)
        case 5: { // Breathing
            const pulse = 0.5 + 0.5 * Math.sin(t * 1.4 * Math.PI)
            return colorFromIntensity(nx * 0.3 + t * 0.1, 0.15 + 0.85 * pulse, false, t)
        }
        case 6: // Static
            return colorFromIntensity(nx * 0.85 + ny * 0.1, 1.0, false, t)
        case 7: { // Trail
            const head = (t * 0.75) % 1.25 - 0.12
            const d = Math.abs(nx - head)
            const v = Math.max(0.0, 1.0 - d * 5.0)
            return colorFromIntensity(nx + t * 0.2, 0.1 + 0.9 * v, false, t)
        }
        case 8: { // Ripple
            const wave = Math.max(0.0, 1.0 - Math.abs(dist - ((t * 0.55) % 0.85)) * 7.5)
            return colorFromIntensity(dist * 1.4 - t * 0.3, 0.1 + 0.9 * wave, false, t)
        }
        case 9: { // Laser
            const row = Math.floor(t * 2.2) % 6
            const curRow = Math.min(5, Math.floor(ny * 6))
            const beam = curRow === row ? Math.max(0.0, 1.0 - Math.abs(nx - ((t * 2.2) % 1.0)) * 5.5) : 0.0
            return colorFromIntensity(ny + t * 0.2, 0.08 + 0.92 * beam, false, t)
        }
        case 10: { // Stars
            const seed = (modelData.hwIndex * 12.9898 + 4.1414)
            const tw = 0.5 + 0.5 * Math.sin(t * (1.8 + (modelData.hwIndex % 5) * 0.55) + seed)
            return colorFromIntensity((modelData.hwIndex * 0.13) % 1.0, Math.pow(tw, 3.0), false, t)
        }
        case 11: { // Fireworks
            const cx = ((Math.floor(t * 0.7) * 37) % 10) / 10.0
            const cy = 0.25 + ((Math.floor(t * 0.7) * 19) % 5) / 10.0
            const rd = Math.sqrt((nx - cx) * (nx - cx) + (ny - cy) * (ny - cy))
            const ring = Math.max(0.0, 1.0 - Math.abs(rd - ((t * 0.7) % 1.0) * 0.55) * 8.0)
            return colorFromIntensity(cx + rd * 2.0, 0.08 + 0.92 * ring, false, t)
        }
        case 12: // Roll
            return colorFromIntensity(ny - t * 0.5, 0.6 + 0.4 * Math.sin((ny - t * 0.8) * Math.PI * 2), false, t)
        case 13: { // Wave Bar
            const h = 0.2 + 0.8 * (0.5 + 0.5 * Math.sin(nx * 10.0 - t * 2.4))
            const lit = (1.0 - ny) <= h ? 1.0 : 0.12
            return colorFromIntensity(nx * 0.85, lit, false, t)
        }
        case 14: { // Supernova
            const s = Math.max(0.0, 1.0 - dist * 1.9 + 0.45 * Math.sin(t * 2.5))
            return colorFromIntensity(0.08 + dist * 0.8 - t * 0.35, s, false, t)
        }
        case 15: { // Rain
            const col = Math.floor(nx * 18)
            const drop = ((t * 1.4 + col * 0.37) % 1.4) - 0.2
            const d = ny - drop
            const v = (d <= 0 && d > -0.45) ? (1.0 + d / 0.45) : 0.08
            return colorFromIntensity(0.55 + col * 0.03, v, false, t)
        }
        case 16: { // Scan
            const pos = 0.5 + 0.48 * Math.sin(t * 1.6)
            const v = Math.max(0.0, 1.0 - Math.abs(nx - pos) * 6.5)
            return colorFromIntensity(0.0 + nx * 0.2, 0.08 + 0.92 * v, false, t)
        }
        case 17: { // Saturation
            const satWave = 0.5 + 0.5 * Math.sin((nx * 2.5 - t * 0.9) * Math.PI)
            return colorFromIntensity(nx * 0.7 + t * 0.15, 0.35 + 0.65 * satWave, false, t)
        }
        case 18: { // Speed
            const streak = 0.5 + 0.5 * Math.sin((nx * 6.0 + ny * 2.0 - t * 3.0) * Math.PI)
            return colorFromIntensity(nx * 0.9 - t * 0.8, 0.15 + 0.85 * Math.pow(streak, 2.0), false, t)
        }
        default:
            return colorFromIntensity(nx * 0.85, 1.0, false, t)
        }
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
                return Qt.tint(base, Qt.rgba(g.r, g.g, g.b, theme.light ? 0.42 : 0.52))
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
