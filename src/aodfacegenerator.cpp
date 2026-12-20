/*
 * SPDX-FileCopyrightText: 2026 Vicy-DE <maier_victor@web.de>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "aodfacegenerator.h"

#include <QColor>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QLoggingCategory>
#include <QPainter>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <rhi/qrhi.h>

Q_LOGGING_CATEGORY(lcAodFace, "asteroid.launcher.aodface")

namespace {

const char Service[] = "org.asteroid.Coprocessor";
const char Path[] = "/Display";
const char Interface[] = "org.asteroid.Coprocessor.Display";
const char DefaultFaceDir[] = "/usr/share/asteroid-seconddisplay/hoki";

constexpr int TickMs = 100;
constexpr int DebounceMs = 3000;
constexpr int WarmupTicks = 8;
constexpr int MaxLoadTicks = 60;
constexpr int SettleTicks = 3;
constexpr int MinuteA = 58;
constexpr int MinuteB = 4;
constexpr int Pad = 3;
// The daemon's own layout for its default face.
constexpr int DesignSize = 416;
constexpr int DigitsTop = 148;
constexpr int Gap = 10;

QString outputDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/asteroid-launcher/aod-face");
}

QString plainText(QString text)
{
    static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
    text.remove(tags);
    return text.simplified();
}

QRectF sceneRect(QQuickItem *item)
{
    return item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
}

QRect alphaBox(const QImage &img)
{
    int left = img.width(), right = -1, top = img.height(), bottom = -1;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (qAlpha(line[x]) > 24) {
                left = qMin(left, x);
                right = qMax(right, x);
                top = qMin(top, y);
                bottom = qMax(bottom, y);
            }
        }
    }
    if (right < 0)
        return QRect();
    return QRect(QPoint(left, top), QPoint(right, bottom));
}

QImage onBlack(const QImage &img)
{
    QImage out(img.size(), QImage::Format_ARGB32);
    out.fill(Qt::black);
    QPainter painter(&out);
    painter.drawImage(0, 0, img);
    return out;
}

// Whether two renders of the face differ beyond antialiasing noise.
bool differs(const QImage &a, const QImage &b)
{
    if (a.size() != b.size())
        return true;
    qint64 changed = 0;
    for (int y = 0; y < a.height(); ++y) {
        const QRgb *la = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        const QRgb *lb = reinterpret_cast<const QRgb *>(b.constScanLine(y));
        for (int x = 0; x < a.width(); ++x) {
            const int d = qMax(qMax(qAbs(qRed(la[x]) - qRed(lb[x])), qAbs(qGreen(la[x]) - qGreen(lb[x]))),
                               qAbs(qBlue(la[x]) - qBlue(lb[x])));
            if (d > 64)
                ++changed;
        }
    }
    return changed > qint64(a.width()) * a.height() / 2000;
}

bool colourful(const QImage &img)
{
    qint64 count = 0;
    for (int y = 0; y < img.height(); y += 2) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); x += 2) {
            const QColor c = QColor::fromRgba(line[x]);
            if (c.alpha() > 128 && c.hsvSaturation() > 60 && c.value() > 60)
                ++count;
        }
    }
    return count > 20;
}

// The most common saturated colour of a render, or white for grey faces.
QColor accentColour(const QImage &img)
{
    QList<int> bins(36, 0);
    QList<qint64> sat(36, 0), val(36, 0);
    int total = 0;
    for (int y = 0; y < img.height(); y += 2) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); x += 2) {
            const QColor c = QColor::fromRgba(line[x]);
            if (c.alpha() < 128 || c.value() < 96 || c.hsvSaturation() < 80)
                continue;
            const int bin = qBound(0, c.hsvHue() / 10, 35);
            ++bins[bin];
            sat[bin] += c.hsvSaturation();
            val[bin] += c.value();
            ++total;
        }
    }
    if (total < 200)
        return Qt::white;
    int best = 0;
    for (int i = 1; i < bins.size(); ++i)
        if (bins[i] > bins[best])
            best = i;
    return QColor::fromHsv(best * 10 + 5, int(sat[best] / bins[best]), int(val[best] / bins[best]));
}

QImage tinted(const QImage &source, const QColor &colour)
{
    QImage img = source.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < img.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const int level = qGray(line[x]);
            line[x] = qRgba(colour.red() * level / 255, colour.green() * level / 255, colour.blue() * level / 255,
                            qAlpha(line[x]));
        }
    }
    return img;
}

bool savePng(const QImage &img, const QString &path)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && img.save(&file, "png") && file.commit();
}

// Lays out ten glyphs in equal cells of a vertical strip, each centred.
QImage glyphStrip(const QList<QImage> &glyphs, int *cellWidth, int *cellHeight)
{
    int width = 0;
    int height = 0;
    QList<QRect> boxes;
    for (const QImage &glyph : glyphs) {
        const QRect box = alphaBox(glyph);
        boxes.append(box);
        width = qMax(width, box.width());
        height = qMax(height, glyph.height());
    }
    width += 2;
    QImage strip(width, height * glyphs.size(), QImage::Format_ARGB32);
    strip.fill(Qt::transparent);
    QPainter painter(&strip);
    for (int i = 0; i < glyphs.size(); ++i) {
        const QRect &box = boxes.at(i);
        if (box.isNull())
            continue;
        painter.drawImage(QPoint((width - box.width()) / 2, i * height), glyphs.at(i),
                          QRect(box.left(), 0, box.width(), glyphs.at(i).height()));
    }
    *cellWidth = width;
    *cellHeight = height;
    return strip;
}

// Where a two-digit number of the given cell width goes so that it sits
// where the face draws it: text that keeps its left edge between two times
// is left aligned, and so on.
qreal numberX(const QRectF &rectA, const QRectF &rectB, int cellWidth)
{
    if (qAbs(rectA.left() - rectB.left()) < 1 && qAbs(rectA.right() - rectB.right()) >= 1)
        return rectA.left();
    if (qAbs(rectA.right() - rectB.right()) < 1 && qAbs(rectA.left() - rectB.left()) >= 1)
        return rectA.right() - 2 * cellWidth;
    return rectA.center().x() - cellWidth;
}

} // namespace

AodFaceGenerator::AodFaceGenerator(QObject *parent)
    : QObject(parent)
{
    m_tick = new QTimer(this);
    m_tick->setInterval(TickMs);
    connect(m_tick, &QTimer::timeout, this, &AodFaceGenerator::tick);

    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(DebounceMs);
    connect(m_debounce, &QTimer::timeout, this, &AodFaceGenerator::start);
}

AodFaceGenerator::~AodFaceGenerator()
{
    m_tick->stop();
    if (m_root) {
        m_root->setParentItem(nullptr);
        delete m_root;
        m_root = nullptr;
    }
    m_component.reset();
    teardownGpu();
}

void AodFaceGenerator::generate(const QUrl &faceUrl, bool use12H)
{
    if (!faceUrl.isValid())
        return;
    m_faceUrl = faceUrl;
    m_use12H = use12H;
    m_debounce->start();
}

QString AodFaceGenerator::cacheKey() const
{
    const QFileInfo face(m_faceUrl.toLocalFile());
    const QSize screen = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->size() : QSize();
    return QStringList{m_faceUrl.toString(), face.lastModified().toString(Qt::ISODate),
                       m_use12H ? QStringLiteral("12h") : QStringLiteral("24h"),
                       QDate::currentDate().toString(Qt::ISODate), QLocale().name(),
                       QString::number(screen.width()) + QLatin1Char('x') + QString::number(screen.height())}
        .join(QLatin1Char('|'));
}

void AodFaceGenerator::start()
{
    if (m_root) {
        m_debounce->start();
        return;
    }
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus || !bus->isServiceRegistered(QString::fromLatin1(Service)))
        return;

    const QString key = cacheKey();
    if (m_lastKey.isEmpty()) {
        QFile stored(outputDir() + QStringLiteral("/key"));
        if (stored.open(QIODevice::ReadOnly))
            m_lastKey = QString::fromUtf8(stored.readAll());
    }
    if (key == m_lastKey) {
        m_generatedFor = QDate::currentDate();
        // The daemon forgets the face when it restarts, so hand the stored
        // one over again once after the launcher starts.
        if (!m_sent) {
            m_sent = true;
            QFile stored(outputDir() + QStringLiteral("/face.json"));
            if (stored.open(QIODevice::ReadOnly)) {
                const QVariantMap description = QJsonDocument::fromJson(stored.readAll()).object().toVariantMap();
                if (!description.isEmpty())
                    sendFace(description);
            }
        }
        return;
    }
    if (key == m_failedKey)
        return;

    if (!ensureRhi())
        return;
    const QSize screen = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->size() : QSize(416, 416);
    if (!ensureTarget(screen))
        return;

    // The hours must not read like the day of the month, or the date could
    // be taken for them. Both times are in the morning so that an AM/PM
    // indicator stays the same.
    const int day = QDate::currentDate().day();
    m_hourA = day == 10 ? 11 : 10;
    m_hourB = day == 8 ? 9 : 8;

    m_engine->clearComponentCache();
    const QString wrapper = QStringLiteral(
        "import QtQuick\n"
        "import org.asteroid.utils\n"
        "Item {\n"
        "  id: root\n"
        "  property date fakeTime\n"
        "  property bool nightstand: false\n"
        "  property bool displayAmbient: true\n"
        "  property QtObject compositor: QtObject {\n"
        "    property bool displayAmbient: true\n"
        "    signal displayAmbientEntered()\n"
        "    signal displayAmbientLeft()\n"
        "  }\n"
        "  property QtObject use12H: QtObject { property bool value: %2 }\n"
        "  property QtObject batteryChargePercentage: QtObject { property int percent: 100 }\n"
        "  property QtObject localeManager: QtObject { property string changesObserver: \"\" }\n"
        "  property QtObject wallClock: QtObject { property date time: root.fakeTime; property bool enabled: true }\n"
        "  property alias faceStatus: _ld.status\n"
        "  property alias face: _ld.item\n"
        "  Loader { id: _ld; anchors.fill: parent; asynchronous: true; source: \"%1\" }\n"
        "}\n").arg(m_faceUrl.toString(), m_use12H ? QStringLiteral("true") : QStringLiteral("false"));
    m_component = std::make_unique<QQmlComponent>(m_engine.get());
    m_component->setData(wrapper.toUtf8(), QUrl(QStringLiteral("qrc:/aod-face-wrapper.qml")));
    if (m_component->isError()) {
        qCWarning(lcAodFace) << m_component->errors();
        m_component.reset();
        return;
    }
    QObject *object = m_component->create();
    m_root = qobject_cast<QQuickItem *>(object);
    if (!m_root) {
        delete object;
        m_component.reset();
        return;
    }
    setFakeTime(m_hourA, MinuteA);
    m_root->setParentItem(m_window->contentItem());
    m_root->setSize(QSizeF(screen));
    m_window->contentItem()->setSize(QSizeF(screen));
    m_window->setGeometry(0, 0, screen.width(), screen.height());

    m_texts.clear();
    m_hidden.clear();
    m_glyphSets.clear();
    m_background = QImage();
    m_backgroundB = QImage();
    m_ambient = QImage();
    m_waitTicks = 0;
    m_steps.clear();

    m_steps.enqueue([this]() {
        ++m_waitTicks;
        const bool ready = m_root->property("faceStatus").toInt() == 1; // Loader.Ready
        renderFrame(false);
        if (ready && m_waitTicks >= WarmupTicks) {
            if (auto compositor = m_root->property("compositor").value<QObject *>())
                QMetaObject::invokeMethod(compositor, "displayAmbientEntered");
            return true;
        }
        if (m_waitTicks > MaxLoadTicks) {
            abort("the face did not load");
            return false;
        }
        return false;
    });
    for (int i = 0; i < SettleTicks; ++i)
        m_steps.enqueue([this]() { renderFrame(false); return true; });
    m_steps.enqueue([this]() {
        m_ambient = renderFrame(true);
        findTimeTexts();
        if (m_texts.isEmpty()) {
            qCInfo(lcAodFace) << m_faceUrl.fileName() << "shows no plain text time, using the default digits";
            m_steps.enqueue([this]() { finish(writeFallbackFace()); return true; });
            return true;
        }
        setFakeTime(m_hourB, MinuteB);
        return true;
    });
    m_steps.enqueue([this]() {
        renderFrame(false);
        for (TimeText &text : m_texts)
            text.rectB = text.item ? sceneRect(text.item) : QRectF();
        for (const TimeText &text : std::as_const(m_texts)) {
            if (text.item && text.item->isVisible()) {
                text.item->setVisible(false);
                m_hidden.append({text.item, true});
            }
        }
        return true;
    });
    for (int i = 0; i < SettleTicks; ++i)
        m_steps.enqueue([this]() { renderFrame(false); return true; });
    m_steps.enqueue([this]() {
        m_backgroundB = renderFrame(true);
        setFakeTime(m_hourA, MinuteA);
        return true;
    });
    for (int i = 0; i < SettleTicks; ++i)
        m_steps.enqueue([this]() { renderFrame(false); return true; });
    m_steps.enqueue([this]() {
        m_background = renderFrame(true);
        if (m_background.isNull() || differs(m_background, m_backgroundB)) {
            qCInfo(lcAodFace) << m_faceUrl.fileName() << "also shows the time otherwise, using the default digits";
            m_steps.enqueue([this]() { finish(writeFallbackFace()); return true; });
            return true;
        }
        restoreVisibility();
        queueGlyphs(0);
        return true;
    });

    qCDebug(lcAodFace) << "building the AOD face for" << m_faceUrl.fileName();
    m_tick->start();
}

void AodFaceGenerator::tick()
{
    if (m_steps.isEmpty()) {
        m_tick->stop();
        return;
    }
    auto step = m_steps.head();
    const bool done = step();
    if (!m_root) {
        // Aborted or finished: the queue was dropped.
        m_steps.clear();
        m_tick->stop();
        return;
    }
    if (done && !m_steps.isEmpty())
        m_steps.dequeue();
}

void AodFaceGenerator::findTimeTexts()
{
    QQuickItem *face = qobject_cast<QQuickItem *>(m_root->property("face").value<QObject *>());
    if (!face)
        return;
    const QString hours = QStringLiteral("%1").arg(m_hourA, 2, 10, QLatin1Char('0'));
    const QString minutes = QString::number(MinuteA);
    const QRegularExpression both(QStringLiteral("^%1(\\s*[:.h\\x{00B7}]\\s*|\\s+)%2$").arg(hours, minutes));

    QQuickItem *hourItem = nullptr;
    QQuickItem *minuteItem = nullptr;
    QQuickItem *bothItem = nullptr;
    QString separator;
    const auto larger = [](QQuickItem *current, QQuickItem *candidate) {
        return !current || candidate->height() > current->height() ? candidate : current;
    };
    QList<QQuickItem *> pending{face};
    while (!pending.isEmpty()) {
        QQuickItem *item = pending.takeFirst();
        pending.append(item->childItems());
        if (!item->inherits("QQuickText") || !item->isVisible() || item->opacity() <= 0)
            continue;
        const QString text = plainText(item->property("text").toString());
        if (text == hours) {
            hourItem = larger(hourItem, item);
        } else if (text == minutes) {
            minuteItem = larger(minuteItem, item);
        } else {
            const QRegularExpressionMatch match = both.match(text);
            if (match.hasMatch()) {
                bothItem = larger(bothItem, item);
                separator = match.captured(1);
            }
        }
    }

    if (hourItem && minuteItem) {
        m_texts.append({hourItem, true, false, sceneRect(hourItem), QRectF(), QString()});
        m_texts.append({minuteItem, false, true, sceneRect(minuteItem), QRectF(), QString()});
    } else if (bothItem) {
        m_texts.append({bothItem, true, true, sceneRect(bothItem), QRectF(), separator});
    }
}

void AodFaceGenerator::setFakeTime(int hour, int minute)
{
    if (m_root)
        m_root->setProperty("fakeTime", QDateTime(QDate::currentDate(), QTime(hour, minute)));
}

void AodFaceGenerator::showOnly(QQuickItem *keep)
{
    QList<QQuickItem *> ancestors;
    for (QQuickItem *item = keep; item; item = item->parentItem())
        ancestors.append(item);
    // An item with layer.effect is drawn only by its effect, a sibling whose
    // source is the layer, and effects like Glow take an item as source.
    const auto drawsAncestor = [&ancestors](QQuickItem *candidate) {
        QQuickItem *source = qobject_cast<QQuickItem *>(candidate->property("source").value<QObject *>());
        if (!source)
            return false;
        if (ancestors.contains(source))
            return true;
        QQuickItem *layered = qobject_cast<QQuickItem *>(source->property("sourceItem").value<QObject *>());
        return layered && ancestors.contains(layered);
    };
    QList<QQuickItem *> pending{m_root};
    while (!pending.isEmpty()) {
        QQuickItem *item = pending.takeFirst();
        const auto children = item->childItems();
        for (QQuickItem *child : children) {
            if (child == keep || drawsAncestor(child))
                continue;
            if (ancestors.contains(child)) {
                pending.append(child);
            } else if (child->isVisible()) {
                child->setVisible(false);
                m_hidden.append({child, true});
            }
        }
    }
}

void AodFaceGenerator::restoreVisibility()
{
    for (const auto &hidden : std::as_const(m_hidden))
        if (hidden.first)
            hidden.first->setVisible(hidden.second);
    m_hidden.clear();
}

void AodFaceGenerator::queueGlyphs(int index)
{
    if (index >= m_texts.size()) {
        m_steps.enqueue([this]() { finish(writeMatchedFace()); return true; });
        return;
    }
    m_glyphSets.append(GlyphSet());
    QStringList texts;
    for (int digit = 0; digit < 10; ++digit)
        texts.append(QString::number(digit));
    if (m_texts.at(index).hours && m_texts.at(index).minutes)
        texts.append(m_texts.at(index).separator.trimmed().isEmpty() ? QStringLiteral(":")
                                                                     : m_texts.at(index).separator.trimmed());

    m_steps.enqueue([this, index]() {
        restoreVisibility();
        if (QQuickItem *item = m_texts.at(index).item)
            showOnly(item);
        return true;
    });
    for (int i = 0; i < texts.size(); ++i) {
        const QString text = texts.at(i);
        const bool colon = i >= 10;
        m_steps.enqueue([this, index, text, colon]() {
            QQuickItem *item = m_texts.at(index).item;
            if (!item) {
                abort("the time text went away");
                return false;
            }
            item->setProperty("text", text);
            renderFrame(false);
            const QImage frame = renderFrame(true);
            const QRect crop = sceneRect(item).toAlignedRect().adjusted(-Pad, -Pad, Pad, Pad).intersected(frame.rect());
            // Every digit is cut at the same height, so they share a baseline.
            const QRectF first = m_texts.at(index).rectA;
            const QRect rows(crop.left(), qMax(0, int(first.top()) - Pad), crop.width(),
                             int(first.height()) + 2 * Pad);
            const QImage glyph = frame.copy(rows.intersected(frame.rect()));
            if (colon)
                m_glyphSets[index].colon = glyph;
            else
                m_glyphSets[index].glyphs.append(glyph);
            return true;
        });
    }
    m_steps.enqueue([this, index]() {
        restoreVisibility();
        queueGlyphs(index + 1);
        return true;
    });
}

bool AodFaceGenerator::writeMatchedFace()
{
    const QString dir = outputDir();
    QDir().mkpath(dir);
    for (const QString &name : {QStringLiteral("digits.png"), QStringLiteral("minuteDigits.png"), QStringLiteral("colon.png")})
        QFile::remove(dir + QLatin1Char('/') + name);

    QVariantMap description;
    bool colour = colourful(m_background);
    const QImage background = onBlack(m_background);
    if (!savePng(background, dir + QStringLiteral("/background.png")))
        return false;
    description.insert(QStringLiteral("background"), dir + QStringLiteral("/background.png"));

    for (int i = 0; i < m_texts.size(); ++i) {
        const TimeText &text = m_texts.at(i);
        const GlyphSet &set = m_glyphSets.at(i);
        if (set.glyphs.size() != 10)
            return false;
        int cellWidth = 0;
        int cellHeight = 0;
        const QImage strip = glyphStrip(set.glyphs, &cellWidth, &cellHeight);
        colour = colour || colourful(strip);
        const int top = qRound(text.rectA.top()) - Pad;
        if (text.hours && text.minutes) {
            // One text for both: place the parts where the face's own font
            // puts them.
            const QFont font = text.item ? text.item->property("font").value<QFont>() : QFont();
            const QFontMetricsF metrics(font);
            const QString hours = QStringLiteral("%1").arg(m_hourA, 2, 10, QLatin1Char('0'));
            const qreal hoursWidth = metrics.horizontalAdvance(hours);
            const qreal separatorWidth = metrics.horizontalAdvance(text.separator);
            const qreal minutesWidth = metrics.horizontalAdvance(QString::number(MinuteA));
            const qreal total = hoursWidth + separatorWidth + minutesWidth;
            const qreal left = text.rectA.center().x() - total / 2;
            if (!savePng(strip, dir + QStringLiteral("/digits.png")))
                return false;
            description.insert(QStringLiteral("digits"), dir + QStringLiteral("/digits.png"));
            description.insert(QStringLiteral("hoursX"), qRound(left + hoursWidth / 2 - cellWidth));
            description.insert(QStringLiteral("hoursY"), top);
            description.insert(QStringLiteral("minutesX"),
                               qRound(left + hoursWidth + separatorWidth + minutesWidth / 2 - cellWidth));
            description.insert(QStringLiteral("minutesY"), top);
            const QRect box = alphaBox(set.colon);
            if (!box.isNull()) {
                const QImage colon = set.colon.copy(box.left(), 0, box.width(), set.colon.height());
                if (!savePng(colon, dir + QStringLiteral("/colon.png")))
                    return false;
                description.insert(QStringLiteral("colon"), dir + QStringLiteral("/colon.png"));
                description.insert(QStringLiteral("colonX"),
                                   qRound(left + hoursWidth + separatorWidth / 2 - box.width() / 2.0));
                description.insert(QStringLiteral("colonY"), top);
            }
        } else {
            const QString name = text.hours ? QStringLiteral("digits") : QStringLiteral("minuteDigits");
            if (!savePng(strip, dir + QLatin1Char('/') + name + QStringLiteral(".png")))
                return false;
            description.insert(name, dir + QLatin1Char('/') + name + QStringLiteral(".png"));
            const QString prefix = text.hours ? QStringLiteral("hours") : QStringLiteral("minutes");
            description.insert(prefix + QLatin1Char('X'), qRound(numberX(text.rectA, text.rectB, cellWidth)));
            description.insert(prefix + QLatin1Char('Y'), top);
        }
    }
    description.insert(QStringLiteral("color"), colour);
    sendFace(description);
    return true;
}

bool AodFaceGenerator::writeFallbackFace()
{
    const QColor accent = m_ambient.isNull() ? QColor(Qt::white) : accentColour(m_ambient);
    const QString defaults = QString::fromLatin1(DefaultFaceDir);
    const QImage digits(defaults + QStringLiteral("/digits.png"));
    const QImage colon(defaults + QStringLiteral("/colon.png"));
    if (accent == QColor(Qt::white) || digits.isNull() || colon.isNull()) {
        QDBusMessage clear = QDBusMessage::createMethodCall(QString::fromLatin1(Service), QString::fromLatin1(Path),
                                                           QString::fromLatin1(Interface), QStringLiteral("ClearFace"));
        QDBusConnection::sessionBus().asyncCall(clear);
        for (const QString &name : {QStringLiteral("face.json"), QStringLiteral("background.png"), QStringLiteral("digits.png"),
                                    QStringLiteral("minuteDigits.png"), QStringLiteral("colon.png")})
            QFile::remove(outputDir() + QLatin1Char('/') + name);
        return true;
    }

    const QString dir = outputDir();
    QDir().mkpath(dir);
    QFile::remove(dir + QStringLiteral("/minuteDigits.png"));
    const QSize screen = m_targetSize.isValid() ? m_targetSize : QSize(DesignSize, DesignSize);
    QImage background(screen, QImage::Format_ARGB32);
    background.fill(Qt::black);
    if (!savePng(background, dir + QStringLiteral("/background.png"))
        || !savePng(tinted(digits, accent), dir + QStringLiteral("/digits.png"))
        || !savePng(tinted(colon, accent), dir + QStringLiteral("/colon.png")))
        return false;

    const int glyphWidth = digits.width();
    const float scale = float(screen.width()) / DesignSize;
    const int top = int(DigitsTop * scale);
    const int centre = screen.width() / 2;
    const int gap = int(Gap * scale) + colon.width() / 2;
    QVariantMap description{
        {QStringLiteral("background"), dir + QStringLiteral("/background.png")},
        {QStringLiteral("digits"), dir + QStringLiteral("/digits.png")},
        {QStringLiteral("colon"), dir + QStringLiteral("/colon.png")},
        {QStringLiteral("hoursX"), centre - gap - 2 * glyphWidth},
        {QStringLiteral("hoursY"), top},
        {QStringLiteral("minutesX"), centre + gap},
        {QStringLiteral("minutesY"), top},
        {QStringLiteral("colonX"), centre - colon.width() / 2},
        {QStringLiteral("colonY"), top},
        {QStringLiteral("color"), true},
    };
    sendFace(description);
    return true;
}

void AodFaceGenerator::sendFace(const QVariantMap &description)
{
    QSaveFile stored(outputDir() + QStringLiteral("/face.json"));
    if (stored.open(QIODevice::WriteOnly)) {
        stored.write(QJsonDocument(QJsonObject::fromVariantMap(description)).toJson(QJsonDocument::Compact));
        stored.commit();
    }
    QDBusMessage message = QDBusMessage::createMethodCall(QString::fromLatin1(Service), QString::fromLatin1(Path),
                                                         QString::fromLatin1(Interface), QStringLiteral("SetFace"));
    message << description;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    const QString face = m_faceUrl.fileName();
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [face](QDBusPendingCallWatcher *watcher) {
        const QDBusPendingReply<bool> reply = *watcher;
        if (reply.isError() || !reply.value())
            qCWarning(lcAodFace) << "the coprocessor did not take the AOD face for" << face << reply.error().message();
        else
            qCInfo(lcAodFace) << "AOD face set from" << face;
        watcher->deleteLater();
    });
}

void AodFaceGenerator::finish(bool ok)
{
    restoreVisibility();
    teardownFace();
    m_tick->stop();
    if (!ok) {
        qCWarning(lcAodFace) << "could not build the AOD face for" << m_faceUrl.fileName();
        m_failedKey = cacheKey();
        teardownGpu();
        return;
    }
    m_generatedFor = QDate::currentDate();
    m_sent = true;
    m_lastKey = cacheKey();
    QSaveFile key(outputDir() + QStringLiteral("/key"));
    if (key.open(QIODevice::WriteOnly)) {
        key.write(m_lastKey.toUtf8());
        key.commit();
    }
    teardownGpu();
}

void AodFaceGenerator::abort(const char *reason)
{
    qCWarning(lcAodFace) << "giving up on the AOD face for" << m_faceUrl.fileName() << reason;
    m_failedKey = cacheKey();
    restoreVisibility();
    teardownFace();
    teardownGpu();
}

bool AodFaceGenerator::ensureRhi()
{
    if (m_rc)
        return true;
    m_engine = std::make_unique<QQmlEngine>();
    m_rc = std::make_unique<QQuickRenderControl>();
    m_window = std::make_unique<QQuickWindow>(m_rc.get());
    m_window->setColor(Qt::transparent);
    if (!m_rc->initialize()) {
        m_window.reset();
        m_rc.reset();
        m_engine.reset();
        return false;
    }
    return true;
}

bool AodFaceGenerator::ensureTarget(const QSize &size)
{
    if (m_rt && m_targetSize == size)
        return true;
    m_rpDesc.reset();
    m_rt.reset();
    m_ds.reset();
    m_texture.reset();
    QRhi *rhi = m_rc->rhi();
    if (!rhi)
        return false;
    m_texture.reset(rhi->newTexture(QRhiTexture::RGBA8, size, 1,
                                    QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
    if (!m_texture->create())
        return false;
    m_ds.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 1));
    if (!m_ds->create())
        return false;
    QRhiTextureRenderTargetDescription description(QRhiColorAttachment(m_texture.get()));
    description.setDepthStencilBuffer(m_ds.get());
    m_rt.reset(rhi->newTextureRenderTarget(description));
    m_rpDesc.reset(m_rt->newCompatibleRenderPassDescriptor());
    m_rt->setRenderPassDescriptor(m_rpDesc.get());
    if (!m_rt->create())
        return false;
    m_window->setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(m_rt.get()));
    m_targetSize = size;
    return true;
}

QImage AodFaceGenerator::renderFrame(bool readBack)
{
    QRhi *rhi = m_rc ? m_rc->rhi() : nullptr;
    if (!rhi)
        return QImage();
    m_rc->polishItems();
    m_rc->beginFrame();
    m_rc->sync();
    m_rc->render();
    QRhiReadbackResult result;
    if (readBack) {
        QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
        batch->readBackTexture(m_texture.get(), &result);
        m_rc->commandBuffer()->resourceUpdate(batch);
    }
    m_rc->endFrame();
    if (!readBack || result.data.isEmpty())
        return QImage();
    const QImage wrap(reinterpret_cast<const uchar *>(result.data.constData()), result.pixelSize.width(),
                      result.pixelSize.height(), QImage::Format_RGBA8888_Premultiplied);
    const QImage image = rhi->isYUpInFramebuffer() ? wrap.flipped(Qt::Vertical) : wrap.copy();
    return image.convertToFormat(QImage::Format_ARGB32);
}

void AodFaceGenerator::teardownFace()
{
    if (m_root) {
        m_root->setParentItem(nullptr);
        m_root->deleteLater();
        m_root = nullptr;
    }
    m_component.reset();
}

void AodFaceGenerator::teardownGpu()
{
    m_rpDesc.reset();
    m_rt.reset();
    m_ds.reset();
    m_texture.reset();
    m_targetSize = QSize();
    if (m_rc)
        m_rc->invalidate();
    m_window.reset();
    m_rc.reset();
    m_engine.reset();
}
