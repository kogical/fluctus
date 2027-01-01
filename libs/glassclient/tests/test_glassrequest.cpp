// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// GlassRequest against a fake Fluctus Glass service: it must never leave a registration behind,
// because the effect would keep drawing it next to the real one.
// Needs a session bus without the real effect on it (CTest runs it in dbus-run-session).

#include "FluctusGlass/GlassProtocol.hpp"
#include "FluctusGlass/GlassRequest.hpp"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusError>
#include <QDBusMessage>
#include <QTest>
#include <QWindow>

#include <memory>

using namespace fluctus::glass;
namespace m = fluctus::glass::protocol::match;

class FakeEffect : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.kogical.Fluctus.Glass1")

public:
    bool holdRegister{false};
    bool failSet{false};
    QDBusError::ErrorType setError{QDBusError::NoReply};
    QDBusMessage held;
    QStringList live;
    int registered{0};
    int sets{0};
    QVariantMap lastMatch;

    void answerHeld(QDBusConnection bus) {
        bus.send(held.createReply(add()));
    }

public Q_SLOTS:
    QString Register(const QVariantMap &match, const QVariantMap &) {
        lastMatch = match;
        if (holdRegister) {
            setDelayedReply(true);
            held = message();
            return {};
        }
        return add();
    }
    QString Set(const QString &handle, const QVariantMap &match, const QVariantMap &) {
        ++sets;
        lastMatch = match;
        if (failSet) {
            sendErrorReply(setError, QStringLiteral("test"));
            return {};
        }
        return live.contains(handle) ? QStringLiteral("window") : QString();
    }
    void Unregister(const QString &handle) { live.removeAll(handle); }

private:
    QString add() {
        live.append(QStringLiteral("g%1").arg(++registered));
        return live.last();
    }
};

class TestGlassRequest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() {
        m_bus = std::make_unique<QDBusConnection>(
            QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fake-effect"))
        );
        if (!m_bus->isConnected()) {
            QSKIP("no session bus");
        }
        m_effect = std::make_unique<FakeEffect>();
        QVERIFY(m_bus->registerObject(QString(protocol::kPath), m_effect.get(), QDBusConnection::ExportAllSlots));
        if (!m_bus->registerService(QString(protocol::kService))) {
            QSKIP("the real effect owns the service on this bus");
        }
        m_window = std::make_unique<QWindow>();
        m_window->setGeometry(100, 200, 300, 40);
    }

    void cleanup() {
        m_window.reset();
        m_effect.reset();
        m_bus.reset();
        QDBusConnection::disconnectFromBus(QStringLiteral("fake-effect"));
    }

    void destroyedWhileRegisteringTakesTheRegistrationBack() {
        m_effect->holdRegister = true;
        auto request = makeRequest();
        QTRY_COMPARE(m_effect->held.type(), QDBusMessage::MethodCallMessage);
        request.reset();
        m_effect->answerHeld(*m_bus);
        QCOMPARE(m_effect->live.size(), 1);
        QTRY_VERIFY(m_effect->live.isEmpty());
    }

    void newWindowWhileRegisteringKeepsOneRegistration() {
        m_effect->holdRegister = true;
        auto request = makeRequest();
        QTRY_COMPARE(m_effect->held.type(), QDBusMessage::MethodCallMessage);
        m_effect->holdRegister = false;
        QWindow other;
        request->setWindow(&other);
        QTRY_COMPARE(m_effect->registered, 1);
        m_effect->answerHeld(*m_bus); // the first window's answer, late
        QTRY_COMPARE(m_effect->live, QStringList{QStringLiteral("g1")});
        QTRY_VERIFY(request->isActive());
    }

    void unansweredSetKeepsTheHandle() {
        auto request = makeRequest();
        QTRY_VERIFY(request->isActive());
        m_effect->failSet = true;
        const int sets = m_effect->sets;
        request->setRegion(QRectF(0, 0, 10, 10), 2);
        QTRY_VERIFY(m_effect->sets > sets);
        QTest::qWait(100);
        QCOMPARE(m_effect->registered, 1);
        QVERIFY(request->isActive());
    }

    void unknownHandleRegistersAgain() {
        auto request = makeRequest();
        QTRY_VERIFY(request->isActive());
        m_effect->live.clear();
        m_effect->setError = QDBusError::InvalidArgs;
        m_effect->failSet = true;
        request->setRegion(QRectF(0, 0, 10, 10), 2);
        QTRY_VERIFY(m_effect->registered >= 2);
        m_effect->failSet = false;
        QTRY_VERIFY(request->isActive());
    }

    void positionIsSentOnlyWhenAskedFor() {
        auto request = makeRequest();
        QTRY_VERIFY(request->isActive());
        QVERIFY(!m_effect->lastMatch.contains(QString(m::kX)));
        request->setMatchPosition(true);
        QTRY_COMPARE(m_effect->lastMatch.value(QString(m::kX)).toInt(), 100);
        QCOMPARE(m_effect->lastMatch.value(QString(m::kY)).toInt(), 200);
        m_window->setPosition(150, 200);
        QTRY_COMPARE(m_effect->lastMatch.value(QString(m::kX)).toInt(), 150);
    }

private:
    std::unique_ptr<GlassRequest> makeRequest() {
        auto request = std::make_unique<GlassRequest>();
        request->setManageBlurRegion(false);
        request->setWindow(m_window.get());
        return request;
    }

    std::unique_ptr<QDBusConnection> m_bus;
    std::unique_ptr<FakeEffect> m_effect;
    std::unique_ptr<QWindow> m_window;
};

QTEST_MAIN(TestGlassRequest)

#include "test_glassrequest.moc"
