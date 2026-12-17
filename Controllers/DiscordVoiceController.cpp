#include "DiscordVoiceController.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include <cstring>
#include <algorithm>
#include <iterator>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#endif

#include "Logging.h"

#ifndef MEDIAFLYOUTS_DISCORD_CLIENT_ID
#define MEDIAFLYOUTS_DISCORD_CLIENT_ID ""
#endif

#ifndef MEDIAFLYOUTS_DISCORD_REDIRECT_URI
#define MEDIAFLYOUTS_DISCORD_REDIRECT_URI ""
#endif

namespace {
constexpr quint32 kHandshakeOpcode = 0;
constexpr quint32 kFrameOpcode = 1;
constexpr quint32 kCloseOpcode = 2;
constexpr quint32 kPingOpcode = 3;
constexpr quint32 kPongOpcode = 4;
constexpr int kPipeCount = 10;
constexpr int kReconnectMs = 5000;
constexpr int kCommandTimeoutMs = 15000;
constexpr int kTokenRetrySeconds[] = {5, 15, 30, 60, 300};
const QStringList kVoiceEvents{QStringLiteral("VOICE_STATE_CREATE"), QStringLiteral("VOICE_STATE_UPDATE"),
                               QStringLiteral("VOICE_STATE_DELETE"), QStringLiteral("SPEAKING_START"),
                               QStringLiteral("SPEAKING_STOP")};
const QJsonArray kRequiredScopes{QStringLiteral("rpc"), QStringLiteral("rpc.voice.read")};
const QString kVoiceWriteScope = QStringLiteral("rpc.voice.write");
const QString kClientId = QString::fromLatin1(MEDIAFLYOUTS_DISCORD_CLIENT_ID).trimmed();
const QString kRedirectUri = QString::fromLatin1(MEDIAFLYOUTS_DISCORD_REDIRECT_URI).trimmed();

QByteArray randomVerifier() {
    QByteArray bytes(32, '\0');
    auto* random = QRandomGenerator::system();
    for(qsizetype offset = 0; offset < bytes.size(); offset += sizeof(quint32)) {
        const quint32 value = random->generate();
        const qsizetype count = qMin<qsizetype>(sizeof(value), bytes.size() - offset);
        std::memcpy(bytes.data() + offset, &value, static_cast<size_t>(count));
    }
    return bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

} // namespace

DiscordParticipantModel::DiscordParticipantModel(QObject* parent) : QAbstractListModel(parent) {
    m_collator.setCaseSensitivity(Qt::CaseInsensitive);
}

int DiscordParticipantModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_participants.size());
}

QVariant DiscordParticipantModel::data(const QModelIndex& index, int role) const {
    if(!index.isValid() || index.row() < 0 || index.row() >= m_participants.size())
        return {};
    const auto& participant = m_participants[index.row()];
    switch(role) {
        case UserIdRole: return participant.id;
        case NameRole: return participant.name;
        case AvatarUrlRole: return participant.avatarUrl;
        case MutedRole: return participant.muted();
        case DeafenedRole: return participant.deafened;
        case SpeakingRole: return participant.speaking;
        case LocallyMutedRole: return participant.locallyMuted;
        default: return {};
    }
}

QHash<int, QByteArray> DiscordParticipantModel::roleNames() const {
    return {{UserIdRole, "userId"}, {NameRole, "displayName"}, {AvatarUrlRole, "avatarUrl"},
            {MutedRole, "muted"}, {DeafenedRole, "deafened"}, {SpeakingRole, "speaking"},
            {LocallyMutedRole, "locallyMuted"}};
}

void DiscordParticipantModel::setParticipants(QVector<mf::DiscordVoiceParticipant> participants, bool preserveSpeaking) {
    if(preserveSpeaking) {
        for(auto& participant : participants) {
            const int row = participantIndex(participant.id);
            if(row >= 0)
                participant.speaking = m_participants[row].speaking && !participant.muted() && !participant.deafened;
        }
    }
    std::sort(participants.begin(), participants.end(),
              [this](const auto& left, const auto& right) { return lessThan(left, right); });
    const bool sameMembers = participants.size() == m_participants.size()
        && std::equal(participants.begin(), participants.end(), m_participants.begin(),
                      [](const auto& left, const auto& right) { return left.id == right.id; });
    if(!sameMembers) {
        beginResetModel();
        m_participants = std::move(participants);
        endResetModel();
        return;
    }
    for(int row = 0; row < participants.size(); ++row) {
        updateParticipant(row, std::move(participants[row]));
    }
}

int DiscordParticipantModel::participantIndex(const QString& userId) const {
    const auto found = std::find_if(m_participants.cbegin(), m_participants.cend(),
                                    [&userId](const auto& participant) { return participant.id == userId; });
    return found == m_participants.cend() ? -1 : static_cast<int>(std::distance(m_participants.cbegin(), found));
}

bool DiscordParticipantModel::lessThan(const mf::DiscordVoiceParticipant& left,
                                      const mf::DiscordVoiceParticipant& right) const {
    const int comparison = m_collator.compare(left.name, right.name);
    return comparison == 0 ? left.id < right.id : comparison < 0;
}

int DiscordParticipantModel::insertionIndex(const mf::DiscordVoiceParticipant& participant) const {
    const auto position = std::lower_bound(m_participants.cbegin(), m_participants.cend(), participant,
                                          [this](const auto& left, const auto& right) { return lessThan(left, right); });
    return static_cast<int>(std::distance(m_participants.cbegin(), position));
}

