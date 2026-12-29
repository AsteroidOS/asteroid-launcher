/*
 * Copyright (C) 2026 Timo Könnecke <github.com/moWerk>
 *               2015 Florent Revest <revestflo@gmail.com>
 *               2014 Aleksi Suomalainen <suomalainen.aleksi@gmail.com>
 * All rights reserved.
 *
 * You may use this file under the terms of BSD license as follows:
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above copyright
 *       notice, this list of conditions and the following disclaimer in the
 *       documentation and/or other materials provided with the distribution.
 *     * Neither the name of the author nor the
 *       names of its contributors may be used to endorse or promote products
 *       derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

import QtQuick
import Nemo.Configuration
import Nemo.DBus
import Nemo.KeepAlive 1.2
import Nemo.Mce
import org.nemomobile.lipstick
import org.asteroid.settings
import org.asteroid.controls
import org.asteroid.utils
import org.asteroid.launcher
import "desktop.js" as Desktop

Item {
    id: desktop
    width: Dims.w(100)
    height: Dims.h(100)
    z: splash.visible ? 10 : 0

    visible: Lipstick.compositor.homeActive || aboutToOpen || aboutToClose || aboutToMinimize
    enabled: visible

    // Requests the active watchface Loader to reload from disk. A signal, so
    // the handler can live in the Loader's own scope.
    signal watchfaceReloadRequested()

    AppLauncherBackground { id: alb }

    property var defaultCenterColor: alb.centerColor("/usr/share/asteroid-launcher/default-colors.desktop")
    property var defaultOuterColor: alb.outerColor("/usr/share/asteroid-launcher/default-colors.desktop")

    property var launcherCenterColor: defaultCenterColor
    property var launcherOuterColor: defaultOuterColor
    property var launcherColorOverride: false

    property var displayAmbient: Lipstick.compositor.displayAmbient

    /* Background gradient colours handed to the wallpaper. While scrolling down
     * to the launcher (normalizedVerOffset in (0,1]) they fade from the default
     * colours towards the launcher's colours; everywhere else, and whenever an
     * app launcher overrides the colours itself, they stay at the defaults.
     * Pure bindings, so they always match the current grid position. */
    function mixColor(a, b, t) {
        return Qt.rgba(a.r*t + b.r*(1-t), a.g*t + b.g*(1-t), a.b*t + b.b*(1-t), a.a*t + b.a*(1-t))
    }
    property var bgCenterColor: (!launcherColorOverride && grid.normalizedVerOffset > 0)
                              ? mixColor(launcherCenterColor, defaultCenterColor, grid.normalizedVerOffset)
                              : defaultCenterColor
    property var bgOuterColor: (!launcherColorOverride && grid.normalizedVerOffset > 0)
                             ? mixColor(launcherOuterColor, defaultOuterColor, grid.normalizedVerOffset)
                             : defaultOuterColor

    /* Wallpaper darkening overlay opacity, expressed as the maximum of two
     * independent, declarative contributions so it can never get stranded the
     * way the old imperative signal handlers could:
     *  - scrollDarken tracks the grid offset (instant, follows the finger).
     *    The launcher page (verOffset > 0) is intentionally not darkened unless
     *    a launcher overrides the background colours.
     *  - ambientDarken is toggled by the ambient signals and fades over 300ms. */
    property real scrollDarken: displayAmbient ? 0.0
                              : (grid.normalizedVerOffset > 0 && !launcherColorOverride) ? 0.0
                              : Math.max(Math.abs(grid.normalizedHorOffset), Math.abs(grid.normalizedVerOffset)) * 0.4
    property real ambientDarken: 0.0
    Behavior on ambientDarken { NumberAnimation { duration: 300 } }

    property var compositor: Lipstick.compositor

    property bool aboutToOpen: false
    property bool aboutToClose: false
    property bool aboutToMinimize: false

    /*
     * The nightstand property is for use by watchfaces to signal them to, for example,
     * enable a visual display of battery charge level, as with a ring around the perimeter
     * of the watch that wouldn't normally be displayed.
     */
    property alias nightstand: nightstandMode.active

    onAboutToCloseChanged: grid.moveTo(0, 0)
    onAboutToMinimizeChanged: grid.moveTo(0, 1)

    Component.onCompleted: {
        Desktop.desktop = desktop
        Desktop.panelsGrid = grid
        lipstickSettings.lockScreen(true)
        if(!firstRunDone.value)
            firstRunComponent.createObject(desktop)
    }

    ConfigurationValue {
        id: firstRunDone
        key: "/org/asteroidos/launcher/firstRunDone"
        defaultValue: false
    }

    DBusInterface {
        id: mce
        bus: DBus.SystemBus
        service: "com.nokia.mce"
        path: "/com/nokia/mce/request"
        iface: "com.nokia.mce.request"
    }

    Splash {
        id: splash
        z: 9
    }

    Component {
        id: firstRunComponent
        Item {
            id: firstRun
            anchors.fill: parent
            z: 8

            DisplayBlanking { preventBlanking: true }

            Component.onCompleted: mce.call("req_tklock_mode_change", ["unlocked"])

            Tutorial {
                onFinished: {
                    mce.call("req_tklock_mode_change", ["locked"])
                    firstRunDone.value = true
                    firstRun.destroy()
                }
            }
            FirstRunConfig { }
        }
    }

    ConfigurationValue {
        id: bipLevel
        key: "/org/asteroidos/settings/burn-in-protection-level"
        defaultValue: DeviceSpecs.needsBurnInProtection ? 1.0 : 0.0
    }

    ConfigurationValue {
        id: alwaysOnDisplay
        key: "/org/asteroidos/settings/always-on-display"
        defaultValue: true
    }

    Item {
        id: burnInProtectionManager

        // Maximum offset before components from other grid becomes visible.
        property int maximumWidthOffset: Dims.w(27)
        property int maximumHeightOffset: Dims.h(27)

        property int leftOffset: Dims.w(2)
        property int rightOffset: Dims.w(2)
        property int topOffset: Dims.h(2)
        property int bottomOffset: Dims.h(2)

        // The maximum allowed movement in x and y direction.
        property int widthOffset
        property int heightOffset

        // Enable/disable burn in protection.
        enabled: DeviceSpecs.needsBurnInProtection && bipLevel.value > 0.0
        readonly property real bipMultiplier: Math.max(0.0, Math.min(1.0, bipLevel.value))

        onHeightOffsetChanged: {
            topOffset = heightOffset/2
            bottomOffset = topOffset
        }

        onWidthOffsetChanged: {
            leftOffset = widthOffset/2
            rightOffset = leftOffset
        }

        onLeftOffsetChanged: if (leftOffset > maximumWidthOffset/2) leftOffset = maximumWidthOffset/2
        onRightOffsetChanged: if (rightOffset > maximumWidthOffset/2) rightOffset = maximumWidthOffset/2
        onTopOffsetChanged: if (topOffset > maximumHeightOffset/2) topOffset = maximumHeightOffset/2
        onBottomOffsetChanged: if (bottomOffset > maximumHeightOffset/2) bottomOffset = maximumHeightOffset/2

        function setActiveWatchFaceArea(x, y, w, h) {
            leftOffset = Math.min(x, maximumWidthOffset/2)
            topOffset = Math.min(y, maximumHeightOffset/2)
            rightOffset = Math.min(Dims.w(100)-w-x, maximumWidthOffset/2)
            bottomOffset = Math.min(Dims.h(100)-h-y, maximumHeightOffset/2)
        }
        function setCenterWatchFaceArea(w, h) {
            widthOffset = Dims.w(100)-w
            heightOffset = Dims.h(100)-h
        }
        function resetOffsets() {
            leftOffset = Dims.w(2)
            rightOffset = Dims.w(2)
            topOffset = Dims.h(2)
            bottomOffset = Dims.h(2)
        }
    }

    WallClock {
        id: wallClock
        enabled: desktop.visible
        updateFrequency: WallClock.Second
    }

    MceChargerType {
        id: mceChargerType
    }

    ConfigurationValue {
        id: use12H
        key: "/org/asteroidos/settings/use-12h-format"
        defaultValue: false
    }

    Timer {
        id: wallClockAmbientTimeout
        interval: 200
        repeat: false
        onTriggered: Lipstick.compositor.setAmbientUpdatesEnabled(false)
    }

    LauncherModel {
        id: launcherModel
    }

    DisplaySettings { 
        id: displaySettings
    }

    Connections {
        target: Lipstick.compositor
        function onDisplayAboutToBeOn() {
            wallClockAmbientTimeout.stop()
            wallClock.enabled = true
        }
        function onDisplayAboutToBeOff() { wallClock.enabled = false }
        function onDisplayOn() {
            grid.animateIndicators()
            ambientDarken = 0
            if (Lipstick.compositor.ambientEnabled) grid.moveTo(0, 0)
        }
        function onDisplayAmbientEntered() {
            ambientDarken = 1
            grid.hideOffscreen();
        }
        function onDisplayAmbientLeft() {
            if (burnInProtectionManager.enabled) leftIndicator.anchors.verticalCenterOffset = 0
        }
        function onDisplayAmbientUpdate() {
            // Perform burn in protection
            if (burnInProtectionManager.enabled) {
                var xRange = (burnInProtectionManager.leftOffset + burnInProtectionManager.rightOffset) * burnInProtectionManager.bipMultiplier
                var yRange = (burnInProtectionManager.topOffset + burnInProtectionManager.bottomOffset) * burnInProtectionManager.bipMultiplier
                grid.contentX = Math.random() * xRange - burnInProtectionManager.leftOffset * burnInProtectionManager.bipMultiplier
                grid.contentY = Math.random() * yRange - burnInProtectionManager.topOffset * burnInProtectionManager.bipMultiplier

                leftIndicator.anchors.horizontalCenterOffset = (Math.random() * 2) * leftIndicator.finWidth
                leftIndicator.anchors.verticalCenterOffset = (Math.random() - 0.5) * 4 * leftIndicator.finWidth
            }
            // Give watchface some time to update, then go back to deep sleep.
            wallClockAmbientTimeout.start();
        }
    }

    ConfigurationValue {
        id: watchFaceSource
        key: "/desktop/asteroid/watchface"
        defaultValue: "file:///usr/share/asteroid-launcher/watchfaces/000-default-digital.qml"
        onValueChanged: burnInProtectionManager.resetOffsets()
    }

    ConfigurationValue {
        id: appLauncherSource
        key: "/desktop/asteroid/applauncher"
        defaultValue: "file:///usr/share/asteroid-launcher/applauncher/000-default-horizontal.qml"
    }

    ConfigurationValue {
        id: watchfaceNightstandSource
        key: "/desktop/asteroid/nightstand/watchface"
        defaultValue: "file:///usr/share/asteroid-launcher/watchfaces/000-default-digital.qml"
    }

    ConfigurationValue {
        id: nightstandBrightness
        key: "/desktop/asteroid/nightstand/brightness"
        defaultValue: 30
    }

    ConfigurationValue {
        id: nightstandDelay
        key: "/desktop/asteroid/nightstand/delay"
        defaultValue: 5
    }

    ConfigurationValue {
        id: nightstandEnabled
        key: "/desktop/asteroid/nightstand/enabled"
        defaultValue: true
    }

    ConfigurationValue {
        id: nightstandAlwaysOnDisplay
        key: "/desktop/asteroid/nightstand/always-on-display"
        defaultValue: true
    }

    ConfigurationValue {
        id: nightstandUseCustomWatchface
        key: "/desktop/asteroid/nightstand/use-custom-watchface"
        defaultValue: false
    }

    Item {
        id: nightstandMode
        readonly property bool active: ready || nightstandDelayTimer.running
        readonly property bool ready: nightstandEnabled.value && mceChargerType.type != MceChargerType.None
        property int oldBrightness: 100
        onReadyChanged: {
            if (ready) {
                if (nightstandDelayTimer.running) {
                    // timer was holding off, so cancel timer
                    nightstandDelayTimer.stop()
                } else {
                    // enter nightstand mode
                    oldBrightness = displaySettings.brightness
                    displaySettings.brightness = nightstandBrightness.value
                    displaySettings.lowPowerModeEnabled = nightstandAlwaysOnDisplay.value
                }
            } else {
                if (nightstandEnabled.value) {
                    // start off-charger timer
                    nightstandDelayTimer.restart()
                } else {
                    // mode disabled, so 
                    // exit nightstand mode immediately
                    nightstandDelayTimer.stop()
                    displaySettings.brightness = oldBrightness
                    displaySettings.lowPowerModeEnabled = alwaysOnDisplay.value
                }
            }
        }
        Timer {
            id: nightstandDelayTimer
            interval: nightstandDelay.value * 1000
            repeat: false
            onTriggered: {
                // timer expired, so restore brightness
                displaySettings.brightness = nightstandMode.oldBrightness
                displaySettings.lowPowerModeEnabled = alwaysOnDisplay.value
            }
        }
    }

    Connections {
        target: localeManager
        function onChangesObserverChanged() {
            var watchFaceSourceBackup = watchFaceSource.value
            watchFaceSource.value = ""
            watchFaceSource.value = watchFaceSourceBackup
            var appLauncherSourceBackup = appLauncherSource.value
            appLauncherSource.value = ""
            appLauncherSource.value = appLauncherSourceBackup
        }
    }

    Connections {
        target: watchfaceReloader
        // A watchface was just installed into the user folder; the C++ side has
        // dropped the component cache, so re-trigger the loader to re-read the
        // directory and pick the new face up live.
        function onReloadNeeded() {
            desktop.watchfaceReloadRequested()
        }
    }

    Component { id: topPanel;    QuickPanel      { } }
    Component { id: leftPanel;   NotificationsPanel { panelsGrid: grid } }
    Component { id: rightPanel;  Today              { } }
    Component {
        id: centerPanel;
        Item {
            property bool nightstandWatchfaceActive: nightstandMode.active && nightstandUseCustomWatchface.value && watchfaceNightstandSource.value != watchFaceSource.value
            Loader {
                id: nightstandWatchfaceLoader
                opacity: nightstandWatchfaceActive ? 1.0 : 0.0
                visible: opacity
                anchors.fill: parent
                source: watchfaceNightstandSource.value
                Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.InCirc } }
            }
            Loader {
                id: watchfaceLoader
                opacity: !nightstandWatchfaceActive ? 1.0 : 0.0
                visible: opacity
                Behavior on opacity { NumberAnimation { duration: 200; easing.type: Easing.InCirc} }
                anchors.fill: parent
                source: watchFaceSource.value

                // Reinstantiate to re-read the source from disk. Toggling the
                // Loader instead of rewriting the dconf-backed watchFaceSource
                // avoids a cross-process write that can clobber a concurrent
                // activation.
                Connections {
                    target: desktop
                    function onWatchfaceReloadRequested() {
                        watchfaceLoader.active = false
                        watchfaceLoader.active = true
                    }
                }

                // Regenerate the preview of the now-active face at 40% of
                // the screen width. The renderer skips a face whose preview on
                // disk is newer than its QML, so the binding firing at boot for
                // the unchanged current face costs nothing.
                onSourceChanged: if (source != "") watchfacePreviewRenderer.requestPreview(source, Math.round(Dims.w(40)))
            }
        }
    }
    Component {
        id: bottomPanel
        Loader {
            id: appLauncher
            property bool fakePressed:     false
            property bool toTopAllowed:    true
            property bool toBottomAllowed: true
            property bool toLeftAllowed:   true
            property bool toRightAllowed:  true
            property bool forbidTop: false
            property bool forbidBottom: false
            property bool forbidLeft: false
            property bool forbidRight: false
            source: appLauncherSource.value
            onStatusChanged: {
                if (appLauncher.status == Loader.Ready) {
                    Desktop.appLauncher = appLauncher.item
                }
            }
        }
    }

    PanelsGrid {
        id: grid 
        anchors.fill: parent
        Component.onCompleted: {
            addPanel(0, 0, centerPanel)
            var al = addPanel(0, 1, bottomPanel)
            addPanel(1, 0, rightPanel)
            var np = addPanel(-1, 0, leftPanel)
            addPanel(0, -1, topPanel)

            rightIndicator.visible  = Qt.binding(function() { return ((grid.toLeftAllowed   || (grid.currentVerticalPos == 1 && al.toLeftAllowed ))   && !displayAmbient)})
            leftIndicator.visible   = Qt.binding(function() { return ((grid.toRightAllowed  || (grid.currentVerticalPos == 1 && al.toRightAllowed))   && (!displayAmbient || !np.modelEmpty))})
            topIndicator.visible    = Qt.binding(function() { return ((grid.toBottomAllowed || (grid.currentVerticalPos == 1 && al.toBottomAllowed )) && !displayAmbient)})
            bottomIndicator.visible = Qt.binding(function() { return ((grid.toTopAllowed    || (grid.currentVerticalPos == 1 && al.toTopAllowed ))    && !displayAmbient)})

            leftIndicator.keepExpanded = Qt.binding(function() { return !np.modelEmpty && grid.currentHorizontalPos == 0 && grid.currentVerticalPos == 0 })
        }
    }

    NotificationIndicator {
        id: notifIndic
        anchors.top: parent.top
        anchors.topMargin: Dims.h(5)
        height: Dims.h(8)
        width: parent.width
        panelsGrid: grid
    }

    Indicator { id: rightIndicator; edge: Qt.RightEdge }
    Indicator { id: leftIndicator; edge: Qt.LeftEdge }
    Indicator { id: topIndicator; edge: Qt.TopEdge }
    Indicator { id: bottomIndicator; edge: Qt.BottomEdge }

    Timer {
        id: lockscreenDelay
        interval: 150
        repeat: false
        onTriggered: grid.moveTo(0, 0)
    }

    Connections {
        target: Lipstick.compositor
        function onDisplayOff() { lockscreenDelay.start() }
     }

