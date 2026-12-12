#pragma once

#include <QByteArray>
#include <QJsonValue>
#include <QJsonObject>
#include <QString>
#include <QtTypes>
#include <QVector>

namespace mf {

struct DiscordRpcFrame {
    quint32 opcode = 0;
    QByteArray payload;
};

struct DiscordVoiceParticipant {
    QString id;
    QString name;
    QString avatarUrl;
    bool voiceMuted = false;
    bool deafened = false;
    bool speaking = false;
    bool locallyMuted = false;

    bool muted() const { return voiceMuted || locallyMuted; }
    bool operator==(const DiscordVoiceParticipant&) const = default;
};

struct DiscordVoiceChannel {
    QString id;
    QString name;
    QString guildId;
    QVector<DiscordVoiceParticipant> participants;
};

enum class DiscordRpcReadResult { Incomplete, Ready, Invalid };

QByteArray discordRpcFrame(quint32 opcode, const QByteArray& payload);
DiscordRpcReadResult takeDiscordRpcFrame(QByteArray* buffer, DiscordRpcFrame* frame, QString* error = nullptr);
bool parseDiscordVoiceChannel(const QJsonValue& value, DiscordVoiceChannel* channel, QString* error = nullptr);
bool parseDiscordVoiceParticipant(const QJsonObject& value, DiscordVoiceParticipant* participant,
                                  QString* error = nullptr);

} // namespace mf