void DiscordParticipantModel::updateParticipant(int row, mf::DiscordVoiceParticipant participant) {
    const auto& previous = m_participants[row];
    QList<int> roles;
    if(previous.name != participant.name) roles.append(NameRole);
    if(previous.avatarUrl != participant.avatarUrl) roles.append(AvatarUrlRole);
    if(previous.muted() != participant.muted()) roles.append(MutedRole);
    if(previous.locallyMuted != participant.locallyMuted) roles.append(LocallyMutedRole);
    if(previous.deafened != participant.deafened) roles.append(DeafenedRole);
    if(previous.speaking != participant.speaking) roles.append(SpeakingRole);
    m_participants[row] = std::move(participant);
    if(!roles.isEmpty())
        emit dataChanged(index(row), index(row), roles);
}

void DiscordParticipantModel::upsertParticipant(mf::DiscordVoiceParticipant participant) {
    int row = participantIndex(participant.id);
    if(row >= 0) {
        participant.speaking = m_participants[row].speaking && !participant.muted() && !participant.deafened;
        if(m_participants[row].name != participant.name) {
            int destination = insertionIndex(participant);
            if(destination > row)
                --destination;
            if(destination != row) {
                if(!beginMoveRows({}, row, row, {}, destination > row ? destination + 1 : destination)) {
                    LOG_WARN("discord: could not reorder a renamed participant");
                    return;
                }
                m_participants.move(row, destination);
                endMoveRows();
                row = destination;
            }
        }
        updateParticipant(row, std::move(participant));
    } else {
        const int nextRow = insertionIndex(participant);
        beginInsertRows({}, nextRow, nextRow);
        m_participants.insert(nextRow, std::move(participant));
        endInsertRows();
    }
}

void DiscordParticipantModel::removeParticipant(const QString& userId) {
    const int row = participantIndex(userId);
    if(row < 0)
        return;
    beginRemoveRows({}, row, row);
    m_participants.removeAt(row);
    endRemoveRows();
}

void DiscordParticipantModel::setSpeaking(const QString& userId, bool speaking) {
    const int row = participantIndex(userId);
    if(row < 0)
        return;
    auto& participant = m_participants[row];
    speaking = speaking && !participant.muted() && !participant.deafened;
    if(participant.speaking == speaking)
        return;
    participant.speaking = speaking;
    emit dataChanged(index(row), index(row), {SpeakingRole});
}

void DiscordParticipantModel::setLocallyMuted(const QString& userId, bool muted) {
    const int row = participantIndex(userId);
    if(row < 0)
        return;
    auto participant = m_participants[row];
    participant.locallyMuted = muted;
    upsertParticipant(std::move(participant));
}

bool DiscordParticipantModel::contains(const QString& userId) const {
    return participantIndex(userId) >= 0;
}

DiscordVoiceController::DiscordVoiceController(QObject* parent) : QObject(parent) {
    m_socket = new QLocalSocket(this);
    m_network = new QNetworkAccessManager(this);
    m_retryTimer.setInterval(kReconnectMs);
    m_retryTimer.setSingleShot(true);
    m_timeoutTimer.setInterval(kCommandTimeoutMs);
    m_timeoutTimer.setSingleShot(true);
    m_controlTimer.setInterval(kCommandTimeoutMs);
    m_controlTimer.setSingleShot(true);

    connect(&m_controlTimer, &QTimer::timeout, this, [this] {
        finishVoiceAction();
        setControlError(tr("Discord did not confirm the voice action. Check Discord before trying again."));
        sendCommand(QStringLiteral("GET_VOICE_SETTINGS"));
        sendSelectedVoiceChannelRequest();
    });
    connect(&m_retryTimer, &QTimer::timeout, this, &DiscordVoiceController::connectToDiscord);
    connect(&m_timeoutTimer, &QTimer::timeout, this, [this] {
        if(!m_enabled || m_stage == Stage::Ready || m_stage == Stage::Idle)
            return;
        LOG_WARN("discord: RPC operation timed out");
        if(m_requestVoiceControls && !m_tokens.accessToken.isEmpty()) {
            blockAuthorization(tr("Discord voice control authorization timed out."));
            return;
        }
        m_socket->abort();
        setStatus(tr("Discord did not respond. Reconnecting."));
        m_retryTimer.start();
    });
    connect(m_socket, &QLocalSocket::connected, this, [this] {
        LOG_INFO("discord: connected to RPC pipe {}", m_pipeIndex);
        m_receiveBuffer.clear();
        m_pendingCommands.clear();
        m_stage = Stage::Handshaking;
        setStatus(tr("Connecting to Discord."));
        const QJsonObject handshake{{QStringLiteral("v"), 1}, {QStringLiteral("client_id"), kClientId}};
        if(!sendFrame(kHandshakeOpcode, QJsonDocument(handshake).toJson(QJsonDocument::Compact)))
            return;
        m_timeoutTimer.start(kCommandTimeoutMs);
    });
    connect(m_socket, &QLocalSocket::readyRead, this, &DiscordVoiceController::handleReadyRead);
    connect(m_socket, &QLocalSocket::disconnected, this, [this] {
        m_timeoutTimer.stop();
        m_stage = Stage::Idle;
        m_pendingCommands.clear();
        m_receiveBuffer.clear();
        m_voiceControlsAuthorized = false;
        m_requestVoiceControls = false;
        m_voiceSettingsKnown = false;
        m_currentUserId.clear();
        clearChannel();
        m_subscribedChannelId.clear();
        if(!m_enabled || m_authorizationBlocked)
            return;
        setStatus(tr("Discord disconnected. Reconnecting."));
        m_retryTimer.start();
    });
    connect(m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if(!m_enabled || m_authorizationBlocked)
            return;
        if(m_stage == Stage::Connecting) {
            LOG_DEBUG("discord: pipe {} unavailable: {}", m_pipeIndex, m_socket->errorString().toStdString());
            ++m_pipeIndex;
            QTimer::singleShot(0, this, &DiscordVoiceController::tryNextPipe);
            return;
        }
        LOG_WARN("discord: RPC socket error: {}", m_socket->errorString().toStdString());
        if(m_socket->state() == QLocalSocket::UnconnectedState) {
            m_timeoutTimer.stop();
            m_stage = Stage::Idle;
            setStatus(tr("Discord disconnected. Reconnecting."));
            m_retryTimer.start();
        }
    });
}

