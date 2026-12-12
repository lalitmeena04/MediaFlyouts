#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QAbstractListModel>
#include <QCollator>

#include "DiscordRpcProtocol.h"

class QLocalSocket;
class QNetworkAccessManager;
class QNetworkReply;
class QUrlQuery;

class DiscordParticipantModel : public QAbstractListModel {
        Q_OBJECT
    public:
        enum Role { UserIdRole = Qt::UserRole + 1, NameRole, AvatarUrlRole, MutedRole, DeafenedRole, SpeakingRole,
                    LocallyMutedRole };
        explicit DiscordParticipantModel(QObject* parent = nullptr);
        int rowCount(const QModelIndex& parent = {}) const override;
        QVariant data(const QModelIndex& index, int role) const override;
        QHash<int, QByteArray> roleNames() const override;
        void setParticipants(QVector<mf::DiscordVoiceParticipant> participants, bool preserveSpeaking = false);
        void upsertParticipant(mf::DiscordVoiceParticipant participant);
        void removeParticipant(const QString& userId);
        void setSpeaking(const QString& userId, bool speaking);
        void setLocallyMuted(const QString& userId, bool muted);
        bool contains(const QString& userId) const;

    private:
        int participantIndex(const QString& userId) const;
        int insertionIndex(const mf::DiscordVoiceParticipant& participant) const;
        bool lessThan(const mf::DiscordVoiceParticipant& left, const mf::DiscordVoiceParticipant& right) const;
        void updateParticipant(int row, mf::DiscordVoiceParticipant participant);
        QCollator m_collator;
        QVector<mf::DiscordVoiceParticipant> m_participants;
};

class DiscordVoiceController : public QObject {
        Q_OBJECT
        Q_PROPERTY(bool configured READ configured CONSTANT)
        Q_PROPERTY(bool connected READ connected NOTIFY changed)
        Q_PROPERTY(bool connectionBusy READ connectionBusy NOTIFY changed)
        Q_PROPERTY(bool authorized READ authorized NOTIFY changed)
        Q_PROPERTY(bool channelActive READ channelActive NOTIFY changed)
        Q_PROPERTY(QString channelName READ channelName NOTIFY changed)
        Q_PROPERTY(QString guildName READ guildName NOTIFY changed)
        Q_PROPERTY(QString status READ status NOTIFY changed)
        Q_PROPERTY(QAbstractItemModel* participants READ participants CONSTANT)
        Q_PROPERTY(bool voiceControlsAuthorized READ voiceControlsAuthorized NOTIFY changed)
        Q_PROPERTY(bool canControlVoice READ canControlVoice NOTIFY changed)
        Q_PROPERTY(bool voiceSettingsKnown READ voiceSettingsKnown NOTIFY changed)
        Q_PROPERTY(bool selfMuted READ selfMuted NOTIFY changed)
        Q_PROPERTY(bool selfDeafened READ selfDeafened NOTIFY changed)
        Q_PROPERTY(QString currentUserId READ currentUserId NOTIFY changed)
        Q_PROPERTY(QString controlError READ controlError NOTIFY changed)

    public:
        explicit DiscordVoiceController(QObject* parent = nullptr);

        bool configured() const;
        bool connected() const;
        bool connectionBusy() const;
        bool authorized() const;
        bool channelActive() const;
        QString channelName() const;
        QString guildName() const;
        QString status() const;
        QAbstractItemModel* participants();
        bool voiceControlsAuthorized() const;
        bool canControlVoice() const;
        bool voiceSettingsKnown() const;
        bool selfMuted() const;
        bool selfDeafened() const;
        QString currentUserId() const;
        QString controlError() const;

        void setEnabled(bool enabled);
        Q_INVOKABLE void forgetAuthorization();
        Q_INVOKABLE void authorizeVoiceControls();
        Q_INVOKABLE void reconnect();
        Q_INVOKABLE void leaveVoiceChannel();
        Q_INVOKABLE void setSelfMuted(bool muted);
        Q_INVOKABLE void setSelfDeafened(bool deafened);
        Q_INVOKABLE void unmuteAndUndeafen();
        Q_INVOKABLE void setParticipantMuted(const QString& userId, bool muted);

    signals:
        void changed();
        void controlErrorOccurred(const QString& message);

    private:
        friend class DiscordVoiceControllerTest;
        enum class Stage {
            Idle,
            Connecting,
            Handshaking,
            Authorizing,
            ExchangingToken,
            RefreshingToken,
            Authenticating,
            Ready
        };

        struct Tokens {
                QString accessToken;
                QString refreshToken;
                qint64 expiresAt = 0;
        };
        struct PendingCommand {
                QString command;
                quint64 channelGeneration = 0;
                QString userId;
                QJsonObject voiceSettings;
        };

        bool readTokens(Tokens* tokens) const;
        bool writeTokens(const Tokens& tokens) const;
        void deleteTokens() const;
        void connectToDiscord();
        void restartRpcSession();
        void setConnecting();
        void tryNextPipe();
        void handleReadyRead();
        void handleFrame(const mf::DiscordRpcFrame& frame);
        void handlePayload(const QJsonObject& payload);
        void handleError(const QJsonObject& payload, const QString& command);
        void beginAuthorization();
        void authenticate();
        void blockAuthorization(const QString& status);
        void stopConnection();
        void cancelTokenRequest();
        void requestToken(const QUrlQuery& fields, bool refreshing);
        void refreshToken();
        void sendSelectedVoiceChannelRequest();
        void subscribeToChannel(const QString& channelId);
        void handleVoiceEvent(const QString& event, const QJsonObject& data);
        bool applyVoiceSettings(const QJsonObject& data);
        void startVoiceAction(const QString& command, const QJsonObject& args);
        void finishVoiceAction();
        void setControlError(const QString& message);
        QString sendCommand(const QString& command, const QJsonObject& args = {}, const QString& event = {});
        bool sendFrame(quint32 opcode, const QByteArray& payload);
        void setStatus(const QString& status);
        void clearChannel();

        QLocalSocket* m_socket = nullptr;
        QNetworkAccessManager* m_network = nullptr;
        QNetworkReply* m_tokenReply = nullptr;
        QTimer m_retryTimer;
        QTimer m_timeoutTimer;
        QTimer m_controlTimer;
        QByteArray m_receiveBuffer;
        QHash<QString, PendingCommand> m_pendingCommands;
        Tokens m_tokens;
        mf::DiscordVoiceChannel m_channel;
        DiscordParticipantModel m_participants;
        QString m_guildName;
        QString m_status;
        QString m_codeVerifier;
        QString m_subscribedChannelId;
        QString m_currentUserId;
        QString m_controlNonce;
        QString m_controlError;
        QString m_credentialTarget = QStringLiteral("MediaFlyouts.DiscordRPC");
        quint64 m_channelGeneration = 0;
        Stage m_stage = Stage::Idle;
        int m_pipeIndex = 0;
        int m_tokenRetryStep = 0;
        bool m_enabled = false;
        bool m_authorizationBlocked = false;
        bool m_authorizationAttempted = false;
        bool m_authRefreshAttempted = false;
        bool m_requestVoiceControls = false;
        bool m_voiceControlsAuthorized = false;
        bool m_voiceSettingsKnown = false;
        bool m_selfMuted = false;
        bool m_selfDeafened = false;
};
