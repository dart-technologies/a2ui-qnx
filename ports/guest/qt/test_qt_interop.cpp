// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Qt interop: the AGL client against a live a2uid-linux. Runs under ctest
// (A2UI_DAEMON points at this tree's binary): parked/driving arc plus the
// admit roundtrip over real sockets. Any failure is a test failure.
#include <future>
#include <memory>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QProcess>
#include <QtCore/QTemporaryDir>
#include <QtCore/QtEndian>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtTest/QtTest>

#include "qa2uiclient.h"

class QtInterop : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() {
        daemonPath_ = qEnvironmentVariable("A2UI_DAEMON");
        QVERIFY2(!daemonPath_.isEmpty(), "A2UI_DAEMON must point at a2uid-linux");
        QVERIFY(tmp_.isValid());
        driveSock_ = tmp_.path() + "/drive.sock";
        daemon_.setProgram(daemonPath_);
        daemon_.setArguments({"--socket", driveSock_, "--signal-dev",
                              tmp_.path() + "/sig.sock", "--demo-allow-client-snapshot"});
        daemon_.start();
        QVERIFY2(daemon_.waitForStarted(5000), "daemon did not start");
        for (int i = 0; i < 100 && !QFile::exists(driveSock_); ++i) {
            QTest::qWait(50);
        }
        QVERIFY2(QFile::exists(driveSock_), "drive socket never appeared");
    }

    void cleanupTestCase() {
        daemon_.terminate();
        daemon_.waitForFinished(3000);
    }

    void driveParkedConfirmsPurchase() {
        bool ok = false;
        std::unique_ptr<QA2uiClient> client(QA2uiClient::connectUnix(driveSock_, 5000, &ok));
        QVERIFY(ok);
        QJsonObject reply = client->drive(driveRequest(0x0));
        QCOMPARE(reply["decisions"].toObject()["store"].toString(), QString("CONFIRM"));
    }

    void driveRestrictedRefusesPurchase() {
        bool ok = false;
        std::unique_ptr<QA2uiClient> client(QA2uiClient::connectUnix(driveSock_, 5000, &ok));
        QVERIFY(ok);
        QJsonObject reply = client->drive(driveRequest(0x1ff));
        QCOMPARE(reply["decisions"].toObject()["store"].toString(), QString("REFUSE"));
    }

    void admitRoundtrip() {
        bool ok = false;
        std::unique_ptr<QA2uiClient> client(QA2uiClient::connectUnix(driveSock_, 5000, &ok));
        QVERIFY(ok);
        QByteArray raw = client->transactRaw(driveRequest(0x0));
        QVERIFY(!raw.isEmpty());
        QJsonObject reply =
            QJsonDocument::fromJson(raw).object();
        QByteArray verbatim = QA2uiClient::extractProjection(raw);
        QVERIFY(!verbatim.isEmpty());
        QJsonObject token = reply["token"].toObject();
        QCOMPARE(client->admit(token, verbatim)["admit"].toString(), QString("allow"));
        QCOMPARE(client->admit(token, verbatim + "}").value("admit").toString(),
                 QString("projection-tampered"));
        QJsonObject forged = token;
        forged["id"] = "4242";
        QCOMPARE(client->admit(forged, verbatim)["admit"].toString(),
                 QString("unsigned-projection"));
    }

    void opaqueTokenAndFrameBoundaries() {
        const QJsonObject token{{"v", "transport-only"},
                                {"tag", "ASNFZ4mrze8BI0VniavN7w=="},
                                {"extension", QJsonObject{{"enabled", true}}}};
        const QByteArray projection = "{ \"title\":\"Hiver \xe2\x9d\x84\" }";
        const QByteArray driveReply = "{\"token\":" + compact(token)
                                     + ",\"projection\":" + projection + "}";
        const QByteArray exactReply = "{}" + QByteArray(256 * 1024 - 2, ' ');
        const QJsonObject driveRequest{{"op", "drive"}};
        const int padding = 64 * 1024 - compact(QJsonObject{{"pad", ""}}).size();
        const QJsonObject exactRequest{{"pad", QString(padding, 'x')}};
        const QJsonObject oversizedRequest{{"pad", QString(padding + 1, 'x')}};
        std::promise<quint16> port;
        auto ready = port.get_future();
        auto server = std::async(std::launch::async, [&] {
            QTcpServer listener;
            const bool listening = listener.listen(QHostAddress::LocalHost);
            port.set_value(listener.serverPort());
            if (!listening || !listener.waitForNewConnection(5000)) {
                return QList<QByteArray>{};
            }
            std::unique_ptr<QTcpSocket> peer(listener.nextPendingConnection());
            QList<QByteArray> received;
            received << readRequest(*peer);
            writeReply(*peer, driveReply, driveReply.size());
            received << readRequest(*peer);
            const QByteArray allowed = "{\"admit\":\"allow\"}";
            writeReply(*peer, allowed, allowed.size());
            received << readRequest(*peer);
            writeReply(*peer, exactReply, exactReply.size());
            received << readRequest(*peer);
            writeReply(*peer, {}, 256 * 1024 + 1);
            if (peer->state() == QAbstractSocket::ConnectedState) {
                peer->waitForDisconnected(5000);
            }
            received << peer->readAll();
            return received;
        });
        const quint16 mockPort = ready.get();
        QVERIFY(mockPort != 0);
        std::unique_ptr<QA2uiClient> client(QA2uiClient::connectTcp("127.0.0.1", mockPort));
        QVERIFY(client);
        const QByteArray raw = client->transactRaw(driveRequest);
        const auto reply = QJsonDocument::fromJson(raw).object();
        QCOMPARE(client->admit(reply["token"].toObject(), QA2uiClient::extractProjection(raw))
                     ["admit"].toString(), QString("allow"));
        QCOMPARE(compact(exactRequest).size(), 64 * 1024);
        QVERIFY(client->transactRaw(oversizedRequest).isEmpty());
        QCOMPARE(client->transactRaw(exactRequest), exactReply);
        QVERIFY(client->transactRaw(driveRequest).isEmpty());
        client.reset();
        const QJsonObject admit{{"op", "admit"}, {"token", token},
                                {"projection", QString::fromUtf8(projection)}};
        const QList<QByteArray> expected{compact(driveRequest), compact(admit),
                                        compact(exactRequest), compact(driveRequest), {}};
        QCOMPARE(server.get(), expected);
    }

  private:
    static QByteArray compact(const QJsonObject& object) {
        return QJsonDocument(object).toJson(QJsonDocument::Compact);
    }

    static QByteArray readExact(QTcpSocket& peer, qsizetype size) {
        QByteArray bytes;
        while (bytes.size() < size) {
            if (!peer.bytesAvailable() && !peer.waitForReadyRead(5000)) {
                return {};
            }
            bytes += peer.read(size - bytes.size());
        }
        return bytes;
    }

    static QByteArray readRequest(QTcpSocket& peer) {
        const QByteArray prefix = readExact(peer, 4);
        return prefix.size() == 4 ? readExact(peer, qFromBigEndian<quint32>(prefix.data()))
                                  : QByteArray{};
    }

    static void writeReply(QTcpSocket& peer, const QByteArray& body, quint32 advertisedSize) {
        QByteArray prefix(4, '\0');
        qToBigEndian(advertisedSize, prefix.data());
        peer.write(prefix + body);
        while (peer.bytesToWrite() && peer.waitForBytesWritten(5000)) {
        }
    }

    QJsonObject driveRequest(int mask) {
        QJsonObject store;
        store["id"] = "store";
        store["component"] = "Button";
        store["action"] = "purchase";
        QJsonObject root;
        root["id"] = "root";
        root["component"] = "Column";
        root["children"] = QJsonArray{"store"};
        QJsonObject snapshot;
        snapshot["mask"] = mask;
        snapshot["trustworthy"] = true;
        QJsonObject wire;
        wire["surfaceId"] = "s";
        wire["version"] = "1.0";
        wire["catalogId"] = "automotive";
        wire["components"] = QJsonArray{store, root};
        wire["root"] = "root";
        wire["display"] = "driver";
        wire["snapshot"] = snapshot;
        return wire;
    }

    QString daemonPath_;
    QString driveSock_;
    QTemporaryDir tmp_;
    QProcess daemon_;
};

QTEST_MAIN(QtInterop)
#include "test_qt_interop.moc"