bool DiscordVoiceController::configured() const {
#ifdef Q_OS_WIN
    return !kClientId.isEmpty() && !kRedirectUri.isEmpty();
#else
    return false;
#endif
}

bool DiscordVoiceController::connected() const {
    return m_stage == Stage::Ready;
}

bool DiscordVoiceController::connectionBusy() const {
    return m_enabled && m_stage != Stage::Idle && m_stage != Stage::Ready;
}

bool DiscordVoiceController::authorized() const {
    return !m_tokens.accessToken.isEmpty() && !m_tokens.refreshToken.isEmpty();
}

bool DiscordVoiceController::channelActive() const {
    return !m_channel.id.isEmpty();
}

QString DiscordVoiceController::channelName() const {
    return m_channel.name;
}

QString DiscordVoiceController::guildName() const {
    return m_guildName;
}

QString DiscordVoiceController::status() const {
    return m_status;
}

QAbstractItemModel* DiscordVoiceController::participants() {
    return &m_participants;
}

bool DiscordVoiceController::voiceControlsAuthorized() const { return m_voiceControlsAuthorized; }
bool DiscordVoiceController::canControlVoice() const {
    return m_enabled && connected() && channelActive() && m_voiceControlsAuthorized && m_controlNonce.isEmpty();
}
bool DiscordVoiceController::voiceSettingsKnown() const { return m_voiceSettingsKnown; }
bool DiscordVoiceController::selfMuted() const { return m_selfMuted; }
bool DiscordVoiceController::selfDeafened() const { return m_selfDeafened; }
QString DiscordVoiceController::currentUserId() const { return m_currentUserId; }
QString DiscordVoiceController::controlError() const { return m_controlError; }

void DiscordVoiceController::authorizeVoiceControls() {
    if(!m_enabled || !connected() || m_voiceControlsAuthorized) {
        setControlError(tr("Connect to Discord before enabling voice controls."));
        return;
    }
    m_controlError.clear();
    m_requestVoiceControls = true;
    restartRpcSession();
}

void DiscordVoiceController::reconnect() {
    if(!m_enabled)
        return;
    setEnabled(false);
    setEnabled(true);
}

void DiscordVoiceController::restartRpcSession() {
    const QString serverName = m_socket->serverName();
    const bool requestVoiceControls = m_requestVoiceControls;
    // AUTHORIZE and AUTHENTICATE belong to a fresh RPC session.
    m_socket->abort();
    m_requestVoiceControls = requestVoiceControls;
    m_retryTimer.stop();
    if(serverName.isEmpty()) {
        connectToDiscord();
        return;
    }
    setConnecting();
    m_socket->connectToServer(serverName, QIODevice::ReadWrite);
}

void DiscordVoiceController::setConnecting() {
    m_stage = Stage::Connecting;
    const QString previousStatus = m_status;
    setStatus(tr("Connecting to Discord."));
    if(m_status == previousStatus)
        emit changed();
}

void DiscordVoiceController::leaveVoiceChannel() {
    startVoiceAction(QStringLiteral("SELECT_VOICE_CHANNEL"), {{QStringLiteral("channel_id"), QJsonValue::Null}});
}

void DiscordVoiceController::setSelfMuted(bool muted) {
    if(!m_voiceSettingsKnown) {
        setControlError(tr("Discord voice settings are not available yet."));
        return;
    }
    QJsonObject args{{QStringLiteral("mute"), muted}};
    if(!muted)
        args.insert(QStringLiteral("deaf"), m_selfDeafened);
    startVoiceAction(QStringLiteral("SET_VOICE_SETTINGS"), args);
}

void DiscordVoiceController::setSelfDeafened(bool deafened) {
    if(!m_voiceSettingsKnown) {
        setControlError(tr("Discord voice settings are not available yet."));
        return;
    }
    QJsonObject args{{QStringLiteral("deaf"), deafened}};
    if(!deafened)
        args.insert(QStringLiteral("mute"), m_selfMuted);
    startVoiceAction(QStringLiteral("SET_VOICE_SETTINGS"), args);
}

void DiscordVoiceController::unmuteAndUndeafen() {
    if(!m_voiceSettingsKnown || !m_selfMuted || !m_selfDeafened) {
        setControlError(tr("Mute and deafen must both be on to use this action."));
        return;
    }
    startVoiceAction(QStringLiteral("SET_VOICE_SETTINGS"),
                     {{QStringLiteral("mute"), false}, {QStringLiteral("deaf"), false}});
}

