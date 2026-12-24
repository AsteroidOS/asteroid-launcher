/*
 * SPDX-FileCopyrightText: 2026 Vicy-DE <maier_victor@web.de>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import Nemo.Configuration
import org.nemomobile.lipstick
import org.asteroid.launcher
import org.asteroid.utils

// Always-on display for a screen that keeps its last picture: one picture of
// the selected watchface per minute, each at a slightly different place.
Item {
    id: stillAmbient

    property bool shown: false
    readonly property int minute: Math.floor(face.time.getTime() / 60000)

    visible: shown

    function update() {
        if (!Lipstick.compositor.displayAmbient)
            return
        Date.timeZoneUpdated()
        face.render(new Date())
    }

    ConfigurationValue {
        id: hours12
        key: "/org/asteroidos/settings/use-12h-format"
        defaultValue: false
    }

    ConfigurationValue {
        id: watchFaceSource
        key: "/desktop/asteroid/watchface"
        defaultValue: "file:///usr/share/asteroid-launcher/watchfaces/000-default-digital.qml"
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
    }

    Item {
        // The golden angle brings each minute to a place not used lately
        readonly property real angle: stillAmbient.minute * 2.39996
        readonly property real distance: Math.sqrt((stillAmbient.minute % 64 + 0.5) / 64)
                                         * Math.max(width * 0.02, Math.min(width * 0.06, face.margin))
        x: Math.round(distance * Math.cos(angle))
        y: Math.round(distance * Math.sin(angle))
        width: parent.width
        height: parent.height

        AmbientFace {
            id: face
            anchors.fill: parent
            opacity: level
            source: watchFaceSource.value
            use12H: hours12.value
            round: DeviceSpecs.hasRoundScreen
            onSourceChanged: stillAmbient.update()
            onRendered: {
                if (!Lipstick.compositor.displayAmbient)
                    return
                stillAmbient.shown = true
                Lipstick.compositor.drawStillAmbient()
            }
        }

        // For a watchface that cannot be used
        Text {
            anchors.centerIn: parent
            visible: face.level === 0
            text: Qt.formatTime(face.time, hours12.value ? "h:mm" : "HH:mm")
            color: "#737373"
            font { family: "Roboto"; weight: Font.Light; pixelSize: parent.width * 0.24 }
        }
    }

    Connections {
        target: watchfaceReloader
        function onReloadNeeded() {
            face.reload()
            stillAmbient.update()
        }
    }

    Connections {
        target: Lipstick.compositor
        function onDisplayAmbientEntered() { stillAmbient.update() }
        function onStillAmbientUpdate() { stillAmbient.update() }
        function onDisplayAboutToBeOn() { stillAmbient.shown = false }
        function onDisplayOn() { stillAmbient.shown = false }
        function onDisplayAmbientLeft() { stillAmbient.shown = false }
    }
}
