// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "qa2uiclient.h"

#include <QtCore/QJsonDocument>
#include <QtNetwork/QLocalSocket>
#include <QtNetwork/QTcpSocket>

QA2uiClient* QA2uiClient::connectUnix(const QString& socketPath, int timeoutMs, bool* ok) {
    auto* sock = new QLocalSocket();
    sock->connectToServer(socketPath);
    if (!sock->waitForConnected(timeoutMs)) {
        delete sock;
        if (ok != nullptr) {
            *ok = false;
        }
        return nullptr;
    }
    if (ok != nullptr) {
        *ok = true;
    }
    return new QA2uiClient(sock, timeoutMs);
}

QA2uiClient* QA2uiClient::connectTcp(const QString& host, quint16 port, int timeoutMs,
                                     bool* ok) {
    auto* sock = new QTcpSocket();
    sock->connectToHost(host, port);
    if (!sock->waitForConnected(timeoutMs)) {
        delete sock;
        if (ok != nullptr) {
            *ok = false;
        }
        return nullptr;
    }
    if (ok != nullptr) {
        *ok = true;
    }
    return new QA2uiClient(sock, timeoutMs);
}

QA2uiClient::QA2uiClient(QIODevice* device, int timeoutMs)
    : device_(device), timeoutMs_(timeoutMs) {
    device_->setParent(this);
}

QA2uiClient::~QA2uiClient() = default;

bool QA2uiClient::readExact(char* out, qint64 len) {
    qint64 got = 0;
    while (got < len) {
        if (device_->bytesAvailable() <= 0 && !device_->waitForReadyRead(timeoutMs_)) {
            return false;
        }
        qint64 n = device_->read(out + got, len - got);
        if (n <= 0) {
            return false;
        }
        got += n;
    }
    return true;
}

QByteArray QA2uiClient::transactRaw(const QJsonObject& request) {
    QByteArray body = QJsonDocument(request).toJson(QJsonDocument::Compact);
    QByteArray frame;
    quint32 len = static_cast<quint32>(body.size());
    frame.append(static_cast<char>((len >> 24) & 0xff));
    frame.append(static_cast<char>((len >> 16) & 0xff));
    frame.append(static_cast<char>((len >> 8) & 0xff));
    frame.append(static_cast<char>(len & 0xff));
    frame.append(body);
    if (device_->write(frame) != frame.size() || !device_->waitForBytesWritten(timeoutMs_)) {
        return {};
    }
    char prefix[4];
    if (!readExact(prefix, 4)) {
        return {};
    }
    quint32 replyLen = (static_cast<quint32>(static_cast<unsigned char>(prefix[0])) << 24) |
                       (static_cast<quint32>(static_cast<unsigned char>(prefix[1])) << 16) |
                       (static_cast<quint32>(static_cast<unsigned char>(prefix[2])) << 8) |
                       static_cast<quint32>(static_cast<unsigned char>(prefix[3]));
    if (replyLen > static_cast<quint32>(kReplyCapBytes)) {
        return {};
    }
    QByteArray reply(static_cast<int>(replyLen), '\0');
    if (replyLen > 0 && !readExact(reply.data(), replyLen)) {
        return {};
    }
    return reply;
}

QJsonObject QA2uiClient::transact(const QJsonObject& request) {
    QByteArray raw = transactRaw(request);
    if (raw.isEmpty()) {
        return {};
    }
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(raw, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        return {};
    }
    return doc.object();
}

QJsonObject QA2uiClient::invoke(const QString& action, const QString& display) {
    QJsonObject wire;
    wire["op"] = "invoke";
    wire["action"] = action;
    wire["display"] = display;
    return transact(wire);
}

QJsonObject QA2uiClient::admit(const QJsonObject& token, const QByteArray& projectionBytes,
                               const QString& display) {
    QJsonObject wire;
    wire["op"] = "admit";
    wire["token"] = token;
    wire["projection"] = QString::fromUtf8(projectionBytes);
    if (!display.isEmpty()) {
        wire["display"] = display;
    }
    return transact(wire);
}

QJsonObject QA2uiClient::execute(const QString& action, const QJsonObject& actionToken,
                                 const QString& display) {
    QJsonObject wire;
    wire["op"] = "execute";
    wire["display"] = display;
    wire["action"] = action;
    wire["actionToken"] = actionToken;
    return transact(wire);
}

QByteArray QA2uiClient::extractProjection(const QByteArray& replyBytes) {
    int start = replyBytes.indexOf("\"projection\":");
    if (start < 0) {
        return {};
    }
    start = replyBytes.indexOf('{', start);
    if (start < 0) {
        return {};
    }
    bool inString = false;
    bool escaped = false;
    int depth = 0;
    for (int i = start; i < replyBytes.size(); ++i) {
        char c = replyBytes.at(i);
        if (inString) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }
        if (c == '"') {
            inString = true;
        } else if (c == '{' || c == '[') {
            ++depth;
        } else if (c == '}' || c == ']') {
            if (--depth == 0) {
                return replyBytes.mid(start, i - start + 1);
            }
        }
    }
    return {};
}