void DiscordVoiceController::setParticipantMuted(const QString& userId, bool muted) {
    if(m_currentUserId.isEmpty() || userId == m_currentUserId || !m_participants.contains(userId)) {
        setControlError(tr("This participant is no longer available for local mute."));
        return;
    }
    startVoiceAction(QStringLiteral("SET_USER_VOICE_SETTINGS"),
                     {{QStringLiteral("user_id"), userId}, {QStringLiteral("mute"), muted}});
}

void DiscordVoiceController::startVoiceAction(const QString& command, const QJsonObject& args) {
    if(!canControlVoice()) {
        setControlError(tr("Voice controls require authorization, an active channel, and no pending action."));
        return;
    }
    m_controlError.clear();
    m_controlNonce = sendCommand(command, args);
    if(m_controlNonce.isEmpty()) {
        setControlError(tr("Could not send the voice action to Discord."));
        return;
    }
    m_pendingCommands[m_controlNonce].userId = args.value(QStringLiteral("user_id")).toString();
    if(command == QStringLiteral("SET_VOICE_SETTINGS"))
        m_pendingCommands[m_controlNonce].voiceSettings = args;
    m_controlTimer.start();
    emit changed();
}

void DiscordVoiceController::finishVoiceAction() {
    m_controlTimer.stop();
    if(m_controlNonce.isEmpty())
        return;
    m_pendingCommands.remove(m_controlNonce);
    m_controlNonce.clear();
    emit changed();
}

void DiscordVoiceController::setControlError(const QString& message) {
    LOG_WARN("discord: {}", message.toStdString());
    m_controlError = message;
    emit changed();
    emit controlErrorOccurred(message);
}

bool DiscordVoiceController::applyVoiceSettings(const QJsonObject& data) {
    if(!data.value(QStringLiteral("mute")).isBool() || !data.value(QStringLiteral("deaf")).isBool()) {
        setControlError(tr("Discord returned invalid voice settings."));
        return false;
    }
    const bool muted = data.value(QStringLiteral("mute")).toBool();
    const bool deafened = data.value(QStringLiteral("deaf")).toBool();
    if(!m_voiceSettingsKnown || m_selfMuted != muted || m_selfDeafened != deafened) {
        m_selfMuted = muted;
        m_selfDeafened = deafened;
        m_voiceSettingsKnown = true;
        emit changed();
    }
    return true;
}

void DiscordVoiceController::setEnabled(bool enabled) {
    if(m_enabled == enabled)
        return;
    m_enabled = enabled;
    m_authorizationBlocked = false;
    m_authorizationAttempted = false;
    m_authRefreshAttempted = false;
    m_tokenRetryStep = 0;
    m_retryTimer.stop();
    m_retryTimer.setInterval(kReconnectMs);
    m_timeoutTimer.stop();
    if(!enabled) {
        stopConnection();
        setStatus(QString());
        return;
    }
    if(!configured()) {
        setStatus(tr("Discord RPC is not configured for this build."));
        return;
    }

    m_tokens = {};
    readTokens(&m_tokens);
    connectToDiscord();
}

void DiscordVoiceController::forgetAuthorization() {
    deleteTokens();
    m_authorizationBlocked = true;
    stopConnection();
    setStatus(tr("Discord authorization removed."));
}

void DiscordVoiceController::stopConnection() {
    cancelTokenRequest();
    m_codeVerifier.clear();
    m_tokens = {};
    m_subscribedChannelId.clear();
    m_pendingCommands.clear();
    m_receiveBuffer.clear();
    m_timeoutTimer.stop();
    m_retryTimer.stop();
    m_stage = Stage::Idle;
    m_voiceControlsAuthorized = false;
    m_requestVoiceControls = false;
    m_voiceSettingsKnown = false;
    m_currentUserId.clear();
    m_controlError.clear();
    m_socket->abort();
    clearChannel();
}

void DiscordVoiceController::connectToDiscord() {
    if(!m_enabled || m_authorizationBlocked || m_tokenReply || !configured())
        return;
    m_retryTimer.stop();
    m_pipeIndex = 0;
    tryNextPipe();
}

void DiscordVoiceController::tryNextPipe() {
    if(!m_enabled || m_authorizationBlocked || !configured())
        return;
    if(m_pipeIndex >= kPipeCount) {
        m_stage = Stage::Idle;
        setStatus(tr("Open Discord desktop to show your voice channel."));
        m_retryTimer.start();
        return;
    }

    m_socket->abort();
    m_retryTimer.stop();
    setConnecting();
    m_socket->connectToServer(QStringLiteral("discord-ipc-%1").arg(m_pipeIndex), QIODevice::ReadWrite);
}

void DiscordVoiceController::handleReadyRead() {
    m_receiveBuffer.append(m_socket->readAll());
    while(!m_receiveBuffer.isEmpty()) {
        mf::DiscordRpcFrame frame;
        QString error;
        const auto result = mf::takeDiscordRpcFrame(&m_receiveBuffer, &frame, &error);
        if(result == mf::DiscordRpcReadResult::Incomplete)
            return;
        if(result == mf::DiscordRpcReadResult::Invalid) {
            LOG_WARN("discord: invalid RPC frame: {}", error.toStdString());
            m_socket->abort();
            return;
        }
        handleFrame(frame);
    }
}

