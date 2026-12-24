/*
 * SPDX-FileCopyrightText: 2026 Vicy-DE <maier_victor@web.de>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AMBIENTFACE_H
#define AMBIENTFACE_H

#include <QDateTime>
#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QUrl>
#include <memory>

class QQmlComponent;
class QQuickRenderControl;
class QQuickWindow;
class QRhiRenderBuffer;
class QRhiRenderPassDescriptor;
class QRhiTexture;
class QRhiTextureRenderTarget;

// Shows a still picture of a watchface in ambient mode. A second instance of the
// watchface is drawn offscreen until nothing in it changes any more, so that no
// half-finished frame stays on the screen for a whole minute.
class AmbientFace : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(bool use12H MEMBER m_use12H WRITE setUse12H NOTIFY use12HChanged)
    Q_PROPERTY(bool round MEMBER m_round NOTIFY roundChanged)
    Q_PROPERTY(QDateTime time READ time NOTIFY pictureChanged)
    // Opacity that makes the picture dark enough, 0 if it cannot be used
    Q_PROPERTY(qreal level READ level NOTIFY pictureChanged)
    // How far the picture can move inside the screen
    Q_PROPERTY(qreal margin READ margin NOTIFY pictureChanged)

public:
    explicit AmbientFace(QQuickItem *parent = nullptr);
    ~AmbientFace() override;

    QUrl source() const { return m_source; }
    void setSource(const QUrl &source);
    void setUse12H(bool use12H);
    QDateTime time() const { return m_time; }
    qreal level() const { return m_level; }
    qreal margin() const { return m_margin; }

    // Ends with rendered()
    Q_INVOKABLE void render(const QDateTime &time);
    Q_INVOKABLE void reload();

signals:
    void sourceChanged();
    void use12HChanged();
    void roundChanged();
    void pictureChanged();
    // After pictureChanged(), so that all bindings have the new values
    void rendered();

protected:
    QSGNode *updatePaintNode(QSGNode *node, UpdatePaintNodeData *data) override;

private:
    bool setUpTarget();
    bool load();
    void unload();
    void next();
    QImage draw();
    void measure();
    void finish(const QImage &image);

    QUrl m_source;
    bool m_use12H = false;
    bool m_round = false;

    QDateTime m_time;
    QDateTime m_drawnTime;
    QImage m_image;
    bool m_newImage = false;
    qreal m_level = 0;
    qreal m_margin = 0;

    QTimer m_timer;
    QElapsedTimer m_loading;
    bool m_entered = false;
    bool m_changed = false;
    int m_frames = 0;
    QImage m_last;

    std::unique_ptr<QQuickRenderControl> m_control;
    std::unique_ptr<QQuickWindow> m_offscreen;
    std::unique_ptr<QRhiTexture> m_texture;
    std::unique_ptr<QRhiRenderBuffer> m_depthStencil;
    std::unique_ptr<QRhiTextureRenderTarget> m_target;
    std::unique_ptr<QRhiRenderPassDescriptor> m_pass;
    std::unique_ptr<QQmlComponent> m_component;
    QPointer<QQuickItem> m_scene;
};

#endif // AMBIENTFACE_H
