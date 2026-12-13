// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Qt interop: the AGL client against a live a2uid-linux. Runs under ctest
// (A2UI_DAEMON points at this tree's binary): parked/driving arc plus the
// admit roundtrip over real sockets using trusted UDS signal updates.
#include <algorithm>
#include <future>
#include <memory>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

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
        sigSock_ = tmp_.path() + "/sig.sock";
        daemon_.setProgram(daemonPath_);
        daemon_.setArguments({"--socket", driveSock_, "--signal-dev", sigSock_});
        daemon_.start();
        QVERIFY2(daemon_.waitForStarted(5000), "daemon did not start");
        for (int i = 0; i < 100 && (!QFile::exists(driveSock_) || !QFile::exists(sigSock_)); ++i) {
            QTest::qWait(50);
        }
        QVERIFY2(QFile::exists(driveSock_), "drive socket never appeared");
        QVERIFY2(QFile::exists(sigSock_), "signal socket never appeared");
    }

    void cleanupTestCase() {
        daemon_.terminate();
        daemon_.waitForFinished(3000);
    }

    void driveParkedConfirmsPurchase() {
        QVERIFY(postSignal(0x0));
        bool ok = false;
        std::unique_ptr<QA2uiClient> client(QA2uiClient::connectUnix(driveSock_, 5000, &ok));
        QVERIFY(ok);
        QJsonObject reply = client->drive(driveRequest());
        QCOMPARE(reply["decisions"].toObject()["store"].toString(), QString("CONFIRM"));
    }

    void driveRestrictedStripsPurchaseButton() {
        QVERIFY(postSignal(0x1ff));
        bool ok = false;
        std::unique_ptr<QA2uiClient> client(QA2uiClient::connectUnix(driveSock_, 5000, &ok));
        QVERIFY(ok);
        QJsonObject reply = client->drive(driveRequest());
        QVERIFY(reply["decisions"].isObject());
        QVERIFY(reply["decisions"].toObject().isEmpty());
        const QJsonValue children = reply["projection"].toObject()["children"];
        QVERIFY(children.isArray());
        QVERIFY(children.toArray().isEmpty());
    }

    void admitRoundtrip() {
        QVERIFY(postSignal(0x0));
        bool ok = false;
        std::unique_ptr<QA2uiClient> client(QA2uiClient::connectUnix(driveSock_, 5000, &ok));
        QVERIFY(ok);
        QByteArray raw = client->transactRaw(driveRequest());
        QVERIFY(!raw.isEmpty());
        QJsonObject reply = QJsonDocument::fromJson(raw).object();
        QByteArray verbatim = QA2uiClient::extractProjection(raw);
        QVERIFY(!verbatim.isEmpty());
        QJsonObject token = reply["token"].toObject();
        QCOMPARE(token["v"].toInt(), 2);
        QCOMPARE(token["tag"].toString().size(), 64);
        QCOMPARE(client->admit(token, verbatim)["admit"].toString(), QString("allow"));
        QCOMPARE(client->admit(token, verbatim, QString("driver"))["admit"].toString(),
                 QString("allow"));
        QCOMPARE(client->admit(token, verbatim, QString("passenger"))["admit"].toString(),
                 QString("projection-tampered"));
        QCOMPARE(client->admit(token, verbatim + "}").value("admit").toString(),
                 QString("projection-tampered"));
        QJsonObject forged = token;
        forged["id"] = "4242";
        forged["tag"] = QString(64, QChar('0'));
        QCOMPARE(client->admit(forged, verbatim)["admit"].toString(),
                 QString("unsigned-projection"));
        QJsonObject legacyV1;
        legacyV1["id"] = "4242";
        legacyV1["tag"] = "1";
        QVERIFY(client->admit(legacyV1, verbatim).contains("error"));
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
            const QByteArray refused = "{\"error\":{\"category\":\"malformed\"}}";
            writeReply(*peer, refused, refused.size());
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
        QCOMPARE(client->admit(reply["token"].toObject(), QA2uiClient::extractProjection(raw))
                     ["error"].toObject()["category"].toString(), QString("malformed"));
        QCOMPARE(compact(exactRequest).size(), 64 * 1024);
        QVERIFY(client->transactRaw(oversizedRequest).isEmpty());
        QCOMPARE(client->transactRaw(exactRequest), exactReply);
        QVERIFY(client->transactRaw(driveRequest).isEmpty());
        QVERIFY(client->transactRaw(driveRequest).isEmpty());
        client.reset();
        const QJsonObject admit{{"op", "admit"}, {"token", token},
                                {"projection", QString::fromUtf8(projection)}};
        const QList<QByteArray> expected{compact(driveRequest), compact(admit), compact(admit),
                                        compact(exactRequest), compact(driveRequest), {}};
        QCOMPARE(server.get(), expected);
    }

    void topLevelProjection() {
        const QByteArray projection = "[ {\"label\":\"caf\\u00e9 [ }\\\"\", \"items\":[true,null]} ]";
        const QByteArray token = "\"token\":{\"projection\":{},\"escaped\\\"projection\":[]}";
        QCOMPARE(QA2uiClient::extractProjection("{" + token
                 + ",\n\"project\\u0069on\" \t:\r\n " + projection + "}"), projection);
        QCOMPARE(QA2uiClient::extractProjection("{\"projection\":" + projection
                 + "," + token + "}"), projection);
        QVERIFY(QA2uiClient::extractProjection("{" + token + "}").isEmpty());
        QVERIFY(QA2uiClient::extractProjection(
            "{\"projection\":{},\"project\\u0069on\":[]}").isEmpty());
        QVERIFY(QA2uiClient::extractProjection("{\"projection\":[1,]}").isEmpty());
    }

    void badReplyInvalidatesConnection_data() {
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<quint32>("advertisedSize");
        QTest::newRow("oversized") << QByteArray() << quint32(256 * 1024 + 1);
        QTest::newRow("truncated") << QByteArray("{") << quint32(8);
        const QByteArray malformed = "{\"admit\":\"allow\"";
        QTest::newRow("malformed") << malformed << quint32(malformed.size());
    }

    void badReplyInvalidatesConnection() {
        QFETCH(QByteArray, body);
        QFETCH(quint32, advertisedSize);
        std::promise<quint16> port;
        auto ready = port.get_future();
        auto server = std::async(std::launch::async, [&] {
            QTcpServer listener;
            const bool listening = listener.listen(QHostAddress::LocalHost);
            port.set_value(listener.serverPort());
            if (!listening || !listener.waitForNewConnection(5000)) return false;
            std::unique_ptr<QTcpSocket> peer(listener.nextPendingConnection());
            if (readRequest(*peer).isEmpty()) return false;
            writeReply(*peer, body, advertisedSize);
            if (body == "{") ::shutdown(peer->socketDescriptor(), SHUT_WR);
            if (peer->state() == QAbstractSocket::ConnectedState) {
                peer->waitForDisconnected(5000);
            }
            return peer->state() == QAbstractSocket::UnconnectedState && peer->readAll().isEmpty();
        });
        const quint16 mockPort = ready.get();
        QVERIFY(mockPort != 0);
        std::unique_ptr<QA2uiClient> client(QA2uiClient::connectTcp("127.0.0.1", mockPort));
        QVERIFY(client);
        QVERIFY(client->admit({}, "{}").isEmpty());
        QVERIFY(client->drive({{"op", "drive"}}).isEmpty());
        QVERIFY(server.get());
    }

    void boundUdsInterop() {
        QFile file(qEnvironmentVariable("A2UI_BOUND_FIXTURE"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto fixture = QJsonDocument::fromJson(file.readAll()).object();
        const auto steps = fixture["steps"].toArray();
        QVERIFY(!steps.isEmpty());
        const auto request = fixture["drive"].toObject();
        const auto signalsByName = fixture["signals"].toObject();
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto drive = temp.filePath("drive");
        const auto signal = temp.filePath("signal");
        QProcess daemon;
        const auto start = [&] {
            daemon.start(daemonPath_,
                         {"--socket", drive, "--signal-dev", signal,
                                       "--admit-bind-state", "--verdict-log",
                                       temp.filePath("verdicts.jsonl")});
            if (!daemon.waitForStarted(5000)) return false;
            for (int i = 0; i < 100; ++i) {
                if (QFile::exists(drive) && QFile::exists(signal)) return true;
                if (daemon.state() == QProcess::NotRunning) break;
                QTest::qWait(50);
            }
            return false;
        };
        QVERIFY(start());
        std::unique_ptr<QA2uiClient> client(QA2uiClient::connectUnix(drive));
        QVERIFY(client);
        QMap<QString, QPair<QJsonObject, QByteArray>> pairs;
        for (const auto value : steps) {
            const auto step = value.toObject();
            if (step.contains("signal")) {
                const auto update = signalsByName[step["signal"].toString()].toObject();
                QCOMPARE(postSignal(signal, temp.filePath("sender"), compact(update)),
                         QByteArray("ok\n"));
            } else if (step.contains("issue")) {
                const auto raw = client->transactRaw(request);
                const auto reply = QJsonDocument::fromJson(raw).object();
                const auto projection = QA2uiClient::extractProjection(raw);
                const auto token = reply["token"].toObject();
                QVERIFY(!projection.isEmpty());
                QVERIFY(!token.isEmpty());
                QCOMPARE(token["v"].toInt(), 2);
                const auto decisions = reply["decisions"].toObject();
                if (step["decision"].isNull()) {
                    QVERIFY(!decisions.contains("store"));
                } else {
                    QCOMPARE(decisions["store"], step["decision"]);
                }
                pairs.insert(step["issue"].toString(), {token, projection});
            } else if (step.contains("admit")) {
                auto [token, projection] = pairs.value(step["admit"].toString());
                QVERIFY(!projection.isEmpty());
                if (step.contains("error")) {
                    if (step.contains("legacyToken")) token = step["legacyToken"].toObject();
                    else if (step["version"].isNull()) token.remove("v");
                    else token["v"] = step["version"];
                    const auto refused = client->admit(token, projection);
                    QVERIFY(!refused.contains("admit"));
                    QCOMPARE(refused["error"].toObject()["category"], step["error"]);
                    continue;
                }
                if (step["tamper"] == "tag") {
                    auto tag = token["tag"].toString();
                    QVERIFY(!tag.isEmpty());
                    tag[0] = tag[0] == '0' ? '1' : '0';
                    token["tag"] = tag;
                }
                if (step["tamper"] == "projection") projection += ' ';
                QCOMPARE(client->admit(token, projection)["admit"], step["expect"]);
            } else {
                QVERIFY(step["restart"].toBool());
                daemon.terminate();
                QVERIFY(daemon.waitForFinished(5000));
                const auto old = pairs.value("reparked");
                QVERIFY(client->admit(old.first, old.second).isEmpty());
                QFile::remove(drive);
                QFile::remove(signal);
                QVERIFY(start());
                client.reset(QA2uiClient::connectUnix(drive));
                QVERIFY(client);
            }
        }
        daemon.terminate();
        QVERIFY(daemon.waitForFinished(5000));
    }

  private:
    static QByteArray postSignal(const QString& target, const QString& sender,
                                 const QByteArray& payload) {
        sockaddr_un remote{};
        sockaddr_un local{};
        remote.sun_family = local.sun_family = AF_UNIX;
        const auto to = QFile::encodeName(target);
        const auto from = QFile::encodeName(sender);
        if (to.size() >= qsizetype(sizeof remote.sun_path)
                || from.size() >= qsizetype(sizeof local.sun_path)) return {};
        std::copy(to.cbegin(), to.cend(), remote.sun_path);
        std::copy(from.cbegin(), from.cend(), local.sun_path);
        const int fd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
        if (fd < 0) return {};
        const timeval timeout{5, 0};
        QByteArray result;
        if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) == 0
                && ::bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof local) == 0
                && ::sendto(fd, payload.data(), payload.size(), 0,
                            reinterpret_cast<sockaddr*>(&remote), sizeof remote) == payload.size()) {
            char ack[32];
            const auto count = ::recv(fd, ack, sizeof ack, 0);
            if (count > 0) result = QByteArray(ack, count);
        }
        ::close(fd);
        QFile::remove(sender);
        return result;
    }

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

    bool postSignal(int mask) {
        return postSignal(sigSock_, tmp_.filePath("sender"),
                          compact(QJsonObject{{"display", "driver"}, {"mask", mask},
                                              {"source", "delivered"}})) == "ok\n";
    }

    QJsonObject driveRequest() {
        QJsonObject store;
        store["id"] = "store";
        store["component"] = "Button";
        store["action"] = "purchase";
        QJsonObject root;
        root["id"] = "root";
        root["component"] = "Column";
        root["children"] = QJsonArray{"store"};
        QJsonObject wire;
        wire["surfaceId"] = "s";
        wire["version"] = "1.0";
        wire["catalogId"] = "automotive";
        wire["components"] = QJsonArray{store, root};
        wire["root"] = "root";
        wire["display"] = "driver";
        return wire;
    }

    QString daemonPath_;
    QString driveSock_;
    QString sigSock_;
    QTemporaryDir tmp_;
    QProcess daemon_;
};

QTEST_MAIN(QtInterop)
#include "test_qt_interop.moc"
