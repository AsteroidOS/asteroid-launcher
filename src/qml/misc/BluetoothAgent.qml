/*
 * Copyright (C) 2017 Florent Revest <revestflo@gmail.com>
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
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
import Qt5Compat.GraphicalEffects
import org.asteroid.controls
import org.nemomobile.lipstick

Item {
    id: btAgent

    anchors.fill: parent
    visible: bluetoothAgent.windowVisible

    readonly property int agentState: bluetoothAgent.state
    readonly property bool entering: agentState === BluetoothAgent.ReqPinCode
                                     || agentState === BluetoothAgent.ReqPasskey
    readonly property bool displaying: agentState === BluetoothAgent.DispPinCode
                                       || agentState === BluetoothAgent.DispPasskey
    property string digits: ""

    onAgentStateChanged: digits = ""

    function accept() {
        if (agentState === BluetoothAgent.ReqPinCode)
            bluetoothAgent.pinCode = digits
        else if (agentState === BluetoothAgent.ReqPasskey)
            bluetoothAgent.passkey = parseInt(digits, 10)
        bluetoothAgent.userAccepts()
    }

    // The dialog is sized against a centered square (the shorter screen edge)
    // instead of Dims, so the pairing circle stays a circle and everything
    // centers on non-square screens.
    Item {
        id: content
        anchors.centerIn: parent
        width: Math.min(parent.width, parent.height)
        height: width

        Item {
            id: circleWrapper
            anchors.fill: parent
            Rectangle {
                id: circle
                anchors.centerIn: parent
                width: btAgent.entering ? content.width : content.width * 0.7
                height: width
                radius: width/2
                color: "#f4f4f4"
            }
        }
        DropShadow {
            anchors.fill: circleWrapper
            horizontalOffset: 0
            verticalOffset: 0
            radius: 8.0
            samples: 17
            color: "#80000000"
            source: circleWrapper
            cached: true
        }

        Icon {
            id: icon
            visible: !btAgent.entering
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -content.width * 0.2
            width: content.width * 0.2
            height: width
            color: "#666666"
            name: "ios-bluetooth"
        }

        Label {
            id: summary
            anchors.top: btAgent.entering ? content.top : icon.bottom
            anchors.topMargin: btAgent.entering ? content.width * 0.08 : content.width * 0.03
            width: content.width * 0.7
            horizontalAlignment: Text.AlignHCenter
            anchors.horizontalCenter: parent.horizontalCenter
            color: "#666666"
            font.pixelSize: content.width * 0.05
            clip: true
            elide: Text.ElideRight
            text: {
                switch (btAgent.agentState) {
                case BluetoothAgent.AuthService:
                case BluetoothAgent.ReqAuthorization:
                    //% "Authorize:"
                    return qsTrId("id-btagent-authorize") + localeManager.changesObserver
                case BluetoothAgent.ReqConfirmation:
                    //% "Confirm:"
                    return qsTrId("id-btagent-confirm") + localeManager.changesObserver
                case BluetoothAgent.DispPasskey:
                    //% "Pass Key:"
                    return qsTrId("id-btagent-passkey") + localeManager.changesObserver
                case BluetoothAgent.ReqPasskey:
                    //% "Enter Key"
                    return qsTrId("id-btagent-enterkey") + localeManager.changesObserver
                case BluetoothAgent.DispPinCode:
                    //% "PIN Code:"
                    return qsTrId("id-btagent-pincode") + localeManager.changesObserver
                case BluetoothAgent.ReqPinCode:
                    //% "Enter PIN Code"
                    return qsTrId("id-btagent-enter-pincode") + localeManager.changesObserver
                }
                return ""
            }
        }

        Label {
            id: body
            anchors.top: summary.bottom
            width: content.width * (btAgent.entering ? 0.45 : 0.7)
            height: content.width * 0.1
            anchors.horizontalCenter: parent.horizontalCenter
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: "#666666"
            font.bold: true
            font.pixelSize: content.width * (btAgent.entering ? 0.07 : 0.05)
            clip: true
            maximumLineCount: 1
            elide: btAgent.entering ? Text.ElideLeft : Text.ElideRight
            text: {
                if (btAgent.entering)
                    return btAgent.digits
                switch (btAgent.agentState) {
                case BluetoothAgent.ReqConfirmation:
                case BluetoothAgent.DispPasskey:
                    return ("000000" + bluetoothAgent.passkey).slice(-6)
                case BluetoothAgent.DispPinCode:
                case BluetoothAgent.AuthService:
                    return bluetoothAgent.pinCode
                }
                return ""
            }
        }

        IconButton {
            visible: btAgent.entering && btAgent.digits.length > 0
            iconColor: "#666666"
            iconName: "ios-backspace-outline"
            width: content.width * 0.1
            anchors.left: body.right
            anchors.verticalCenter: body.verticalCenter
            onClicked: btAgent.digits = btAgent.digits.slice(0, -1)
        }

        Grid {
            visible: btAgent.entering
            columns: 3
            spacing: content.width * 0.025
            anchors.top: body.bottom
            anchors.topMargin: content.width * 0.01
            anchors.horizontalCenter: parent.horizontalCenter

            Repeater {
                model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "cancel", "0", "accept"]

                Item {
                    width: content.width * 0.145
                    height: width

                    Rectangle {
                        anchors.fill: parent
                        radius: width/2
                        color: key.pressed ? "#d0d0d0" : "#e6e6e6"
                        visible: modelData.length === 1
                    }

                    Label {
                        anchors.centerIn: parent
                        visible: modelData.length === 1
                        color: "#444444"
                        font.pixelSize: parent.width * 0.45
                        text: modelData
                    }

                    Icon {
                        anchors.fill: parent
                        visible: modelData.length > 1
                        color: "#666666"
                        opacity: modelData !== "accept" || btAgent.digits.length > 0 ? 1.0 : 0.3
                        name: modelData === "accept" ? "ios-checkmark-circle-outline" : "ios-close-circle-outline"
                    }

                    MouseArea {
                        id: key
                        anchors.fill: parent
                        onClicked: {
                            if (modelData === "cancel")
                                bluetoothAgent.userCancels()
                            else if (modelData === "accept") {
                                if (btAgent.digits.length > 0)
                                    btAgent.accept()
                            } else if (btAgent.digits.length < (btAgent.agentState === BluetoothAgent.ReqPasskey ? 6 : 16))
                                btAgent.digits += modelData
                        }
                    }
                }
            }
        }

        IconButton {
            id: cancelButton
            visible: !btAgent.entering && btAgent.agentState !== BluetoothAgent.Idle
            iconColor: "#666666"
            iconName: "ios-close-circle-outline"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: btAgent.displaying ? 0 : -content.width * 0.12
            anchors.bottom: parent.bottom
            anchors.bottomMargin: content.width * 0.21
            onClicked: bluetoothAgent.userCancels()
        }

        IconButton {
            id: confirmButton
            visible: !btAgent.entering && !btAgent.displaying && btAgent.agentState !== BluetoothAgent.Idle
            iconColor: "#666666"
            iconName: "ios-checkmark-circle-outline"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: content.width * 0.12
            anchors.bottom: parent.bottom
            anchors.bottomMargin: content.width * 0.21
            onClicked: btAgent.accept()
        }
    }

    Behavior on opacity {
        NumberAnimation { duration: 200 }
    }
}
