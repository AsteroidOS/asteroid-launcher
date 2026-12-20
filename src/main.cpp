/*
 * Copyright (C) 2015 Florent Revest <revestflo@gmail.com>
 *               2014 Aleksi Suomalainen <suomalainen.aleksi@gmail.com>
 *               2012 Timur Kristóf <venemo@fedoraproject.org>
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

#include <QFont>
#include <QScreen>
#include <QQmlEngine>
#include <QQmlContext>
#include <QTranslator>
#include <QProcess>

#include <lipstickqmltypes.h>
#include <homeapplication.h>
#include <localemanager.h>

#include "applauncherbackground.h"
#include "firstrun.h"
#include "gesturefilterarea.h"
#include "notificationsnoozer.h"
#include "applauncher.h"
#include "watchfacereloader.h"
#include "watchfacepreviewrenderer.h"
#include "aodfacegenerator.h"

int main(int argc, char **argv)
{
    // Registers the org.nemomobile.lipstick QML types, previously provided
    // by lipstick's QML extension plugin.
    registerLipstickTypes();
    HomeApplication app(argc, argv);

    FirstRun *firstRun = new FirstRun();

    QGuiApplication::setFont(QFont("Noto Sans"));
    Qt::ScreenOrientation nativeOrientation = app.primaryScreen()->nativeOrientation();
    QByteArray v = qgetenv("LAUNCHER_NATIVEORIENTATION");
    if (!v.isEmpty()) {
        switch (v.toInt()) {
        case 1:
            nativeOrientation = Qt::PortraitOrientation;
            break;
        case 2:
            nativeOrientation = Qt::LandscapeOrientation;
            break;
        case 4:
            nativeOrientation = Qt::InvertedPortraitOrientation;
            break;
        case 8:
            nativeOrientation = Qt::InvertedLandscapeOrientation;
            break;
        default:
            nativeOrientation = app.primaryScreen()->nativeOrientation();
        }
    }
    if (nativeOrientation == Qt::PrimaryOrientation)
        nativeOrientation = app.primaryScreen()->primaryOrientation();
    app.engine()->rootContext()->setContextProperty("nativeOrientation", nativeOrientation);
    app.engine()->rootContext()->setContextProperty("firstRun", firstRun);

    // Drops the QML component cache when a watchface is installed at runtime so
    // it shows on the homescreen live, without a launcher restart.
    WatchfaceReloader *watchfaceReloader = new WatchfaceReloader(app.engine());
    app.engine()->rootContext()->setContextProperty("watchfaceReloader", watchfaceReloader);

    // Offscreen watchface preview renderer (see the class doc). QML requests
    // a preview of the active face on activation.
    WatchfacePreviewRenderer *watchfacePreviewRenderer = new WatchfacePreviewRenderer(&app);
    app.engine()->rootContext()->setContextProperty("watchfacePreviewRenderer", watchfacePreviewRenderer);

    // Builds the face a display coprocessor draws in the low-power AOD from
    // the selected watchface.
    AodFaceGenerator *aodFaceGenerator = new AodFaceGenerator(&app);
    app.engine()->rootContext()->setContextProperty("aodFaceGenerator", aodFaceGenerator);

    qmlRegisterType<AppLauncherBackground>("org.asteroid.launcher", 1, 0, "AppLauncherBackground");
    qmlRegisterType<GestureFilterArea>("org.asteroid.launcher", 1, 0, "GestureFilterArea");
    qmlRegisterType<NotificationSnoozer>("org.asteroid.launcher", 1, 0, "NotificationSnoozer");
    qmlRegisterType<AppLauncher>("org.asteroid.launcher", 1, 0, "AppLauncher");

    // Give these to the environment inside the launcher's wayland compositor
    // Fixes a bug where some applications wouldn't launch, eg. terminal or browser
    setenv("EGL_PLATFORM", "wayland", 1);
    setenv("QT_QPA_PLATFORM", "wayland", 1);
    setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", 1);

    // Load the compositor scene last: it instantiates the home screen (and the
    // overlays), which rely on the context properties and types set up above.
    app.setCompositorPath("qrc:/Launcher/compositor.qml");
    return app.exec();
}
