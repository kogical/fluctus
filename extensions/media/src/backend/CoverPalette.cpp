// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/CoverPalette.hpp"

#include "core/MediaLogic.hpp"

#include <QHash>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

#include <vector>

namespace fluctus::media::backend {

namespace {

constexpr int kSampleEdge = 24;
constexpr qsizetype kCacheSize = 64;
constexpr qint64 kMaxDownload = qint64{8} * 1024 * 1024;

QHash<QUrl, QColor> &cache() {
    static QHash<QUrl, QColor> colors;
    return colors;
}

QNetworkAccessManager &network() {
    static QNetworkAccessManager manager;
    return manager;
}

/// `data:image/png;base64,…` covers, as some players send.
[[nodiscard]] QImage imageFromDataUrl(const QUrl &url) {
    const QString text = url.toString(QUrl::FullyEncoded);
    const auto comma = text.indexOf(u',');
    if (comma < 0) {
        return {};
    }
    const QString header = text.left(comma);
    const QByteArray payload = QByteArray::fromPercentEncoding(text.mid(comma + 1).toLatin1());
    const QByteArray bytes = header.endsWith(QLatin1String(";base64")) ? QByteArray::fromBase64(payload) : payload;
    return QImage::fromData(bytes);
}

} // namespace

CoverPalette::CoverPalette(QObject *parent)
    : QObject(parent) {
}

CoverPalette::~CoverPalette() {
    if (m_reply) {
        m_reply->abort();
    }
}

void CoverPalette::setSource(const QUrl &source) {
    if (m_source == source) {
        return;
    }
    m_source = source;
    Q_EMIT sourceChanged();
    load();
}

QColor CoverPalette::colorOf(const QImage &image) {
    if (image.isNull()) {
        return {};
    }
    const QImage small = image.scaled(kSampleEdge, kSampleEdge, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_RGB32);
    std::vector<core::Rgb> pixels;
    pixels.reserve(static_cast<std::size_t>(small.width()) * static_cast<std::size_t>(small.height()));
    for (int y = 0; y < small.height(); ++y) {
        for (int x = 0; x < small.width(); ++x) {
            const QRgb px = small.pixel(x, y);
            pixels.push_back({
                .r = static_cast<std::uint8_t>(qRed(px)),
                .g = static_cast<std::uint8_t>(qGreen(px)),
                .b = static_cast<std::uint8_t>(qBlue(px)),
            });
        }
    }
    const auto rgb = core::dominantColor(pixels);
    return rgb ? QColor(rgb->r, rgb->g, rgb->b) : QColor();
}

void CoverPalette::load() {
    if (m_reply) {
        m_reply->abort();
        m_reply = nullptr;
    }
    if (m_source.isEmpty()) {
        setColor({}, false);
        return;
    }
    if (const auto it = cache().constFind(m_source); it != cache().constEnd()) {
        setColor(*it, it->isValid());
        return;
    }
    const QString scheme = m_source.scheme();
    if (m_source.isLocalFile()) {
        apply(m_source, QImage(m_source.toLocalFile()));
    } else if (scheme == QLatin1String("data")) {
        apply(m_source, imageFromDataUrl(m_source));
    } else if (scheme == QLatin1String("http") || scheme == QLatin1String("https")) {
        QNetworkRequest request(m_source);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(10'000);
        QNetworkReply *reply = network().get(request);
        m_reply = reply;
        const QUrl source = m_source;
        connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
            if (received > kMaxDownload) {
                reply->abort();
            }
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, source]() {
            reply->deleteLater();
            // The old colour stays while the new cover downloads, so tracks don't flash grey.
            if (reply->error() == QNetworkReply::NoError) {
                apply(source, QImage::fromData(reply->readAll()));
            } else if (source == m_source && reply->error() != QNetworkReply::OperationCanceledError) {
                setColor({}, false);
            }
        });
    } else {
        setColor({}, false);
    }
}

void CoverPalette::apply(const QUrl &source, const QImage &image) {
    const QColor color = colorOf(image);
    if (cache().size() >= kCacheSize) {
        cache().clear();
    }
    cache().insert(source, color);
    if (source == m_source) {
        setColor(color, color.isValid());
    }
}

void CoverPalette::setColor(const QColor &color, bool valid) {
    if (m_color == color && m_valid == valid) {
        return;
    }
    m_color = color;
    m_valid = valid;
    Q_EMIT colorChanged();
}

} // namespace fluctus::media::backend