void DiscordVoiceController::handleFrame(const mf::DiscordRpcFrame& frame) {
    if(frame.opcode == kPingOpcode) {
        sendFrame(kPongOpcode, frame.payload);
        return;
    }
    if(frame.opcode == kCloseOpcode) {
        LOG_INFO("discord: RPC server closed the connection");
        m_socket->abort();
        return;
    }
    if(frame.opcode != kFrameOpcode) {
        LOG_WARN("discord: unexpected RPC opcode {}", frame.opcode);
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(frame.payload);
    if(!document.isObject()) {
        LOG_WARN("discord: RPC returned malformed JSON");
        m_socket->abort();
        return;
    }
    handlePayload(document.object());
}

void DiscordVoiceController::handlePayload(const QJsonObject& payload) {
    const QString event = payload.value(QStringLiteral("evt")).toString();
    const QJsonObject data = payload.value(QStringLiteral("data")).toObject();
    if(payload.value(QStringLiteral("cmd")).toString() == QStringLiteral("DISPATCH")) {
        if(event == QStringLiteral("VOICE_SETTINGS_UPDATE") && m_stage == Stage::Ready) {
            applyVoiceSettings(data);
            return;
        }
        if(event == QStringLiteral("VOICE_CHANNEL_SELECT") && m_stage == Stage::Ready) {
            subscribeToChannel({});
            clearChannel();
            sendSelectedVoiceChannelRequest();
            return;
        }
        if(kVoiceEvents.contains(event)) {
            handleVoiceEvent(event, data);
            return;
        }
    }
    if(event == QStringLiteral("READY") && m_stage == Stage::Handshaking) {
        m_timeoutTimer.stop();
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        if(!m_requestVoiceControls && !m_tokens.refreshToken.isEmpty() && m_tokens.expiresAt <= now + 60) {
            refreshToken();
        } else if(!m_requestVoiceControls && !m_tokens.accessToken.isEmpty() && m_tokens.expiresAt > now) {
            authenticate();
        } else {
            beginAuthorization();
        }
        return;
    }
    const QString nonce = payload.value(QStringLiteral("nonce")).toString();
    if(nonce.isEmpty())
        return;
    const PendingCommand pending = m_pendingCommands.take(nonce);
    const QString command = pending.command;
    if(command.isEmpty())
        return;
    if(nonce == m_controlNonce) {
        finishVoiceAction();
        if(pending.channelGeneration != m_channelGeneration)
            return;
        if(event == QStringLiteral("ERROR")) {
            LOG_WARN("discord: voice action {} failed with code {}", command.toStdString(),
                     data.value(QStringLiteral("code")).toInt());
            setControlError(tr("Discord rejected the voice action. Check its permissions and try again."));
        } else if(command == QStringLiteral("SET_VOICE_SETTINGS")) {
            if(applyVoiceSettings(data)) {
                for(auto it = pending.voiceSettings.constBegin(); it != pending.voiceSettings.constEnd(); ++it) {
                    if(data.value(it.key()) != it.value()) {
                        setControlError(tr("Discord did not keep the requested mute and deafen states. The menu shows Discord's current state."));
                        break;
                    }
                }
            }
        } else if(command == QStringLiteral("SET_USER_VOICE_SETTINGS")) {
            if(data.value(QStringLiteral("user_id")).toString() != pending.userId
               || !data.value(QStringLiteral("mute")).isBool()) {
                setControlError(tr("Discord returned invalid voice settings."));
            } else {
                m_participants.setLocallyMuted(pending.userId, data.value(QStringLiteral("mute")).toBool());
            }
        } else if(payload.value(QStringLiteral("data")).isNull()) {
            subscribeToChannel({});
            clearChannel();
        } else {
            setControlError(tr("Discord did not confirm leaving the voice channel."));
            sendSelectedVoiceChannelRequest();
        }
        return;
    }
    if((command == QStringLiteral("GET_SELECTED_VOICE_CHANNEL") || command == QStringLiteral("GET_GUILD"))
       && pending.channelGeneration != m_channelGeneration)
        return;
    if(event == QStringLiteral("ERROR")) {
        handleError(payload, command);
        return;
    }

    if(command == QStringLiteral("AUTHORIZE")) {
        const QString code = data.value(QStringLiteral("code")).toString();
        if(code.isEmpty()) {
            blockAuthorization(tr("Discord authorization did not return a code."));
            return;
        }
        QUrlQuery fields;
        fields.addQueryItem(QStringLiteral("client_id"), kClientId);
        fields.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
        fields.addQueryItem(QStringLiteral("code"), code);
        fields.addQueryItem(QStringLiteral("redirect_uri"), kRedirectUri);
        fields.addQueryItem(QStringLiteral("code_verifier"), m_codeVerifier);
        requestToken(fields, false);
    } else if(command == QStringLiteral("AUTHENTICATE")) {
        m_timeoutTimer.stop();
        const QJsonArray scopes = data.value(QStringLiteral("scopes")).toArray();
        if(!std::all_of(kRequiredScopes.cbegin(), kRequiredScopes.cend(),
                       [&scopes](const auto& scope) { return scopes.contains(scope); })) {
            if(m_authorizationAttempted) {
                blockAuthorization(tr("Discord did not grant the required voice permissions."));
            } else {
                LOG_INFO("discord: requesting missing voice permissions");
                m_tokens = {};
                restartRpcSession();
            }
            return;
        }
        m_stage = Stage::Ready;
        m_currentUserId = data.value(QStringLiteral("user")).toObject().value(QStringLiteral("id")).toString();
        m_voiceControlsAuthorized = scopes.contains(kVoiceWriteScope);
        const bool controlsDenied = m_requestVoiceControls && !m_voiceControlsAuthorized;
        m_requestVoiceControls = false;
        m_authorizationBlocked = false;
        m_authorizationAttempted = false;
        m_authRefreshAttempted = false;
        setStatus(tr("Connected to Discord."));
        sendCommand(QStringLiteral("SUBSCRIBE"), {}, QStringLiteral("VOICE_CHANNEL_SELECT"));
        sendCommand(QStringLiteral("SUBSCRIBE"), {}, QStringLiteral("VOICE_SETTINGS_UPDATE"));
        sendCommand(QStringLiteral("GET_VOICE_SETTINGS"));
        sendSelectedVoiceChannelRequest();
        if(controlsDenied)
            setControlError(tr("Discord did not grant voice control permission. The widget remains read-only."));
        emit changed();
    } else if(command == QStringLiteral("GET_VOICE_SETTINGS")) {
        applyVoiceSettings(data);
    } else if(command == QStringLiteral("GET_SELECTED_VOICE_CHANNEL")) {
        mf::DiscordVoiceChannel channel;
        QString error;
        if(!mf::parseDiscordVoiceChannel(payload.value(QStringLiteral("data")), &channel, &error)) {
            LOG_WARN("discord: invalid selected voice channel: {}", error.toStdString());
            clearChannel();
            return;
        }
        const bool sameChannel = !channel.id.isEmpty() && channel.id == m_channel.id;
        m_participants.setParticipants(std::exchange(channel.participants, {}), sameChannel);
        m_channel = std::move(channel);
        m_guildName.clear();
        subscribeToChannel(m_channel.id);
        LOG_INFO("discord: selected channel active={}, participants={}", channelActive(), m_participants.rowCount());
        emit changed();
        if(!m_channel.guildId.isEmpty())
            sendCommand(QStringLiteral("GET_GUILD"), {{QStringLiteral("guild_id"), m_channel.guildId}});
    } else if(command == QStringLiteral("GET_GUILD")) {
        if(data.value(QStringLiteral("id")).toString() == m_channel.guildId) {
            m_guildName = data.value(QStringLiteral("name")).toString();
            emit changed();
        }
    }
}

void DiscordVoiceController::subscribeToChannel(const QString& channelId) {
    if(m_subscribedChannelId == channelId)
        return;
    if(m_stage == Stage::Ready) {
        for(const auto& event : kVoiceEvents) {
            if(!m_subscribedChannelId.isEmpty())
                sendCommand(QStringLiteral("UNSUBSCRIBE"),
                            {{QStringLiteral("channel_id"), m_subscribedChannelId}}, event);
            if(!channelId.isEmpty())
                sendCommand(QStringLiteral("SUBSCRIBE"), {{QStringLiteral("channel_id"), channelId}}, event);
        }
    }
    m_subscribedChannelId = channelId;
}

void DiscordVoiceController::handleVoiceEvent(const QString& event, const QJsonObject& data) {
    if(m_stage != Stage::Ready || m_channel.id.isEmpty())
        return;
    const QString channelId = data.value(QStringLiteral("channel_id")).toString();
    if(!channelId.isEmpty() && channelId != m_channel.id)
        return;
    QString userId = data.value(QStringLiteral("user_id")).toString();
    if(userId.isEmpty())
        userId = data.value(QStringLiteral("user")).toObject().value(QStringLiteral("id")).toString();
    if(event == QStringLiteral("SPEAKING_START") || event == QStringLiteral("SPEAKING_STOP")) {
        m_participants.setSpeaking(userId, event == QStringLiteral("SPEAKING_START"));
    } else if(event == QStringLiteral("VOICE_STATE_DELETE")) {
        if(userId.isEmpty()) {
            LOG_WARN("discord: participant removal has no user ID");
            return;
        }
        m_participants.removeParticipant(userId);
    } else {
        mf::DiscordVoiceParticipant participant;
        QString error;
        if(!mf::parseDiscordVoiceParticipant(data, &participant, &error)) {
            LOG_WARN("discord: invalid voice participant: {}", error.toStdString());
            return;
        }
        m_participants.upsertParticipant(std::move(participant));
    }
}

void DiscordVoiceController::handleError(const QJsonObject& payload, const QString& command) {
    const QJsonObject data = payload.value(QStringLiteral("data")).toObject();
    const int code = data.value(QStringLiteral("code")).toInt();
    LOG_WARN("discord: RPC command {} failed with code {}", command.toStdString(), code);
    if(command == QStringLiteral("AUTHENTICATE") && (code == 4006 || code == 4009)
       && !m_tokens.refreshToken.isEmpty() && !m_authRefreshAttempted) {
        m_timeoutTimer.stop();
        m_authRefreshAttempted = true;
        m_tokens.expiresAt = 0;
        LOG_INFO("discord: refreshing authorization after authentication failure {}", code);
        refreshToken();
        return;
    }
    if(command == QStringLiteral("AUTHORIZE")) {
        blockAuthorization(tr("Discord authorization was declined or is not available for this app."));
        return;
    }
    if(command == QStringLiteral("AUTHENTICATE")) {
        m_stage = Stage::Idle;
        blockAuthorization(tr("Discord authentication failed (code %1). Reconnect to try again.").arg(code));
        return;
    }
    setStatus(tr("Discord could not provide voice channel information."));
}

void DiscordVoiceController::beginAuthorization() {
    if(!m_enabled || m_authorizationBlocked)
        return;
    m_authorizationAttempted = true;
    m_codeVerifier = QString::fromLatin1(randomVerifier());
    const QByteArray challenge = QCryptographicHash::hash(m_codeVerifier.toLatin1(), QCryptographicHash::Sha256)
                                     .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    QJsonArray scopes = kRequiredScopes;
    if(m_requestVoiceControls)
        scopes.append(kVoiceWriteScope);
    const QJsonObject args{{QStringLiteral("client_id"), kClientId},
                           {QStringLiteral("scopes"), scopes},
                           {QStringLiteral("prompt"), QStringLiteral("consent")},
                           {QStringLiteral("code_challenge"), QString::fromLatin1(challenge)},
                           {QStringLiteral("code_challenge_method"), QStringLiteral("S256")}};
    m_stage = Stage::Authorizing;
    setStatus(tr("Approve MediaFlyouts in Discord."));
    sendCommand(QStringLiteral("AUTHORIZE"), args);
    m_timeoutTimer.start(120000);
}

void DiscordVoiceController::authenticate() {
    if(m_tokens.accessToken.isEmpty()) {
        beginAuthorization();
        return;
    }
    m_stage = Stage::Authenticating;
    setStatus(tr("Authenticating with Discord."));
    sendCommand(QStringLiteral("AUTHENTICATE"),
                QJsonObject{{QStringLiteral("access_token"), m_tokens.accessToken}});
    m_timeoutTimer.start(kCommandTimeoutMs);
}

void DiscordVoiceController::blockAuthorization(const QString& status) {
    LOG_WARN("discord: {}", status.toStdString());
    if(m_requestVoiceControls && !m_tokens.accessToken.isEmpty()) {
        m_requestVoiceControls = false;
        m_timeoutTimer.stop();
        m_codeVerifier.clear();
        setControlError(status);
        restartRpcSession();
        return;
    }
    m_authorizationBlocked = true;
    m_stage = Stage::Idle;
    m_timeoutTimer.stop();
    m_retryTimer.stop();
    m_codeVerifier.clear();
    clearChannel();
    setStatus(status);
}

void DiscordVoiceController::refreshToken() {
    QUrlQuery fields;
    fields.addQueryItem(QStringLiteral("client_id"), kClientId);
    fields.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    fields.addQueryItem(QStringLiteral("refresh_token"), m_tokens.refreshToken);
    requestToken(fields, true);
}

void DiscordVoiceController::requestToken(const QUrlQuery& fields, bool refreshing) {
    m_timeoutTimer.stop();
    cancelTokenRequest();
    m_stage = refreshing ? Stage::RefreshingToken : Stage::ExchangingToken;
    setStatus(refreshing ? tr("Refreshing Discord authorization.") : tr("Completing Discord authorization."));
    QNetworkRequest request(QUrl(QStringLiteral("https://discord.com/api/oauth2/token")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    request.setTransferTimeout(kCommandTimeoutMs);
    QByteArray form = fields.toString(QUrl::FullyEncoded).toUtf8();
    form.replace("+", "%2B");
    m_tokenReply = m_network->post(request, form);
    connect(m_tokenReply, &QNetworkReply::finished, this, [this, reply = m_tokenReply, refreshing] {
        reply->deleteLater();
        if(reply != m_tokenReply)
            return;
        m_tokenReply = nullptr;
        const QByteArray response = reply->readAll();
        const auto networkError = reply->error();
        const QString networkErrorText = reply->errorString();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

        const QJsonDocument document = QJsonDocument::fromJson(response);
        const QJsonObject object = document.object();
        const QString accessToken = object.value(QStringLiteral("access_token")).toString();
        const QString refreshToken = object.value(QStringLiteral("refresh_token")).toString();
        const qint64 expiresIn = object.value(QStringLiteral("expires_in")).toVariant().toLongLong();
        if(networkError != QNetworkReply::NoError || accessToken.isEmpty() || expiresIn <= 0) {
            LOG_WARN("discord: token exchange failed: {}", networkErrorText.toStdString());
            const bool invalidGrant = httpStatus == 400
                && object.value(QStringLiteral("error")).toString() == QStringLiteral("invalid_grant");
            if(refreshing && invalidGrant) {
                deleteTokens();
                m_tokens = {};
                m_tokenRetryStep = 0;
                m_retryTimer.setInterval(kReconnectMs);
                if(m_socket->state() == QLocalSocket::ConnectedState)
                    beginAuthorization();
                else
                    connectToDiscord();
            } else if(refreshing) {
                m_stage = Stage::Idle;
                m_socket->abort();
                const int step = m_tokenRetryStep;
                m_tokenRetryStep = qMin(step + 1, static_cast<int>(std::size(kTokenRetrySeconds)) - 1);
                const int delaySeconds = kTokenRetrySeconds[step];
                LOG_WARN("discord: keeping refresh grant after HTTP {} failure; retry in {} seconds", httpStatus, delaySeconds);
                setStatus(tr("Discord authorization could not be refreshed. Retrying."));
                m_retryTimer.start(delaySeconds * 1000);
            } else {
                blockAuthorization(tr("Discord authorization could not be completed."));
            }
            return;
        }

        m_tokenRetryStep = 0;
        m_retryTimer.setInterval(kReconnectMs);
        if(!refreshing)
            m_authRefreshAttempted = false;
        m_tokens.accessToken = accessToken;
        if(!refreshToken.isEmpty())
            m_tokens.refreshToken = refreshToken;
        m_tokens.expiresAt = QDateTime::currentSecsSinceEpoch() + expiresIn;
        if(m_tokens.refreshToken.isEmpty()) {
            blockAuthorization(tr("Discord did not provide a refresh token."));
            return;
        }
#ifdef Q_OS_WIN
        if(!writeTokens(m_tokens)) {
            blockAuthorization(tr("Discord authorization could not be saved securely."));
            return;
        }
#else
        blockAuthorization(tr("Discord voice channel integration is available only on Windows."));
        return;
#endif
        if(m_socket->state() != QLocalSocket::ConnectedState)
            connectToDiscord();
        else
            authenticate();
    });
}

void DiscordVoiceController::cancelTokenRequest() {
    if(m_tokenReply) {
        QNetworkReply* reply = m_tokenReply;
        m_tokenReply = nullptr;
        reply->abort();
        reply->deleteLater();
    }
}

void DiscordVoiceController::sendSelectedVoiceChannelRequest() {
    if(m_stage == Stage::Ready)
        sendCommand(QStringLiteral("GET_SELECTED_VOICE_CHANNEL"));
}

QString DiscordVoiceController::sendCommand(const QString& command, const QJsonObject& args, const QString& event) {
    const QString nonce = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QJsonObject payload{{QStringLiteral("cmd"), command}, {QStringLiteral("nonce"), nonce},
                        {QStringLiteral("args"), args}};
    if(!event.isEmpty())
        payload.insert(QStringLiteral("evt"), event);
    m_pendingCommands.insert(nonce, {command, m_channelGeneration});
    if(!sendFrame(kFrameOpcode, QJsonDocument(payload).toJson(QJsonDocument::Compact))) {
        m_pendingCommands.remove(nonce);
        return {};
    }
    return nonce;
}

bool DiscordVoiceController::sendFrame(quint32 opcode, const QByteArray& payload) {
    if(!m_socket || m_socket->state() != QLocalSocket::ConnectedState)
        return false;
    const QByteArray frame = mf::discordRpcFrame(opcode, payload);
    if(frame.isEmpty() || m_socket->write(frame) != frame.size()) {
        LOG_WARN("discord: could not write RPC frame");
        m_socket->abort();
        return false;
    }
    return true;
}

void DiscordVoiceController::setStatus(const QString& status) {
    if(m_status == status)
        return;
    m_status = status;
    emit changed();
}

void DiscordVoiceController::clearChannel() {
    ++m_channelGeneration;
    finishVoiceAction();
    if(m_channel.id.isEmpty() && m_guildName.isEmpty())
        return;
    m_channel = {};
    m_participants.setParticipants({});
    m_guildName.clear();
    emit changed();
}

bool DiscordVoiceController::readTokens(Tokens* tokens) const {
#ifdef Q_OS_WIN
    if(!tokens)
        return false;
    PCREDENTIALW credential = nullptr;
    const std::wstring target = m_credentialTarget.toStdWString();
    if(!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &credential)) {
        if(GetLastError() != ERROR_NOT_FOUND)
            LOG_WARN("discord: could not read saved authorization (err={})", GetLastError());
        return false;
    }

    const QByteArray json(reinterpret_cast<const char*>(credential->CredentialBlob),
                          static_cast<qsizetype>(credential->CredentialBlobSize));
    CredFree(credential);
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if(!document.isObject()) {
        LOG_WARN("discord: saved authorization is malformed");
        return false;
    }

    const QJsonObject object = document.object();
    Tokens value;
    value.accessToken = object.value(QStringLiteral("accessToken")).toString();
    value.refreshToken = object.value(QStringLiteral("refreshToken")).toString();
    value.expiresAt = object.value(QStringLiteral("expiresAt")).toVariant().toLongLong();
    if(value.accessToken.isEmpty() || value.refreshToken.isEmpty() || value.expiresAt <= 0) {
        LOG_WARN("discord: saved authorization is incomplete");
        return false;
    }
    *tokens = value;
    return true;
#else
    Q_UNUSED(tokens)
    return false;
#endif
}

bool DiscordVoiceController::writeTokens(const Tokens& tokens) const {
#ifdef Q_OS_WIN
    const QJsonObject object{{QStringLiteral("accessToken"), tokens.accessToken},
                             {QStringLiteral("refreshToken"), tokens.refreshToken},
                             {QStringLiteral("expiresAt"), tokens.expiresAt}};
    const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if(json.isEmpty() || json.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) {
        LOG_WARN("discord: saved authorization exceeds the credential store limit");
        return false;
    }

    CREDENTIALW credential{};
    const std::wstring target = m_credentialTarget.toStdWString();
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR>(target.c_str());
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credential.CredentialBlobSize = static_cast<DWORD>(json.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(json.constData()));
    if(!CredWriteW(&credential, 0)) {
        LOG_WARN("discord: could not securely save authorization (err={})", GetLastError());
        return false;
    }
    return true;
#else
    Q_UNUSED(tokens)
    return false;
#endif
}

void DiscordVoiceController::deleteTokens() const {
#ifdef Q_OS_WIN
    const std::wstring target = m_credentialTarget.toStdWString();
    if(!CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) && GetLastError() != ERROR_NOT_FOUND)
        LOG_WARN("discord: could not remove saved authorization (err={})", GetLastError());
#endif
}
