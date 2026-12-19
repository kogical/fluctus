// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The dominant colour of a cover, for tinting the widget. Reads file://, data: and http(s)
// covers (Spotify and browsers hand out https URLs), shrinks them to a few hundred pixels and
// remembers the last results, so a track change costs one small download at most.
#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

class QImage;
class QNetworkReply;

namespace fluctus::media::backend {

class CoverPalette : public QObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QColor color READ color NOTIFY colorChanged)
    /// False until a colour is known for the current source.
    Q_PROPERTY(bool valid READ valid NOTIFY colorChanged)

public:
    explicit CoverPalette(QObject *parent = nullptr);
    ~CoverPalette() override;

    CoverPalette(const CoverPalette &) = delete;
    CoverPalette &operator=(const CoverPalette &) = delete;
    CoverPalette(CoverPalette &&) = delete;
    CoverPalette &operator=(CoverPalette &&) = delete;

    [[nodiscard]] QUrl source() const { return m_source; }
    void setSource(const QUrl &source);
    [[nodiscard]] QColor color() const { return m_color; }
    [[nodiscard]] bool valid() const { return m_valid; }

    /// The colour for an image (exposed for tests).
    [[nodiscard]] static QColor colorOf(const QImage &image);

Q_SIGNALS:
    void sourceChanged();
    void colorChanged();

private:
    void load();
    void apply(const QUrl &source, const QImage &image);
    void setColor(const QColor &color, bool valid);

    QUrl m_source;
    QColor m_color;
    bool m_valid{false};
    QPointer<QNetworkReply> m_reply;
};

} // namespace fluctus::media::backend