// Wallpaper
    ConfigurationValue {
        id: wallpaperSource
        key: "/desktop/asteroid/background-filename"
        defaultValue: "file:///usr/share/asteroid-launcher/wallpapers/full/000-flatmesh.qml"

        function updateWallpaper() {
            var endsWithQml = /qml$/;
            if (endsWithQml.test(wallpaperSource.value)) {
                wallpaperLoader.sourceComponent = undefined
                wallpaperLoader.source = wallpaperSource.value
            } else {
                wallpaperLoader.source = ""
                wallpaperLoader.sourceComponent = imageWallpaper
            }
        }

        Component.onCompleted: updateWallpaper()
        onValueChanged: updateWallpaper()
    }

    Item {
        id: wallpaper
        width: parent.width * 1.1
        height: parent.height * 1.1
        visible: wallpaperDarkener.opacity != 1.0
        enabled: visible
        z: -100
        anchors.verticalCenter: parent.verticalCenter
        anchors.horizontalCenter: parent.horizontalCenter
        // Parallax: shift the wallpaper by 5% of the screen against the scroll
        // direction. Pure bindings on the grid offset, so they always settle to
        // the right place no matter how the position was reached.
        anchors.horizontalCenterOffset: grid.normalizedHorOffset * grid.width  * (-0.05)
        anchors.verticalCenterOffset:   grid.normalizedVerOffset * grid.height * (-0.05)
        Behavior on opacity { NumberAnimation { duration: 400 } }

        Component {
            id: imageWallpaper
            Image { source: wallpaperSource.value }
        }

        Loader {
            id: wallpaperLoader
            anchors.fill: parent
        }
    }

    Rectangle {
        id: wallpaperDarkener
        anchors.fill: wallpaper
        z: -99
        color: "#000000"
        opacity: Math.max(scrollDarken, ambientDarken)
        visible: opacity != 0.0
    }
}
