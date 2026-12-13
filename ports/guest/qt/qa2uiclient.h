// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Thin AGL/Qt guest client for the a2ui-qnx drive seam: framing codec plus
// drive/invoke/admit verbs over QLocalSocket (UDS) or QTcpSocket (demo
// seam). Blocking API (waitForReadyRead), mirroring the Python and Java
// clients: connect, transact, forward projections verbatim for admission.
// No QNX or policy headers: pure QtCore + QtNetwork.
#include <QtCore/QByteArray>
#include <QtCore/QJsonObject>
#include <QtCore/QObject>

class QIODevice;

class QA2uiClient : public QObject {
    Q_OBJECT
  public:
    // Connect; sets *ok false (and returns null) when unreachable.
    static QA2uiClient* connectUnix(const QString& socketPath, int timeoutMs = 5000,
                                    bool* ok = nullptr);
    static QA2uiClient* connectTcp(const QString& host, quint16 port, int timeoutMs = 5000,
                                   bool* ok = nullptr);
    ~QA2uiClient() override;

    // One framed transaction; raw reply bytes (empty on any failure).
    QByteArray transactRaw(const QJsonObject& request);
    // Parsed reply object (empty object on failure).
    QJsonObject transact(const QJsonObject& request);
    QJsonObject drive(const QJsonObject& request) { return transact(request); }
    QJsonObject invoke(const QString& action, const QString& display);
    // Admit verbatim projection bytes under a v2 token from a drive reply.
    QJsonObject admit(const QJsonObject& token, const QByteArray& projectionBytes,
                      const QString& display = QString());
    // Consume a single-use v2 actionToken for consequential action execution.
    QJsonObject execute(const QString& action, const QJsonObject& actionToken,
                        const QString& display);
    // Verbatim projection substring of raw reply bytes (substring, never
    // re-encoded: any re-serialization fails as tampered).
    static QByteArray extractProjection(const QByteArray& replyBytes);

  private:
    explicit QA2uiClient(QIODevice* device, int timeoutMs);
    QByteArray exchange(const QJsonObject& request, QJsonObject* parsed);
    QByteArray invalidate();
    bool readExact(char* out, qint64 len);

    static constexpr int kRequestCapBytes = 64 * 1024;
    static constexpr int kReplyCapBytes = 256 * 1024;
    QIODevice* device_;
    int timeoutMs_;
};
