#include "DiscordRpcProtocol.h"

#include <QtEndian>

#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <utility>

namespace mf {
namespace {
constexpr qsizetype kHeaderSize = 8;
constexpr quint32 kMaximumPayloadSize = 1024 * 1024;
} // namespace

QByteArray discordRpcFrame(quint32 opcode, const QByteArray& payload) {
    if(static_cast<quint64>(payload.size()) > kMaximumPayloadSize)
        return {};

    QByteArray frame(kHeaderSize, Qt::Uninitialized);
    auto* bytes = reinterpret_cast<uchar*>(frame.data());
    qToLittleEndian(opcode, bytes);
    qToLittleEndian(static_cast<quint32>(payload.size()), bytes + sizeof(quint32));
    frame.append(payload);
    return frame;
}

DiscordRpcReadResult takeDiscordRpcFrame(QByteArray* buffer, DiscordRpcFrame* frame, QString* error) {
    if(error)
        error->clear();
    if(!buffer || !frame) {
        if(error)
            *error = QStringLiteral("Invalid RPC frame output.");
        return DiscordRpcReadResult::Invalid;
    }
    if(buffer->size() < kHeaderSize)
        return DiscordRpcReadResult::Incomplete;

    const auto* bytes = reinterpret_cast<const uchar*>(buffer->constData());
    const quint32 opcode = qFromLittleEndian<quint32>(bytes);
    const quint32 payloadSize = qFromLittleEndian<quint32>(bytes + sizeof(quint32));
    if(payloadSize > kMaximumPayloadSize) {
        if(error)
            *error = QStringLiteral("Discord RPC frame is too large.");
        return DiscordRpcReadResult::Invalid;
    }

    const qsizetype frameSize = kHeaderSize + static_cast<qsizetype>(payloadSize);
    if(buffer->size() < frameSize)
        return DiscordRpcReadResult::Incomplete;

    frame->opcode = opcode;
    frame->payload = buffer->mid(kHeaderSize, payloadSize);
    buffer->remove(0, frameSize);
    return DiscordRpcReadResult::Ready;
}

bool parseDiscordVoiceChannel(const QJsonValue& value, DiscordVoiceChannel* channel, QString* error) {
    if(error)
        error->clear();
    if(!channel) {
        if(error)
            *error = QStringLiteral("Invalid voice channel output.");
        return false;
    }
    *channel = {};
    if(value.isNull() || value.isUndefined())
        return true;
    if(!value.isObject()) {
        if(error)
            *error = QStringLiteral("Discord returned an invalid voice channel.");
        return false;
    }

    const QJsonObject object = value.toObject();
    const int type = object.value(QStringLiteral("type")).toInt(-1);
    if(type != 1 && type != 2 && type != 3 && type != 13)
        return true;

    const QString id = object.value(QStringLiteral("id")).toString();
    const QString name = object.value(QStringLiteral("name")).toString();
    if(id.isEmpty() || name.isEmpty()) {
        if(error)
            *error = QStringLiteral("Discord returned incomplete voice channel data.");
        return false;
    }

    DiscordVoiceChannel parsed;
    parsed.id = id;
    parsed.name = name;
    parsed.guildId = object.value(QStringLiteral("guild_id")).toString();
    const QJsonValue states = object.value(QStringLiteral("voice_states"));
    if(!states.isUndefined() && !states.isArray()) {
        if(error)
            *error = QStringLiteral("Discord returned invalid voice states.");
        return false;
    }
    QSet<QString> ids;
    for(const auto& state : states.toArray()) {
        DiscordVoiceParticipant participant;
        if(!state.isObject() || !parseDiscordVoiceParticipant(state.toObject(), &participant, error)) {
            if(error && error->isEmpty())
                *error = QStringLiteral("Discord returned an invalid voice state.");
            return false;
        }
        if(!ids.contains(participant.id)) {
            ids.insert(participant.id);
            parsed.participants.append(std::move(participant));
        }
    }
    *channel = std::move(parsed);
    return true;
}

bool parseDiscordVoiceParticipant(const QJsonObject& value, DiscordVoiceParticipant* participant, QString* error) {
    if(error)
        error->clear();
    if(!participant) {
        if(error)
            *error = QStringLiteral("Invalid voice participant output.");
        return false;
    }
    *participant = {};
    const QJsonObject user = value.value(QStringLiteral("user")).toObject();
    const QString id = user.value(QStringLiteral("id")).toString();
    QString name = value.value(QStringLiteral("nick")).toString().trimmed();
    if(name.isEmpty())
        name = user.value(QStringLiteral("global_name")).toString().trimmed();
    if(name.isEmpty())
        name = user.value(QStringLiteral("username")).toString().trimmed();
    bool validId = false;
    const quint64 snowflake = id.toULongLong(&validId);
    static const QRegularExpression numericId(QStringLiteral("^[0-9]+$"));
    if(!validId || !numericId.match(id).hasMatch() || name.isEmpty()) {
        if(error)
            *error = QStringLiteral("Discord returned incomplete voice participant data.");
        return false;
    }
    participant->id = id;
    participant->name = name;
    const QString avatar = user.value(QStringLiteral("avatar")).toString();
    static const QRegularExpression avatarHash(QStringLiteral("^(a_)?[a-fA-F0-9]+$"));
    if(!avatar.isEmpty() && avatarHash.match(avatar).hasMatch()) {
        participant->avatarUrl = QStringLiteral("https://cdn.discordapp.com/avatars/%1/%2.png?size=64").arg(id, avatar);
    } else if(avatar.isEmpty()) {
        const int discriminator = user.value(QStringLiteral("discriminator")).toString().toInt();
        const quint64 index = discriminator > 0 ? static_cast<quint64>(discriminator % 5) : (snowflake >> 22) % 6;
        participant->avatarUrl = QStringLiteral("https://cdn.discordapp.com/embed/avatars/%1.png").arg(index);
    } else {
        if(error)
            *error = QStringLiteral("Discord returned an invalid avatar hash.");
        *participant = {};
        return false;
    }
    const QJsonObject state = value.value(QStringLiteral("voice_state")).toObject();
    participant->locallyMuted = value.value(QStringLiteral("mute")).toBool();
    participant->voiceMuted = state.value(QStringLiteral("mute")).toBool() || state.value(QStringLiteral("self_mute")).toBool()
        || state.value(QStringLiteral("suppress")).toBool();
    participant->deafened = state.value(QStringLiteral("deaf")).toBool()
        || state.value(QStringLiteral("self_deaf")).toBool();
    return true;
}

} // namespace mf
