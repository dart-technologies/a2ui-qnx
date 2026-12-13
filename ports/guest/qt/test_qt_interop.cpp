// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Qt interop: the AGL client against a live a2uid-linux. Runs under ctest
// (A2UI_DAEMON points at this tree's binary): parked/driving arc plus the
// admit roundtrip over real sockets using trusted UDS signal updates.
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstring>
#include <memory>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QProcess>
#include <QtCore/QTemporaryDir>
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

    void driveRestrictedRefusesPurchase() {
        QVERIFY(postSignal(0x1ff));
        bool ok = false;
        std::unique_ptr<QA2uiClient> client(QA2uiClient::connectUnix(driveSock_, 5000, &ok));
        QVERIFY(ok);
        QJsonObject reply = client->drive(driveRequest());
        QCOMPARE(reply["decisions"].toObject()["store"].toString(), QString("REFUSE"));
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
        QJsonObject forged;
        forged["v"] = 2;
        forged["id"] = "4242";
        forged["tag"] = QString(64, QChar('0'));
        QCOMPARE(client->admit(forged, verbatim)["admit"].toString(),
                 QString("unsigned-projection"));
        QJsonObject legacyV1;
        legacyV1["id"] = "4242";
        legacyV1["tag"] = "1";
        QVERIFY(client->admit(legacyV1, verbatim).contains("error"));
    }

  private:
    bool postSignal(int mask) {
        int fd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
        if (fd < 0) {
            return false;
        }
        struct timeval tv {};
        tv.tv_sec = 5;
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        QByteArray replyPath = (tmp_.path() + "/sig-reply.sock").toUtf8();
        ::unlink(replyPath.constData());
        struct sockaddr_un self {};
        self.sun_family = AF_UNIX;
        if (static_cast<size_t>(replyPath.size()) >= sizeof(self.sun_path)) {
            ::close(fd);
            return false;
        }
        std::memcpy(self.sun_path, replyPath.constData(), static_cast<size_t>(replyPath.size()) + 1);
        if (::bind(fd, reinterpret_cast<struct sockaddr*>(&self), sizeof(self)) != 0) {
            ::close(fd);
            return false;
        }

        QByteArray dstPath = sigSock_.toUtf8();
        struct sockaddr_un dst {};
        dst.sun_family = AF_UNIX;
        if (static_cast<size_t>(dstPath.size()) >= sizeof(dst.sun_path)) {
            ::close(fd);
            ::unlink(replyPath.constData());
            return false;
        }
        std::memcpy(dst.sun_path, dstPath.constData(), static_cast<size_t>(dstPath.size()) + 1);

        QJsonObject update;
        update["display"] = "driver";
        update["mask"] = mask;
        update["source"] = "delivered";
        QByteArray payload = QJsonDocument(update).toJson(QJsonDocument::Compact);

        ssize_t sent = ::sendto(fd, payload.constData(), static_cast<size_t>(payload.size()), 0,
                                reinterpret_cast<struct sockaddr*>(&dst), sizeof(dst));
        char ack[64] = {};
        ssize_t n = sent == payload.size() ? ::recvfrom(fd, ack, sizeof(ack) - 1, 0, nullptr, nullptr)
                                           : -1;
        ::close(fd);
        ::unlink(replyPath.constData());
        return n > 0 && std::strcmp(ack, "ok\n") == 0;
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
