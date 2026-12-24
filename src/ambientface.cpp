/*
 * SPDX-FileCopyrightText: 2026 Vicy-DE <maier_victor@web.de>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ambientface.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QtMath>
#include <rhi/qrhi.h>
#include <array>

namespace {
// The picture is finished when nothing has changed for this time
constexpr int QuietMs = 120;
constexpr int QuietAfterLoadMs = 400;
constexpr int LoadTimeoutMs = 8000;
// A watchface that never comes to rest: take what is there
constexpr int MaxFrames = 14;

// Brightness of the brightest parts, less if the picture gives more light than
// this part of a white screen, and too dark to read below the minimum
constexpr qreal MaxLevel = 0.45;
constexpr qreal MinLevel = 0.15;
constexpr qreal MaxLight = 0.012;
constexpr qreal Gamma = 2.2;
} // namespace

AmbientFace::AmbientFace(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &AmbientFace::next);
}

AmbientFace::~AmbientFace()
{
    delete m_scene;
}

void AmbientFace::setSource(const QUrl &source)
{
    if (m_source == source)
        return;
    m_source = source;
    reload();
    emit sourceChanged();
}

void AmbientFace::setUse12H(bool use12H)
{
    if (m_use12H == use12H)
        return;
    m_use12H = use12H;
    m_drawnTime = QDateTime();
    if (m_scene)
        m_scene->setProperty("hours12", use12H);
    emit use12HChanged();
}

void AmbientFace::reload()
{
    m_timer.stop();
    m_drawnTime = QDateTime();
    unload();
}

void AmbientFace::render(const QDateTime &time)
{
    const QDateTime before = m_time;
    QDateTime minute = time;
    minute.setTime(QTime(time.time().hour(), time.time().minute()));
    if (m_timer.isActive() && minute == m_time)
        return;
    m_timer.stop();
    m_time = minute;
    if (m_drawnTime == m_time) {
        emit rendered();
        return;
    }
    m_frames = 0;
    if (m_scene) {
        // Some watchfaces draw the hour hand only when the minute changes
        if (before.time().minute() == m_time.time().minute())
            m_scene->setProperty("time", m_time.addSecs(-60));
        m_scene->setProperty("time", m_time);
    } else {
        m_loading.start();
    }
    m_timer.start(0);
}

bool AmbientFace::setUpTarget()
{
    if (m_target)
        return true;
    const QSize size = window()->screen()->size();
    m_control = std::make_unique<QQuickRenderControl>();
    m_offscreen = std::make_unique<QQuickWindow>(m_control.get());
    m_offscreen->setColor(Qt::black);
    m_offscreen->setGeometry(QRect(QPoint(0, 0), size));
    m_offscreen->contentItem()->setSize(size);
    const auto changed = [this]() { m_changed = true; };
    connect(m_control.get(), &QQuickRenderControl::sceneChanged, this, changed);
    connect(m_control.get(), &QQuickRenderControl::renderRequested, this, changed);
    if (!m_control->initialize())
        return false;

    QRhi *rhi = m_control->rhi();
    m_texture.reset(rhi->newTexture(QRhiTexture::RGBA8, size, 1,
                                    QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
    m_depthStencil.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 1));
    if (!m_texture->create() || !m_depthStencil->create())
        return false;
    QRhiTextureRenderTargetDescription description(QRhiColorAttachment(m_texture.get()));
    description.setDepthStencilBuffer(m_depthStencil.get());
    std::unique_ptr<QRhiTextureRenderTarget> target(rhi->newTextureRenderTarget(description));
    m_pass.reset(target->newCompatibleRenderPassDescriptor());
    target->setRenderPassDescriptor(m_pass.get());
    if (!target->create())
        return false;
    m_target = std::move(target);
    m_offscreen->setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(m_target.get()));
    return true;
}

bool AmbientFace::load()
{
    if (!setUpTarget()) {
        qWarning() << "AmbientFace: cannot draw offscreen";
        return false;
    }
    m_component = std::make_unique<QQmlComponent>(qmlEngine(this),
                                                  QUrl(QStringLiteral("qrc:/Launcher/compositor/AmbientFaceScene.qml")));
    m_scene = qobject_cast<QQuickItem *>(m_component->createWithInitialProperties({
        {QStringLiteral("width"), m_offscreen->width()},
        {QStringLiteral("height"), m_offscreen->height()},
        {QStringLiteral("time"), m_time},
        {QStringLiteral("hours12"), m_use12H},
        {QStringLiteral("source"), m_source},
    }));
    if (!m_scene) {
        qWarning() << m_component->errors();
        return false;
    }
    m_scene->setParentItem(m_offscreen->contentItem());
    m_entered = false;
    return true;
}

void AmbientFace::unload()
{
    if (m_scene) {
        m_scene->setParentItem(nullptr);
        m_scene->deleteLater();
        m_scene = nullptr;
    }
    m_component.reset();
}

void AmbientFace::next()
{
    if (!m_scene && !load()) {
        finish(QImage());
        return;
    }
    const bool fresh = !m_entered;
    if (fresh) {
        const int status = m_scene->property("status").toInt(); // Loader.Status
        if (status == 2 && !m_loading.hasExpired(LoadTimeoutMs)) {
            m_timer.start(QuietMs);
            return;
        }
        if (status != 1) {
            qWarning() << "AmbientFace: cannot load" << m_source;
            // One that is only slow goes on loading for the next minute
            if (status != 2)
                m_drawnTime = m_time;
            finish(QImage());
            return;
        }
        m_entered = true;
        QMetaObject::invokeMethod(m_scene, "enter");
    }
    if (m_frames == 0) {
        QMetaObject::invokeMethod(m_scene, "tick");
        m_changed = true;
    }
    if (!m_changed || m_frames == MaxFrames) {
        finish(m_last);
        return;
    }
    ++m_frames;
    m_last = draw();
    m_timer.start(fresh ? QuietAfterLoadMs : QuietMs);
}

QImage AmbientFace::draw()
{
    QRhi *rhi = m_control->rhi();
    m_changed = false;
    m_control->polishItems();
    m_control->beginFrame();
    m_control->sync();
    m_control->render();
    QRhiReadbackResult result;
    QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
    batch->readBackTexture(m_texture.get(), &result);
    m_control->commandBuffer()->resourceUpdate(batch);
    m_control->endFrame();
    if (result.data.isEmpty())
        return QImage();
    const QImage image(reinterpret_cast<const uchar *>(result.data.constData()), result.pixelSize.width(),
                       result.pixelSize.height(), QImage::Format_RGBX8888);
    return rhi->isYUpInFramebuffer() ? image.flipped(Qt::Vertical) : image.copy();
}

void AmbientFace::measure()
{
    m_level = 0;
    m_margin = 0;

    std::array<qreal, 256> linear;
    for (int i = 0; i < 256; ++i)
        linear[i] = qPow(i / 255.0, Gamma);

    const qreal centreX = (m_image.width() - 1) / 2.0, centreY = (m_image.height() - 1) / 2.0;
    const qreal edge = qMin(m_image.width(), m_image.height()) / 2.0;
    std::array<int, 256> brightness{};
    qreal light = 0, radius = 0;
    int total = 0;
    for (int y = 0; y < m_image.height(); ++y) {
        const uchar *pixel = m_image.constScanLine(y);
        for (int x = 0; x < m_image.width(); ++x, pixel += 4) {
            const qreal distance = std::hypot(x - centreX, y - centreY);
            if (m_round && distance > edge)
                continue;
            ++total;
            const int value = std::max({pixel[0], pixel[1], pixel[2]});
            ++brightness[value];
            if (value > 16)
                radius = qMax(radius, distance);
            light += (linear[pixel[0]] + linear[pixel[1]] + linear[pixel[2]]) / 3;
        }
    }

    // Single bright pixels do not count, and nothing else means an empty picture
    int count = 0, peak = 255;
    while (peak > 16 && (count += brightness[peak]) < total / 2000)
        --peak;
    if (peak <= 16)
        return;

    const qreal level = qMin(qMin(1.0, MaxLevel * 255 / peak), qPow(MaxLight * total / light, 1 / Gamma));
    if (level * peak / 255 < MinLevel)
        return;
    m_level = level;
    m_margin = qMax(0.0, edge - radius);
}

void AmbientFace::finish(const QImage &image)
{
    m_level = 0;
    if (!image.isNull()) {
        m_image = image;
        m_newImage = true;
        m_drawnTime = m_time;
        measure();
        update();
        // Its animations would go on until the next minute
        if (m_changed)
            unload();
    }
    m_last = QImage();
    emit pictureChanged();
    emit rendered();
}

QSGNode *AmbientFace::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(old);
    if (m_image.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Nearest);
        m_newImage = true;
    }
    if (m_newImage) {
        node->setTexture(window()->createTextureFromImage(m_image, QQuickWindow::TextureIsOpaque));
        m_newImage = false;
    }
    node->setRect(boundingRect());
    return node;
}
