// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Qt interop: the AGL client against a live a2uid-linux. Runs under ctest
// (A2UI_DAEMON points at this tree's binary): parked/driving arc plus the
// admit roundtrip over real sockets. Any failure is a test failure.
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
        QJsonObject forged;
        forged["id"] = "4242";
        forged["tag"] = "1";
        QCOMPARE(client->admit(forged, verbatim)["admit"].toString(),
                 QString("unsigned-projection"));
    }

  private:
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
