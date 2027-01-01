/*
 * Copyright (C) 2017 - Florent Revest <revestflo@gmail.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include <QDBusInterface>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusPendingCall>
#include <QDBusVariant>

#include "bluetoothagent.h"

#define AGENT_CAPABILITY        "DisplayYesNo"

BluetoothAgent::BluetoothAgent(QObject *parent) : QObject(parent)
{
    m_mceDbus = new QDBusInterface("com.nokia.mce", "/com/nokia/mce/request", "com.nokia.mce.request", QDBusConnection::systemBus());
    QDBusConnection bus = QDBusConnection::systemBus();
    mPath = "/org/nemomobile/lipstick/agent";
    bus.registerObject(mPath, this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties);

    mWatcher = new QDBusServiceWatcher("org.bluez", bus);
    connect(mWatcher, SIGNAL(serviceRegistered(const QString&)), this, SLOT(serviceRegistered(const QString&)));
    connect(mWatcher, SIGNAL(serviceUnregistered(const QString&)), this, SLOT(serviceUnregistered(const QString&)));

    if(bus.interface()->isServiceRegistered("org.bluez").value())
        serviceRegistered("org.bluez");

    state = Idle;
    pinCode = "";
    passkey = 0;
}

void BluetoothAgent::serviceRegistered(const QString&)
{
    QDBusInterface agentManager("org.bluez", "/org/bluez", "org.bluez.AgentManager1", QDBusConnection::systemBus());
    agentManager.call("RegisterAgent", QVariant::fromValue(getPath()), AGENT_CAPABILITY);
    agentManager.asyncCall("RequestDefaultAgent", QVariant::fromValue(getPath()));
}

void BluetoothAgent::serviceUnregistered(const QString&)
{
    m_pendingReply = false;
    close();
}

void BluetoothAgent::setTrusted(QDBusObjectPath path)
{
    QDBusInterface device("org.bluez", path.path(), "org.freedesktop.DBus.Properties", QDBusConnection::systemBus());
    device.asyncCall("Set", "org.bluez.Device1", "Trusted", true);
}

void BluetoothAgent::show(State s, QDBusObjectPath object)
{
    unwatchDevice();
    device = object;
    QDBusConnection::systemBus().connect("org.bluez", device.path(), "org.freedesktop.DBus.Properties",
                                         "PropertiesChanged", this,
                                         SLOT(devicePropertiesChanged(QString, QVariantMap, QStringList)));
    setWindowVisible(true);
    setState(s);
}

void BluetoothAgent::defer(State s, QDBusObjectPath object, const QDBusMessage &message)
{
    if (m_pendingReply)
        QDBusConnection::systemBus().send(m_latestMessage.createErrorReply("org.bluez.Error.Canceled", "Canceled"));
    message.setDelayedReply(true);
    m_latestMessage = message;
    m_pendingReply = true;
    show(s, object);
}

void BluetoothAgent::close()
{
    unwatchDevice();
    setWindowVisible(false);
    setState(Idle);
}

void BluetoothAgent::unwatchDevice()
{
    if (device.path().isEmpty())
        return;
    QDBusConnection::systemBus().disconnect("org.bluez", device.path(), "org.freedesktop.DBus.Properties",
                                            "PropertiesChanged", this,
                                            SLOT(devicePropertiesChanged(QString, QVariantMap, QStringList)));
}

void BluetoothAgent::devicePropertiesChanged(QString interface, QVariantMap changed, QStringList)
{
    if (interface != "org.bluez.Device1" || (state != DispPinCode && state != DispPasskey))
        return;
    // Nothing answers a displayed code, so close once the pairing is done or the device is gone.
    if (changed.value("Paired").toBool() || (changed.contains("Connected") && !changed.value("Connected").toBool()))
        close();
}

QDBusObjectPath BluetoothAgent::getPath()
{
    return QDBusObjectPath(mPath);
}

BluetoothAgent::State BluetoothAgent::getState()
{
    return state;
}

void BluetoothAgent::setState(State s)
{
    if(state != s) {
        state = s;
        emit stateChanged();
    }
}

QString BluetoothAgent::getPinCode()
{
    return pinCode;
}

void BluetoothAgent::setPinCode(QString s)
{
    if(pinCode != s) {
        pinCode = s;
        emit pinCodeChanged();
    }
}

quint32 BluetoothAgent::getPasskey()
{
    return passkey;
}

void BluetoothAgent::setPasskey(quint32 pk)
{
    if(passkey != pk) {
        passkey = pk;
        emit passkeyChanged();
    }
}

bool BluetoothAgent::windowVisible() const
{
    return m_visible;
}

void BluetoothAgent::setWindowVisible(bool visible)
{
    if (visible == m_visible)
        return;

    m_visible = visible;
    if (visible) {
        QDBusReply<QString> lockMode = m_mceDbus->call("get_tklock_mode");
        m_relock = !lockMode.isValid() || lockMode.value() != "unlocked";
        QDBusReply<QDBusVariant> blankMode = m_mceDbus->call("get_config", QDBusObjectPath("/system/osso/dsm/display/inhibit_blank_mode").path());
        m_inhibitBlankMode = blankMode.isValid() ? blankMode.value().variant().toInt() : 0;

        // Keep the screen on and unlocked for the duration of the pairing
        m_mceDbus->asyncCall("set_config", QDBusObjectPath("/system/osso/dsm/display/inhibit_blank_mode").path(), QVariant::fromValue(QDBusVariant(3)));
        m_mceDbus->asyncCall("req_tklock_mode_change", "unlocked");
        m_mceDbus->asyncCall("set_config", QDBusObjectPath("/system/osso/dsm/locks/tklock_blank_disable").path(), QVariant::fromValue(QDBusVariant(1)));
    } else {
        m_mceDbus->asyncCall("set_config", QDBusObjectPath("/system/osso/dsm/display/inhibit_blank_mode").path(), QVariant::fromValue(QDBusVariant(m_inhibitBlankMode)));
        if (m_relock)
            m_mceDbus->asyncCall("req_tklock_mode_change", "locked");
        m_mceDbus->asyncCall("set_config", QDBusObjectPath("/system/osso/dsm/locks/tklock_blank_disable").path(), QVariant::fromValue(QDBusVariant(0)));
    }
    emit windowVisibleChanged();
}

void BluetoothAgent::userAccepts()
{
    if (m_pendingReply) {
        QDBusMessage reply = m_latestMessage.createReply();
        if (state == ReqPinCode)
            reply << pinCode;
        else if (state == ReqPasskey)
            reply << passkey;
        if (state == ReqPinCode || state == ReqPasskey || state == ReqConfirmation)
            setTrusted(device);
        QDBusConnection::systemBus().send(reply);
        m_pendingReply = false;
    }
    close();
}

void BluetoothAgent::userCancels()
{
    if (m_pendingReply) {
        QDBusConnection::systemBus().send(m_latestMessage.createErrorReply("org.bluez.Error.Rejected", "Rejected"));
        m_pendingReply = false;
    } else if (state == DispPinCode || state == DispPasskey) {
        QDBusInterface remote("org.bluez", device.path(), "org.bluez.Device1", QDBusConnection::systemBus());
        remote.asyncCall("CancelPairing");
    }
    close();
}

/* Exposed slots */
QString BluetoothAgent::RequestPinCode(QDBusObjectPath object, const QDBusMessage &message)
{
    defer(ReqPinCode, object, message);
    return "";
}

quint32 BluetoothAgent::RequestPasskey(QDBusObjectPath object, const QDBusMessage &message)
{
    defer(ReqPasskey, object, message);
    return 0;
}

void BluetoothAgent::DisplayPinCode(QDBusObjectPath object, QString pc)
{
    setPinCode(pc);
    show(DispPinCode, object);
}

void BluetoothAgent::DisplayPasskey(QDBusObjectPath object, quint32 pk, quint16)
{
    setPasskey(pk);
    show(DispPasskey, object);
}

void BluetoothAgent::RequestConfirmation(QDBusObjectPath object, quint32 pk, const QDBusMessage &message)
{
    setPasskey(pk);
    defer(ReqConfirmation, object, message);
}

void BluetoothAgent::RequestAuthorization(QDBusObjectPath object, const QDBusMessage &message)
{
    defer(ReqAuthorization, object, message);
}

void BluetoothAgent::AuthorizeService(QDBusObjectPath object, QString uuid, const QDBusMessage &message)
{
    setPinCode(uuid);
    defer(AuthService, object, message);
}

void BluetoothAgent::Cancel()
{
    m_pendingReply = false;
    close();
}

void BluetoothAgent::Release()
{
    m_pendingReply = false;
    close();
}
