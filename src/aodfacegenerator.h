/*
 * SPDX-FileCopyrightText: 2026 Vicy-DE <maier_victor@web.de>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AODFACEGENERATOR_H
#define AODFACEGENERATOR_H

#include <QDate>
#include <QImage>
#include <QList>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QQueue>
#include <QRectF>
#include <QUrl>

#include <functional>
#include <memory>

class QQmlComponent;
class QQmlEngine;
class QQuickItem;
class QQuickRenderControl;
class QQuickWindow;
class QRhiRenderBuffer;
class QRhiRenderPassDescriptor;
class QRhiTexture;
class QRhiTextureRenderTarget;
class QTimer;

// Builds the face a display coprocessor draws during the low-power always-on
// display from the selected watchface: the face rendered in ambient mode
// without its time, and the digits in the face's own font and colour. The
// coprocessor only pastes two-digit numbers onto a still background, so faces
// whose time is not drawn as plain text get the default digits in the face's
// colour instead.
class AodFaceGenerator : public QObject
{
    Q_OBJECT

public:
    explicit AodFaceGenerator(QObject *parent = nullptr);
    ~AodFaceGenerator() override;

    // Cheap when nothing changed. The background shows the face's date, so
    // this also rebuilds it on the first call of a new day.
    Q_INVOKABLE void generate(const QUrl &faceUrl, bool use12H);

private:
    struct TimeText {
        QPointer<QQuickItem> item;
        bool hours = false;
        bool minutes = false;
        QRectF rectA;
        QRectF rectB;
        QString separator;
    };
    struct GlyphSet {
        QList<QImage> glyphs;
        QImage colon;
    };

    void start();
    void tick();
    void finish(bool ok);
    void abort(const char *reason);
    bool ensureRhi();
    bool ensureTarget(const QSize &size);
    QImage renderFrame(bool readBack);
    void teardownFace();
    void teardownGpu();

    void findTimeTexts();
    void setFakeTime(int hour, int minute);
    void showOnly(QQuickItem *keep);
    void restoreVisibility();
    void queueGlyphs(int index);
    bool writeMatchedFace();
    bool writeFallbackFace();
    void sendFace(const QVariantMap &description);
    QString cacheKey() const;

    QQueue<std::function<bool()>> m_steps;
    QTimer *m_tick = nullptr;
    QTimer *m_debounce = nullptr;

    QUrl m_faceUrl;
    bool m_use12H = false;
    QDate m_generatedFor;
    QString m_lastKey;
    QString m_failedKey;
    bool m_sent = false;
    int m_waitTicks = 0;
    int m_hourA = 10;
    int m_hourB = 18;

    std::unique_ptr<QQmlEngine> m_engine;
    std::unique_ptr<QQuickRenderControl> m_rc;
    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<QRhiTexture> m_texture;
    std::unique_ptr<QRhiRenderBuffer> m_ds;
    std::unique_ptr<QRhiTextureRenderTarget> m_rt;
    std::unique_ptr<QRhiRenderPassDescriptor> m_rpDesc;
    std::unique_ptr<QQmlComponent> m_component;
    QSize m_targetSize;
    QQuickItem *m_root = nullptr;

    QList<TimeText> m_texts;
    QList<QPair<QPointer<QQuickItem>, bool>> m_hidden;
    QImage m_background;
    QImage m_backgroundB;
    QImage m_ambient;
    QList<GlyphSet> m_glyphSets;
};

#endif // AODFACEGENERATOR_H
