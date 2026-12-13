// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "qa2uiclient.h"

#include <QtCore/QJsonArray>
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
    return exchange(request, nullptr);
}

QByteArray QA2uiClient::invalidate() {
    device_->close();
    return {};
}

QByteArray QA2uiClient::exchange(const QJsonObject& request, QJsonObject* parsed) {
    if (!device_->isOpen()) {
        return {};
    }
    QByteArray body = QJsonDocument(request).toJson(QJsonDocument::Compact);
    if (body.size() > kRequestCapBytes) {
        return {};
    }
    QByteArray frame;
    quint32 len = static_cast<quint32>(body.size());
    frame.append(static_cast<char>((len >> 24) & 0xff));
    frame.append(static_cast<char>((len >> 16) & 0xff));
    frame.append(static_cast<char>((len >> 8) & 0xff));
    frame.append(static_cast<char>(len & 0xff));
    frame.append(body);
    if (device_->write(frame) != frame.size() || !device_->waitForBytesWritten(timeoutMs_)) {
        return invalidate();
    }
    char prefix[4];
    if (!readExact(prefix, 4)) {
        return invalidate();
    }
    quint32 replyLen = (static_cast<quint32>(static_cast<unsigned char>(prefix[0])) << 24) |
                       (static_cast<quint32>(static_cast<unsigned char>(prefix[1])) << 16) |
                       (static_cast<quint32>(static_cast<unsigned char>(prefix[2])) << 8) |
                       static_cast<quint32>(static_cast<unsigned char>(prefix[3]));
    if (replyLen > static_cast<quint32>(kReplyCapBytes)) {
        return invalidate();
    }
    QByteArray reply(static_cast<int>(replyLen), '\0');
    if (replyLen > 0 && !readExact(reply.data(), replyLen)) {
        return invalidate();
    }
    const QJsonDocument doc = QJsonDocument::fromJson(reply);
    if (!doc.isObject()) {
        return invalidate();
    }
    if (parsed != nullptr) {
        *parsed = doc.object();
    }
    return reply;
}

QJsonObject QA2uiClient::transact(const QJsonObject& request) {
    QJsonObject parsed;
    exchange(request, &parsed);
    return parsed;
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
    if (replyBytes.size() > kReplyCapBytes
            || !QJsonDocument::fromJson(replyBytes).isObject()) {
        return {};
    }
    qsizetype pos = 0;
    const auto space = [&] {
        while (pos < replyBytes.size()
                && QByteArrayView(" \t\r\n").contains(replyBytes.at(pos))) ++pos;
    };
    const auto string = [&] {
        ++pos;
        while (replyBytes.at(pos) != '"') {
            pos += replyBytes.at(pos) == '\\' ? 2 : 1;
        }
        ++pos;
    };
    QByteArray projection;
    space();
    if (pos == replyBytes.size() || replyBytes.at(pos) != '{') return {};
    ++pos;
    space();
    while (replyBytes.at(pos) != '}') {
        const auto key = pos;
        string();
        const auto name = QJsonDocument::fromJson(
            '[' + replyBytes.mid(key, pos - key) + ']').array().at(0).toString();
        space();
        ++pos;
        space();
        const auto start = pos;
        const char first = replyBytes.at(pos);
        if (first == '{' || first == '[') {
            int depth = 0;
            do {
                const char c = replyBytes.at(pos);
                if (c == '"') {
                    string();
                } else {
                    if (c == '{' || c == '[') ++depth;
                    if (c == '}' || c == ']') --depth;
                    ++pos;
                }
            } while (depth);
        } else if (first == '"') {
            string();
        } else {
            while (!QByteArrayView(",} \t\r\n").contains(replyBytes.at(pos))) ++pos;
        }
        if (name == QStringLiteral("projection")) {
            if (!projection.isEmpty() || (first != '{' && first != '[')) return {};
            projection = replyBytes.mid(start, pos - start);
        }
        space();
        if (replyBytes.at(pos) == '}') break;
        ++pos;
        space();
    }
    return projection;
}
