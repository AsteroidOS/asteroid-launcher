/*
 * SPDX-FileCopyrightText: 2026 Vicy-DE <maier_victor@web.de>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

import QtQuick
import Nemo.Mce

// What a watchface finds around it on the home screen, in ambient mode
Item {
    property alias time: wallClock.time
    property alias hours12: use12H.value
    property alias source: faceLoader.source
    property alias status: faceLoader.status

    readonly property bool displayAmbient: true
    readonly property bool nightstand: false

    function enter() { compositor.displayAmbientEntered() }
    // Some watchfaces place a text by the width it had one tick before
    function tick() { wallClock.timeChanged() }

    QtObject {
        id: compositor
        readonly property bool displayAmbient: true
        signal displayAmbientEntered()
        signal displayAmbientLeft()
    }
    QtObject {
        id: wallClock
        property date time
        readonly property bool enabled: true
    }
    QtObject {
        id: use12H
        property bool value
    }
    QtObject {
        id: burnInProtectionManager
        property int widthOffset
        property int heightOffset
        property int leftOffset
        property int rightOffset
        property int topOffset
        property int bottomOffset
    }
    MceBatteryLevel { id: batteryChargePercentage }

    Loader {
        id: faceLoader
        anchors.fill: parent
        asynchronous: true
    }
}
