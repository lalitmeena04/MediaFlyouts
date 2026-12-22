#include <gtest/gtest.h>

#include <QVariant>
#include <QVariantMap>
#include <QCoreApplication>
#include <QSignalSpy>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTest>
#include <QUuid>
#include <QSet>
#include <QPersistentModelIndex>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QWindow>
#include <QXmlStreamReader>
#include <cstring>
#include <algorithm>

#include <windows.h>

#include <objbase.h>

#include "AudioCapture.h"
#include "BatteryProviders/WiredPeripheralProvider.h"
#include "BluetoothConnectionWatcher.h"
#include "DiscordVoiceController.h"
#include "HidChangeWatcher.h"
#include "MonitorMapper.h"
#include "PowerStatusController.h"
#include "StoreLicensing.h"
#include "TaskbarBackdrop.h"
#include "TaskbarInfo.h"
#include "VolumeMixer.h"
#include "WindowEffects.h"
#include "WindowsNotifications.h"
#include "WiredPeripheralRules.h"
#include "Win32Util.h"

namespace {

struct FakeComInterface {
    int* releaseCount;

    void Release() {
        ++*releaseCount;
        delete this;
    }
};

struct HiddenNativeWindow {
    HWND handle = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPED, 0, 0, 1, 1, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    ~HiddenNativeWindow() {
        if(handle)
            DestroyWindow(handle);
    }
};

class FakeDiscordReply : public QNetworkReply {
    public:
        FakeDiscordReply(const QNetworkRequest& request, QObject* parent) : QNetworkReply(parent) {
            setRequest(request);
            setUrl(request.url());
            open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        }
        void finish(int status, const QJsonObject& data, NetworkError error = NoError) {
            m_body = QJsonDocument(data).toJson(QJsonDocument::Compact);
            setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
            if(error != NoError)
                setError(error, QStringLiteral("Simulated token endpoint failure"));
            setFinished(true);
            emit readyRead();
            emit finished();
        }
        void abort() override {
            if(!isFinished())
                finish(0, {}, OperationCanceledError);
        }
        qint64 bytesAvailable() const override { return m_body.size() + QNetworkReply::bytesAvailable(); }

    protected:
        qint64 readData(char* data, qint64 maximum) override {
            const qint64 count = qMin<qint64>(maximum, m_body.size());
            if(count == 0)
                return -1;
            std::memcpy(data, m_body.constData(), static_cast<size_t>(count));
            m_body.remove(0, count);
            return count;
        }

    private:
        QByteArray m_body;
};

class FakeDiscordNetwork : public QNetworkAccessManager {
    public:
        using QNetworkAccessManager::QNetworkAccessManager;
        int requests = 0;
        QByteArray body;
        FakeDiscordReply* reply = nullptr;

    protected:
        QNetworkReply* createRequest(Operation, const QNetworkRequest& request, QIODevice* outgoing) override {
            ++requests;
            body = outgoing ? outgoing->readAll() : QByteArray();
            reply = new FakeDiscordReply(request, this);
            return reply;
        }
};

} // namespace

TEST(Win32ControllersTest, NotificationPayloadPreservesTextAndEscapesXml) {
    const QString title = QStringLiteral("Mouse & keyboard <low>");
    const QString message = QString::fromUtf8("Battery: 9% \xE2\x80\x94 \"charge\"");
    QXmlStreamReader xml(WindowsNotifications::toastXml(title, message));
    QStringList text;
    while(!xml.atEnd()) {
        xml.readNext();
        if(xml.isStartElement() && xml.name() == QLatin1String("text"))
            text.append(xml.readElementText());
    }
    ASSERT_FALSE(xml.hasError()) << xml.errorString().toStdString();
    ASSERT_EQ(text.size(), 2);
    EXPECT_EQ(text.at(0), title);
    EXPECT_EQ(text.at(1), message);
}

TEST(Win32ControllersTest, WindowRectToleratesNullWindow) {
    EXPECT_TRUE(mf::windowRect(nullptr).isNull());
}

TEST(Win32ControllersTest, DetectsWindowsAboveWithoutShowingThem) {
    HiddenNativeWindow first;
    ASSERT_NE(first.handle, nullptr) << GetLastError();
    HiddenNativeWindow second;
    ASSERT_NE(second.handle, nullptr) << GetLastError();
    const HWND a = first.handle;
    const HWND b = second.handle;
    ASSERT_TRUE(SetWindowPos(a, b, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE)) << GetLastError();
    EXPECT_TRUE(mf::windowIsAbove(b, a));
    EXPECT_FALSE(mf::windowIsAbove(a, b));
    EXPECT_FALSE(mf::windowIsAbove(nullptr, a));
    EXPECT_FALSE(mf::windowIsAbove(a, a));
}

TEST(Win32ControllersTest, ComPtrReleasesOwnedInterface) {
    int releaseCount = 0;
    {
        mf::ComPtr<FakeComInterface> pointer(new FakeComInterface{&releaseCount});
        EXPECT_NE(pointer.get(), nullptr);
    }
    EXPECT_EQ(releaseCount, 1);
}

TEST(Win32ControllersTest, ScopedHandleTreatsNullAsInvalid) {
    mf::ScopedHandle handle(nullptr);
    EXPECT_FALSE(handle.valid());
}

TEST(Win32ControllersTest, AudioCaptureStartsSilentAndInactive) {
    AudioCapture capture(24);
    EXPECT_FALSE(capture.active());
    EXPECT_EQ(capture.bands().size(), 24);
    EXPECT_DOUBLE_EQ(capture.level(), 0.0);
    for(const QVariant& band : capture.bands())
        EXPECT_DOUBLE_EQ(band.toDouble(), 0.0);
}

TEST(Win32ControllersTest, DiscordVoiceControllerStartsDisconnected) {
    DiscordVoiceController controller;
    EXPECT_FALSE(controller.connected());
    EXPECT_FALSE(controller.channelActive());
    EXPECT_TRUE(controller.channelName().isEmpty());
    EXPECT_TRUE(controller.guildName().isEmpty());
}

TEST(DiscordParticipantModelTest, SortsSnapshotsByDisplayNameIgnoringCaseWithStableTies) {
    DiscordParticipantModel model;
    model.setParticipants({{"3", "zoe", ""}, {"2", "alice", ""}, {"4", "Bob", ""}, {"1", "ALICE", ""}});
    const auto ids = [&model] {
        QStringList result;
        for(int row = 0; row < model.rowCount(); ++row)
            result.append(model.data(model.index(row), DiscordParticipantModel::UserIdRole).toString());
        return result;
    };
    EXPECT_EQ(ids(), (QStringList{"1", "2", "4", "3"}));
    QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    model.setParticipants({{"4", "Bob", ""}, {"1", "ALICE", ""}, {"3", "zoe", ""}, {"2", "alice", ""}});
    EXPECT_EQ(ids(), (QStringList{"1", "2", "4", "3"}));
    EXPECT_EQ(reset.count(), 0);
    model.setParticipants({{"1", "carol", ""}, {"2", "dana", ""}, {"4", "Eve", ""}, {"3", "fred", ""}});
    EXPECT_EQ(ids(), (QStringList{"1", "2", "4", "3"}));
    EXPECT_EQ(model.data(model.index(3), DiscordParticipantModel::NameRole).toString(), QStringLiteral("fred"));
    EXPECT_EQ(reset.count(), 0);
}

TEST(DiscordParticipantModelTest, InsertsAndMovesRenamedMembersWithoutResettingActivity) {
    DiscordParticipantModel model;
    model.setParticipants({{"2", "Bob", ""}, {"4", "Dave", ""}});
    model.setSpeaking("4", true);
    QPersistentModelIndex tracked(model.index(1));
    QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    QSignalSpy moves(&model, &QAbstractItemModel::rowsMoved);
    model.upsertParticipant({"1", "aaron", ""});
    EXPECT_EQ(tracked.row(), 2);
    EXPECT_EQ(model.data(model.index(0), DiscordParticipantModel::UserIdRole).toString(), QStringLiteral("1"));
    model.upsertParticipant({"4", "Bea", ""});
    EXPECT_EQ(tracked.row(), 1);
    EXPECT_EQ(tracked.data(DiscordParticipantModel::NameRole).toString(), QStringLiteral("Bea"));
    EXPECT_TRUE(tracked.data(DiscordParticipantModel::SpeakingRole).toBool());
    model.upsertParticipant({"4", "Zoe", ""});
    EXPECT_EQ(tracked.row(), 2);
    EXPECT_EQ(moves.count(), 2);
    model.setSpeaking("4", false);
    model.setLocallyMuted("4", true);
    EXPECT_EQ(moves.count(), 2);
    EXPECT_EQ(reset.count(), 0);
    EXPECT_EQ(tracked.data(DiscordParticipantModel::UserIdRole).toString(), QStringLiteral("4"));
    EXPECT_TRUE(tracked.data(DiscordParticipantModel::LocallyMutedRole).toBool());
}

class DiscordVoiceControllerTest : public ::testing::Test {
    protected:
        DiscordVoiceController controller;
        QLocalServer server;
        QLocalSocket* peer = nullptr;
        FakeDiscordNetwork* network = nullptr;

        void SetUp() override {
            controller.m_credentialTarget = QStringLiteral("MediaFlyouts.DiscordRPC.Test.") + QUuid::createUuid().toString();
            delete controller.m_network;
            network = new FakeDiscordNetwork(&controller);
            controller.m_network = network;
            ASSERT_TRUE(server.listen(QStringLiteral("MediaFlyouts.DiscordTest.") + QUuid::createUuid().toString()));
            controller.m_socket->connectToServer(server.serverName());
            ASSERT_TRUE(QTest::qWaitFor([this] { return server.hasPendingConnections(); }));
            peer = server.nextPendingConnection();
            controller.m_timeoutTimer.stop();
            controller.m_enabled = true;
            controller.m_stage = DiscordVoiceController::Stage::Ready;
            ASSERT_TRUE(QTest::qWaitFor([this] { return peer->bytesAvailable() > 0; }));
            peer->readAll();
        }
        void TearDown() override {
            controller.setEnabled(false);
            controller.deleteTokens();
        }
        void expiredGrant() {
            controller.m_tokens = {"expired-access-token", "valid-refresh-token", QDateTime::currentSecsSinceEpoch() - 1};
            ASSERT_TRUE(controller.writeTokens(controller.m_tokens));
        }
        void validGrant() {
            controller.m_tokens = {"rejected-access-token", "valid-refresh-token", QDateTime::currentSecsSinceEpoch() + 3600};
            ASSERT_TRUE(controller.writeTokens(controller.m_tokens));
        }
        void ready() {
            controller.m_stage = DiscordVoiceController::Stage::Handshaking;
            controller.handlePayload({{"cmd", "DISPATCH"}, {"evt", "READY"}, {"data", QJsonObject{}}});
        }
        QString savedRefreshToken() {
            DiscordVoiceController::Tokens tokens;
            return controller.readTokens(&tokens) ? tokens.refreshToken : QString();
        }
        int retryInterval() const { return controller.m_retryTimer.interval(); }
        bool authorizationPending() const {
            return std::any_of(controller.m_pendingCommands.cbegin(), controller.m_pendingCommands.cend(),
                               [](const auto& pending) { return pending.command == QStringLiteral("AUTHORIZE"); });
        }
        void acceptReconnect() {
            ASSERT_TRUE(QTest::qWaitFor([this] { return server.hasPendingConnections(); }));
            delete peer;
            peer = server.nextPendingConnection();
            ASSERT_TRUE(QTest::qWaitFor([this] { return peer->bytesAvailable() > 0; }));
            QByteArray frames = peer->readAll();
            mf::DiscordRpcFrame handshake;
            ASSERT_EQ(mf::takeDiscordRpcFrame(&frames, &handshake), mf::DiscordRpcReadResult::Ready);
            EXPECT_EQ(handshake.opcode, 0u);
            EXPECT_TRUE(frames.isEmpty());
            controller.handlePayload({{"cmd", "DISPATCH"}, {"evt", "READY"}, {"data", QJsonObject{}}});
        }
        QJsonObject member(const QString& id = QStringLiteral("1")) {
            return {{"user", QJsonObject{{"id", id}, {"username", "Member"}}}};
        }
        void selectChannel(const QString& id, const QJsonArray& members) {
            controller.m_pendingCommands.insert("selected", {"GET_SELECTED_VOICE_CHANNEL", controller.m_channelGeneration});
            controller.handlePayload({{"nonce", "selected"}, {"data", QJsonObject{{"id", id}, {"name", "General"},
                                         {"type", 2}, {"voice_states", members}}}});
        }
        void answerSelection(const QJsonValue& nonce, const QString& id, const QJsonArray& members) {
            controller.handlePayload({{"nonce", nonce}, {"data", QJsonObject{{"id", id}, {"name", "General"},
                                         {"type", 2}, {"voice_states", members}}}});
        }
        void dispatch(const QString& event, const QJsonObject& data) {
            controller.handlePayload({{"cmd", "DISPATCH"}, {"evt", event}, {"data", data}});
        }
        QVariant participantData(int row, int role) {
            return controller.participants()->data(controller.participants()->index(row, 0), role);
        }
        void authenticateWithScopes(const QJsonArray& scopes) {
            controller.m_stage = DiscordVoiceController::Stage::Authenticating;
            controller.m_pendingCommands.insert("authenticate", {"AUTHENTICATE", controller.m_channelGeneration});
            controller.handlePayload({{"nonce", "authenticate"}, {"data", QJsonObject{{"scopes", scopes},
                                      {"user", QJsonObject{{"id", "1"}}}}}});
        }
        void enableControls() {
            authenticateWithScopes(QJsonArray{"rpc", "rpc.voice.read", "rpc.voice.write"});
            selectChannel("channel", QJsonArray{member(), member("2")});
            dispatch("VOICE_SETTINGS_UPDATE", {{"mute", false}, {"deaf", false}});
        }
        void savedReadAuthorization() {
            controller.m_tokens = {"test-access-token", "test-refresh-token", 9999999999};
            authenticateWithScopes(QJsonArray{"rpc", "rpc.voice.read"});
        }
        QJsonObject takeRequest(const QString& command) {
            QByteArray frames;
            QJsonObject matched;
            const bool found = QTest::qWaitFor([&] {
                frames.append(peer->readAll());
                while(!frames.isEmpty()) {
                    mf::DiscordRpcFrame frame;
                    const auto result = mf::takeDiscordRpcFrame(&frames, &frame);
                    if(result == mf::DiscordRpcReadResult::Incomplete)
                        return false;
                    if(result == mf::DiscordRpcReadResult::Invalid) {
                        ADD_FAILURE() << "Invalid request frame";
                        return true;
                    }
                    const auto payload = QJsonDocument::fromJson(frame.payload).object();
                    if(payload["cmd"].toString() == command) {
                        matched = payload;
                        return true;
                    }
                }
                return false;
            });
            EXPECT_TRUE(found) << "Missing request: " << command.toStdString();
            return matched;
        }
        void answerAction(const QJsonValue& data, bool error = false) {
            controller.handlePayload({{"nonce", controller.m_controlNonce}, {"data", data},
                                      {"evt", error ? QJsonValue("ERROR") : QJsonValue::Null}});
        }
        QString actionNonce() const { return controller.m_controlNonce; }
        void lateAction(const QString& nonce, const QJsonObject& data) {
            controller.handlePayload({{"nonce", nonce}, {"data", data}});
        }
        void expireAction() { QMetaObject::invokeMethod(&controller.m_controlTimer, "timeout"); }
        void declineAuthorization(int code = 4001) {
            controller.m_stage = DiscordVoiceController::Stage::Authorizing;
            controller.m_pendingCommands.insert("authorize", {"AUTHORIZE", controller.m_channelGeneration});
            controller.handlePayload({{"nonce", "authorize"}, {"evt", "ERROR"},
                                      {"data", QJsonObject{{"code", code}}}});
        }
        void rejectAuthentication(int code) {
            controller.m_stage = DiscordVoiceController::Stage::Authenticating;
            controller.m_pendingCommands.insert("authenticate", {"AUTHENTICATE", controller.m_channelGeneration});
            controller.handlePayload({{"nonce", "authenticate"}, {"evt", "ERROR"},
                                      {"data", QJsonObject{{"code", code}}}});
        }
        bool retryActive() const { return controller.m_retryTimer.isActive(); }
        bool timeoutActive() const { return controller.m_timeoutTimer.isActive(); }
        void retryConnection() { controller.connectToDiscord(); }
        void connectingWithUnchangedStatus() {
            controller.m_stage = DiscordVoiceController::Stage::Idle;
            controller.m_status = QStringLiteral("Connecting to Discord.");
            controller.setConnecting();
        }
        void failDisconnectedHandshake() {
            controller.m_socket->abort();
            controller.m_stage = DiscordVoiceController::Stage::Handshaking;
            controller.m_status = QStringLiteral("Connecting to Discord.");
            emit controller.m_socket->errorOccurred(QLocalSocket::ConnectionError);
        }
        void requestToken(const QUrlQuery& fields) { controller.requestToken(fields, false); }
        void missingAuthorizationCode() {
            controller.m_pendingCommands.insert("authorize", {"AUTHORIZE", controller.m_channelGeneration});
            controller.handlePayload({{"nonce", "authorize"}, {"data", QJsonObject{}}});
        }
        void rememberSelection() {
            controller.m_pendingCommands.insert("stale", {"GET_SELECTED_VOICE_CHANNEL", controller.m_channelGeneration});
        }
        void staleSelection() {
            controller.handlePayload({{"nonce", "stale"}, {"data", QJsonObject{{"id", "old-channel"},
                                      {"name", "Old"}, {"type", 2}, {"voice_states", QJsonArray{member()}}}}});
        }
        bool framesWritten() const { return controller.m_socket->bytesToWrite() == 0 && peer->bytesAvailable() > 0; }
};

TEST_F(DiscordVoiceControllerTest, MembershipAndSpeakingUpdatesKeepAvatarDelegatesStable) {
    selectChannel("channel", QJsonArray{member()});
    ASSERT_EQ(controller.participants()->rowCount(), 1);
    QSignalSpy reset(controller.participants(), &QAbstractItemModel::modelReset);
    QSignalSpy updates(controller.participants(), &QAbstractItemModel::dataChanged);
    QSignalSpy inserted(controller.participants(), &QAbstractItemModel::rowsInserted);
    QSignalSpy removed(controller.participants(), &QAbstractItemModel::rowsRemoved);
    QSignalSpy controllerChanges(&controller, &DiscordVoiceController::changed);
    dispatch("SPEAKING_START", {{"user_id", "1"}});
    EXPECT_TRUE(participantData(0, DiscordParticipantModel::SpeakingRole).toBool());
    ASSERT_EQ(updates.count(), 1);
    EXPECT_EQ(updates[0][2].value<QList<int>>(), QList<int>{DiscordParticipantModel::SpeakingRole});
    EXPECT_EQ(reset.count(), 0);
    dispatch("SPEAKING_START", {{"user_id", "1"}});
    EXPECT_EQ(updates.count(), 1);
    dispatch("SPEAKING_STOP", {{"user_id", "1"}});
    EXPECT_FALSE(participantData(0, DiscordParticipantModel::SpeakingRole).toBool());
    dispatch("VOICE_STATE_CREATE", member("2"));
    EXPECT_EQ(controller.participants()->rowCount(), 2);
    QJsonObject muted = member("2");
    muted.insert("voice_state", QJsonObject{{"self_mute", true}});
    dispatch("SPEAKING_START", {{"user_id", "2"}});
    dispatch("VOICE_STATE_UPDATE", muted);
    dispatch("SPEAKING_START", {{"user_id", "2"}});
    EXPECT_TRUE(participantData(1, DiscordParticipantModel::MutedRole).toBool());
    EXPECT_FALSE(participantData(1, DiscordParticipantModel::SpeakingRole).toBool());
    dispatch("VOICE_STATE_DELETE", {{"user", QJsonObject{{"id", "1"}}}});
    ASSERT_EQ(controller.participants()->rowCount(), 1);
    EXPECT_EQ(participantData(0, DiscordParticipantModel::UserIdRole).toString(), QStringLiteral("2"));
    EXPECT_EQ(inserted.count(), 1);
    EXPECT_EQ(removed.count(), 1);
    EXPECT_EQ(reset.count(), 0);
    EXPECT_EQ(controllerChanges.count(), 0);
    controller.setEnabled(false);
    EXPECT_EQ(controller.participants()->rowCount(), 0);
}

TEST_F(DiscordVoiceControllerTest, TimeoutResyncKeepsSpeakingOnlyForEligibleMembersInTheSameChannel) {
    enableControls();
    selectChannel("channel", QJsonArray{member("1"), member("2"), member("3")});
    for(const char* id : {"1", "2", "3"})
        dispatch("SPEAKING_START", {{"user_id", id}});
    selectChannel("channel", QJsonArray{member("1"), member("2"), member("3")});
    for(int row = 0; row < 3; ++row)
        EXPECT_TRUE(participantData(row, DiscordParticipantModel::SpeakingRole).toBool());
    ASSERT_TRUE(QTest::qWaitFor([this] { return framesWritten(); }));
    peer->readAll();
    controller.setSelfMuted(true);
    expireAction();
    const auto request = takeRequest("GET_SELECTED_VOICE_CHANNEL");
    ASSERT_FALSE(request["nonce"].toString().isEmpty());
    QJsonObject muted = member("2");
    muted.insert("voice_state", QJsonObject{{"self_mute", true}});
    QJsonObject deafened = member("3");
    deafened.insert("voice_state", QJsonObject{{"self_deaf", true}});
    answerSelection(request["nonce"], "channel", QJsonArray{member("1"), muted, deafened, member("4")});
    ASSERT_EQ(controller.participants()->rowCount(), 4);
    EXPECT_TRUE(participantData(0, DiscordParticipantModel::SpeakingRole).toBool());
    for(int row = 1; row < 4; ++row)
        EXPECT_FALSE(participantData(row, DiscordParticipantModel::SpeakingRole).toBool());
    selectChannel("different", QJsonArray{member("1")});
    EXPECT_FALSE(participantData(0, DiscordParticipantModel::SpeakingRole).toBool());
}

TEST_F(DiscordVoiceControllerTest, TokenFormEscapesLiteralPlusInFields) {
    QUrlQuery fields;
    fields.addQueryItem(QStringLiteral("redirect_uri"), QStringLiteral("http://127.0.0.1/callback?tag=a+b"));
    fields.addQueryItem(QStringLiteral("code"), QStringLiteral("a+b c"));
    requestToken(fields);
    ASSERT_EQ(network->requests, 1);
    EXPECT_FALSE(network->body.contains('+'));
    QHash<QByteArray, QByteArray> decoded;
    for(const QByteArray& pair : network->body.split('&')) {
        const int equals = pair.indexOf('=');
        ASSERT_GT(equals, 0);
        decoded.insert(pair.left(equals), QByteArray::fromPercentEncoding(pair.mid(equals + 1)));
    }
    EXPECT_EQ(decoded.value("redirect_uri"), QByteArray("http://127.0.0.1/callback?tag=a+b"));
    EXPECT_EQ(decoded.value("code"), QByteArray("a+b c"));
}

TEST_F(DiscordVoiceControllerTest, SubscribesToChannelAndDropsOldSelectionResponses) {
    selectChannel("old-channel", QJsonArray{member()});
    rememberSelection();
    dispatch("VOICE_CHANNEL_SELECT", {{"channel_id", "new-channel"}});
    EXPECT_FALSE(controller.channelActive());
    EXPECT_EQ(controller.participants()->rowCount(), 0);
    staleSelection();
    EXPECT_FALSE(controller.channelActive());
    selectChannel("new-channel", QJsonArray{member("2")});
    dispatch("SPEAKING_START", {{"user_id", "2"}, {"channel_id", "old-channel"}});
    EXPECT_FALSE(participantData(0, DiscordParticipantModel::SpeakingRole).toBool());
    ASSERT_TRUE(QTest::qWaitFor([this] { return framesWritten(); }));
    QByteArray frames = peer->readAll();
    QSet<QString> subscribed;
    QSet<QString> unsubscribed;
    while(!frames.isEmpty()) {
        mf::DiscordRpcFrame frame;
        ASSERT_EQ(mf::takeDiscordRpcFrame(&frames, &frame), mf::DiscordRpcReadResult::Ready);
        const QJsonObject payload = QJsonDocument::fromJson(frame.payload).object();
        if(payload["cmd"] == "SUBSCRIBE" && payload["args"].toObject()["channel_id"] == "new-channel")
            subscribed.insert(payload["evt"].toString());
        if(payload["cmd"] == "UNSUBSCRIBE" && payload["args"].toObject()["channel_id"] == "old-channel")
            unsubscribed.insert(payload["evt"].toString());
    }
    const QSet<QString> expected{"VOICE_STATE_CREATE", "VOICE_STATE_UPDATE", "VOICE_STATE_DELETE", "SPEAKING_START", "SPEAKING_STOP"};
    EXPECT_EQ(subscribed, expected);
    EXPECT_EQ(unsubscribed, expected);
}

TEST_F(DiscordVoiceControllerTest, RequestsVoiceReadPermissionForAnExistingAuthorization) {
    authenticateWithScopes(QJsonArray{"rpc"});
    acceptReconnect();
    EXPECT_FALSE(controller.connected());
    ASSERT_TRUE(QTest::qWaitFor([this] { return framesWritten(); }));
    QByteArray frames = peer->readAll();
    mf::DiscordRpcFrame frame;
    ASSERT_EQ(mf::takeDiscordRpcFrame(&frames, &frame), mf::DiscordRpcReadResult::Ready);
    const QJsonObject payload = QJsonDocument::fromJson(frame.payload).object();
    ASSERT_EQ(payload["cmd"].toString(), QStringLiteral("AUTHORIZE"));
    const auto args = payload["args"].toObject();
    EXPECT_EQ(args["scopes"].toArray(), (QJsonArray{"rpc", "rpc.voice.read"}));
    EXPECT_EQ(args["prompt"].toString(), QStringLiteral("consent"));
    EXPECT_EQ(args["code_challenge_method"].toString(), QStringLiteral("S256"));
    EXPECT_FALSE(args["code_challenge"].toString().isEmpty());
    authenticateWithScopes(QJsonArray{"rpc", "rpc.voice.read"});
    EXPECT_TRUE(controller.connected());
}

TEST_F(DiscordVoiceControllerTest, ReconnectRefreshesExpiredGrantWithABoundedRequestBeforeAuthenticating) {
    expiredGrant();
    ready();
    ASSERT_EQ(network->requests, 1);
    EXPECT_FALSE(authorizationPending());
    const QUrlQuery fields(QString::fromUtf8(network->body));
    EXPECT_EQ(fields.queryItemValue("grant_type"), QStringLiteral("refresh_token"));
    EXPECT_EQ(fields.queryItemValue("refresh_token"), QStringLiteral("valid-refresh-token"));
    EXPECT_GT(network->reply->request().transferTimeout(), 0);
    EXPECT_LE(network->reply->request().transferTimeout(), 30000);
    retryConnection();
    EXPECT_EQ(network->requests, 1);
    network->reply->finish(200, {{"access_token", "refreshed-access"}, {"refresh_token", "rotated-refresh"},
                                 {"expires_in", 3600}});
    EXPECT_EQ(takeRequest("AUTHENTICATE")["args"].toObject()["access_token"].toString(), QStringLiteral("refreshed-access"));
    EXPECT_EQ(savedRefreshToken(), QStringLiteral("rotated-refresh"));
    EXPECT_FALSE(authorizationPending());
}

TEST_F(DiscordVoiceControllerTest, ConnectingNotifiesBusyEvenWhenStatusIsUnchanged) {
    QSignalSpy changed(&controller, &DiscordVoiceController::changed);
    bool notifiedWhileBusy = false;
    const auto connection = QObject::connect(&controller, &DiscordVoiceController::changed, &controller, [&] {
        notifiedWhileBusy |= controller.connectionBusy();
    });
    connectingWithUnchangedStatus();
    EXPECT_TRUE(controller.connectionBusy());
    EXPECT_TRUE(notifiedWhileBusy);
    EXPECT_EQ(changed.count(), 1);
    EXPECT_EQ(controller.status(), QStringLiteral("Connecting to Discord."));
    QObject::disconnect(connection);
}

TEST_F(DiscordVoiceControllerTest, PermissionUpgradeNotifiesWhenConnecting) {
    savedReadAuthorization();
    bool notifiedWhileConnecting = false;
    const auto connection = QObject::connect(&controller, &DiscordVoiceController::changed, &controller, [&] {
        notifiedWhileConnecting |= controller.connectionBusy()
            && controller.status() == QStringLiteral("Connecting to Discord.");
    });
    controller.authorizeVoiceControls();
    EXPECT_TRUE(controller.connectionBusy());
    EXPECT_TRUE(notifiedWhileConnecting);
    QObject::disconnect(connection);
}

TEST_F(DiscordVoiceControllerTest, DisconnectedHandshakeErrorNotifiesThatConnectionIsIdle) {
    bool notifiedWhileIdle = false;
    const auto connection = QObject::connect(&controller, &DiscordVoiceController::changed, &controller, [&] {
        notifiedWhileIdle |= !controller.connectionBusy()
            && controller.status() == QStringLiteral("Discord disconnected. Reconnecting.");
    });
    failDisconnectedHandshake();
    EXPECT_FALSE(controller.connectionBusy());
    EXPECT_TRUE(notifiedWhileIdle);
    EXPECT_TRUE(retryActive());
    QObject::disconnect(connection);
}

TEST_F(DiscordVoiceControllerTest, RejectedAccessTokenRefreshesOnceWithoutDeletingGrant) {
    validGrant();
    rejectAuthentication(4009);
    ASSERT_EQ(network->requests, 1);
    EXPECT_EQ(savedRefreshToken(), QStringLiteral("valid-refresh-token"));
    EXPECT_FALSE(authorizationPending());
    const QUrlQuery fields(QString::fromUtf8(network->body));
    EXPECT_EQ(fields.queryItemValue("refresh_token"), QStringLiteral("valid-refresh-token"));
    network->reply->finish(200, {{"access_token", "new-access"}, {"refresh_token", "new-refresh"},
                                 {"expires_in", 3600}});
    EXPECT_EQ(takeRequest("AUTHENTICATE")["args"].toObject()["access_token"].toString(), QStringLiteral("new-access"));
    rejectAuthentication(4009);
    EXPECT_EQ(network->requests, 1);
    EXPECT_EQ(savedRefreshToken(), QStringLiteral("new-refresh"));
    EXPECT_FALSE(authorizationPending());
    EXPECT_FALSE(controller.connectionBusy());
    EXPECT_TRUE(controller.status().contains(QStringLiteral("Reconnect")));
}

TEST_F(DiscordVoiceControllerTest, RejectedTokenRefreshRetriesTransientFailuresWithoutConsent) {
    validGrant();
    rejectAuthentication(4006);
    ASSERT_EQ(network->requests, 1);
    network->reply->finish(503, {{"error", "server_error"}}, QNetworkReply::ServiceUnavailableError);
    EXPECT_EQ(savedRefreshToken(), QStringLiteral("valid-refresh-token"));
    EXPECT_TRUE(retryActive());
    EXPECT_FALSE(authorizationPending());
    ready();
    EXPECT_EQ(network->requests, 2);
    EXPECT_FALSE(authorizationPending());
}

TEST_F(DiscordVoiceControllerTest, InvalidGrantAllowsNewConsentAndRefreshAfterward) {
    validGrant();
    rejectAuthentication(4009);
    ASSERT_EQ(network->requests, 1);
    network->reply->finish(400, {{"error", "invalid_grant"}}, QNetworkReply::ContentAccessDenied);
    EXPECT_TRUE(savedRefreshToken().isEmpty());
    EXPECT_TRUE(authorizationPending());
    requestToken(QUrlQuery());
    ASSERT_EQ(network->requests, 2);
    network->reply->finish(200, {{"access_token", "new-access"}, {"refresh_token", "new-refresh"},
                                 {"expires_in", 3600}});
    EXPECT_EQ(savedRefreshToken(), QStringLiteral("new-refresh"));
    rejectAuthentication(4009);
    EXPECT_EQ(network->requests, 3);
    EXPECT_EQ(savedRefreshToken(), QStringLiteral("new-refresh"));
}

TEST_F(DiscordVoiceControllerTest, TemporaryRefreshFailuresKeepCredentialsAndBackOff) {
    expiredGrant();
    const int expectedDelays[] = {5000, 15000, 30000, 60000, 300000, 300000};
    for(int delay : expectedDelays) {
        ready();
        ASSERT_NE(network->reply, nullptr);
        network->reply->finish(503, {{"error", "server_error"}}, QNetworkReply::ServiceUnavailableError);
        EXPECT_EQ(savedRefreshToken(), QStringLiteral("valid-refresh-token"));
        EXPECT_FALSE(controller.connectionBusy());
        EXPECT_TRUE(retryActive());
        EXPECT_EQ(retryInterval(), delay);
        EXPECT_FALSE(authorizationPending());
    }
    ready();
    network->reply->finish(0, {}, QNetworkReply::TimeoutError);
    EXPECT_EQ(savedRefreshToken(), QStringLiteral("valid-refresh-token"));
    EXPECT_FALSE(controller.connectionBusy());
    EXPECT_TRUE(retryActive());
}

TEST_F(DiscordVoiceControllerTest, OnlyInvalidGrantRemovesRefreshAuthorization) {
    expiredGrant();
    ready();
    network->reply->finish(400, {{"error", "invalid_grant"}}, QNetworkReply::ContentAccessDenied);
    EXPECT_TRUE(savedRefreshToken().isEmpty());
    EXPECT_TRUE(authorizationPending());
    EXPECT_EQ(takeRequest("AUTHORIZE")["args"].toObject()["scopes"].toArray(), (QJsonArray{"rpc", "rpc.voice.read"}));
}

TEST_F(DiscordVoiceControllerTest, MissingVoicePermissionAfterConsentDoesNotLoop) {
    selectChannel("channel", QJsonArray{member()});
    authenticateWithScopes(QJsonArray{"rpc"});
    acceptReconnect();
    authenticateWithScopes(QJsonArray{"rpc"});
    EXPECT_FALSE(controller.connected());
    EXPECT_FALSE(controller.channelActive());
    EXPECT_FALSE(timeoutActive());
    EXPECT_FALSE(retryActive());
    EXPECT_TRUE(controller.status().contains(QStringLiteral("required voice permissions")));
}

TEST_F(DiscordVoiceControllerTest, IncompleteAuthorizationStopsReconnectAndTimeout) {
    authenticateWithScopes(QJsonArray{"rpc"});
    acceptReconnect();
    ASSERT_TRUE(timeoutActive());
    missingAuthorizationCode();
    EXPECT_FALSE(timeoutActive());
    EXPECT_FALSE(retryActive());
    EXPECT_TRUE(controller.status().contains(QStringLiteral("did not return a code")));
}

TEST_F(DiscordVoiceControllerTest, DeclinedAuthorizationDoesNotRetryWithoutUserAction) {
    authenticateWithScopes(QJsonArray{"rpc"});
    acceptReconnect();
    declineAuthorization();
    EXPECT_FALSE(timeoutActive());
    EXPECT_FALSE(retryActive());
    retryConnection();
    EXPECT_TRUE(controller.status().contains(QStringLiteral("declined")));
}

TEST_F(DiscordVoiceControllerTest, VoiceWriteConsentIsOptionalAndDoesNotPerformAnAction) {
    savedReadAuthorization();
    selectChannel("channel", QJsonArray{member(), member("2")});
    dispatch("VOICE_SETTINGS_UPDATE", {{"mute", false}, {"deaf", false}});
    EXPECT_FALSE(controller.voiceControlsAuthorized());
    EXPECT_FALSE(controller.canControlVoice());
    controller.setSelfMuted(true);
    EXPECT_TRUE(actionNonce().isEmpty());
    EXPECT_FALSE(controller.controlError().isEmpty());
    controller.authorizeVoiceControls();
    EXPECT_TRUE(controller.connectionBusy());
    EXPECT_FALSE(controller.connected());
    acceptReconnect();
    const auto request = takeRequest("AUTHORIZE");
    EXPECT_EQ(request["args"].toObject()["scopes"].toArray(), (QJsonArray{"rpc", "rpc.voice.read", "rpc.voice.write"}));
    EXPECT_TRUE(actionNonce().isEmpty());
    declineAuthorization(4002);
    acceptReconnect();
    EXPECT_FALSE(takeRequest("AUTHENTICATE").isEmpty());
    authenticateWithScopes(QJsonArray{"rpc", "rpc.voice.read"});
    EXPECT_TRUE(controller.connected());
    EXPECT_FALSE(controller.connectionBusy());
    EXPECT_EQ(controller.status(), QStringLiteral("Connected to Discord."));
    EXPECT_FALSE(controller.voiceControlsAuthorized());
    EXPECT_FALSE(controller.controlError().isEmpty());
}

TEST_F(DiscordVoiceControllerTest, AuthenticationFailureOffersRecoveryInsteadOfChannelError) {
    rejectAuthentication(4002);
    EXPECT_FALSE(controller.connected());
    EXPECT_FALSE(controller.connectionBusy());
    EXPECT_FALSE(timeoutActive());
    EXPECT_TRUE(controller.status().contains("4002"));
    EXPECT_TRUE(controller.status().contains("Reconnect"));
    EXPECT_FALSE(controller.status().contains("voice channel information"));
}

TEST_F(DiscordVoiceControllerTest, SelfMuteAndLocalMuteWaitForConfirmedResponses) {
    enableControls();
    ASSERT_TRUE(controller.canControlVoice());
    controller.setSelfMuted(true);
    EXPECT_FALSE(controller.selfMuted());
    EXPECT_FALSE(controller.canControlVoice());
    EXPECT_EQ(takeRequest("SET_VOICE_SETTINGS")["args"].toObject(), (QJsonObject{{"mute", true}}));
    answerAction(QJsonObject{{"mute", true}, {"deaf", false}});
    EXPECT_TRUE(controller.selfMuted());
    EXPECT_TRUE(controller.canControlVoice());
    controller.setSelfMuted(false);
    EXPECT_EQ(takeRequest("SET_VOICE_SETTINGS")["args"].toObject(), (QJsonObject{{"mute", false}, {"deaf", false}}));
    EXPECT_TRUE(controller.selfMuted());
    answerAction(QJsonObject{{"mute", false}, {"deaf", false}});
    EXPECT_FALSE(controller.selfMuted());
    dispatch("VOICE_SETTINGS_UPDATE", {{"mute", true}, {"deaf", false}});
    EXPECT_TRUE(controller.selfMuted());
    dispatch("VOICE_SETTINGS_UPDATE", {{"mute", false}, {"deaf", false}});
    EXPECT_FALSE(controller.selfMuted());

    QJsonObject serverMuted = member("2");
    serverMuted.insert("voice_state", QJsonObject{{"mute", true}});
    dispatch("VOICE_STATE_UPDATE", serverMuted);
    controller.setParticipantMuted("2", true);
    EXPECT_EQ(takeRequest("SET_USER_VOICE_SETTINGS")["args"].toObject(),
              (QJsonObject{{"user_id", "2"}, {"mute", true}}));
    EXPECT_FALSE(participantData(1, DiscordParticipantModel::LocallyMutedRole).toBool());
    answerAction(QJsonObject{{"user_id", "2"}, {"mute", true}});
    EXPECT_TRUE(participantData(1, DiscordParticipantModel::LocallyMutedRole).toBool());
    controller.setParticipantMuted("2", false);
    answerAction(QJsonObject{{"user_id", "2"}, {"mute", false}});
    EXPECT_FALSE(participantData(1, DiscordParticipantModel::LocallyMutedRole).toBool());
    EXPECT_TRUE(participantData(1, DiscordParticipantModel::MutedRole).toBool());
}

TEST_F(DiscordVoiceControllerTest, LeaveUsesNullChannelAndWaitsForConfirmation) {
    enableControls();
    controller.leaveVoiceChannel();
    EXPECT_EQ(takeRequest("SELECT_VOICE_CHANNEL")["args"].toObject(),
              (QJsonObject{{"channel_id", QJsonValue::Null}}));
    EXPECT_TRUE(controller.channelActive());
    answerAction(QJsonValue::Null);
    EXPECT_FALSE(controller.channelActive());
    EXPECT_FALSE(controller.canControlVoice());
    EXPECT_EQ(controller.participants()->rowCount(), 0);
}

TEST_F(DiscordVoiceControllerTest, SelfDeafenPreservesDiscordMuteStateAndRequiresConfirmation) {
    savedReadAuthorization();
    selectChannel("channel", QJsonArray{member()});
    dispatch("VOICE_SETTINGS_UPDATE", {{"mute", false}, {"deaf", false}});
    controller.setSelfDeafened(true);
    EXPECT_TRUE(actionNonce().isEmpty());
    EXPECT_FALSE(controller.selfDeafened());
    enableControls();
    controller.setSelfDeafened(true);
    EXPECT_EQ(takeRequest("SET_VOICE_SETTINGS")["args"].toObject(), (QJsonObject{{"deaf", true}}));
    EXPECT_FALSE(controller.selfDeafened());
    answerAction(QJsonObject{{"mute", true}, {"deaf", true}});
    EXPECT_TRUE(controller.selfDeafened());
    EXPECT_TRUE(controller.selfMuted());
    controller.setSelfDeafened(false);
    EXPECT_EQ(takeRequest("SET_VOICE_SETTINGS")["args"].toObject(), (QJsonObject{{"deaf", false}, {"mute", true}}));
    EXPECT_TRUE(controller.selfDeafened());
    answerAction(QJsonObject{{"mute", true}, {"deaf", false}});
    EXPECT_FALSE(controller.selfDeafened());
    EXPECT_TRUE(controller.selfMuted());
    dispatch("VOICE_SETTINGS_UPDATE", {{"mute", true}, {"deaf", true}});
    EXPECT_TRUE(controller.selfDeafened());
    controller.setSelfDeafened(false);
    answerAction(QJsonObject{{"code", 4005}}, true);
    EXPECT_TRUE(controller.selfDeafened());
    controller.setSelfDeafened(false);
    answerAction(QJsonObject{{"mute", false}});
    EXPECT_TRUE(controller.selfDeafened());
    EXPECT_TRUE(controller.selfMuted());
    EXPECT_TRUE(controller.controlError().contains("invalid voice settings"));
}

TEST_F(DiscordVoiceControllerTest, UnmuteKeepsDeafenOnAndCombinedActionClearsBoth) {
    enableControls();
    dispatch("VOICE_SETTINGS_UPDATE", {{"mute", true}, {"deaf", true}});
    controller.setSelfMuted(false);
    EXPECT_EQ(takeRequest("SET_VOICE_SETTINGS")["args"].toObject(), (QJsonObject{{"mute", false}, {"deaf", true}}));
    EXPECT_TRUE(controller.selfMuted());
    EXPECT_TRUE(controller.selfDeafened());
    answerAction(QJsonObject{{"mute", false}, {"deaf", true}});
    EXPECT_FALSE(controller.selfMuted());
    EXPECT_TRUE(controller.selfDeafened());
    EXPECT_TRUE(controller.controlError().isEmpty());

    dispatch("VOICE_SETTINGS_UPDATE", {{"mute", true}, {"deaf", true}});
    controller.unmuteAndUndeafen();
    EXPECT_EQ(takeRequest("SET_VOICE_SETTINGS")["args"].toObject(), (QJsonObject{{"mute", false}, {"deaf", false}}));
    EXPECT_TRUE(controller.selfMuted());
    EXPECT_TRUE(controller.selfDeafened());
    answerAction(QJsonObject{{"mute", false}, {"deaf", false}});
    EXPECT_FALSE(controller.selfMuted());
    EXPECT_FALSE(controller.selfDeafened());
}

TEST_F(DiscordVoiceControllerTest, CombinedUnmuteRequiresBothStatesAndVoiceControlPermission) {
    savedReadAuthorization();
    selectChannel("channel", QJsonArray{member()});
    dispatch("VOICE_SETTINGS_UPDATE", {{"mute", true}, {"deaf", true}});
    controller.unmuteAndUndeafen();
    EXPECT_TRUE(actionNonce().isEmpty());
    enableControls();
    for(const auto& state : {QJsonObject{{"mute", false}, {"deaf", false}},
                             QJsonObject{{"mute", true}, {"deaf", false}},
                             QJsonObject{{"mute", false}, {"deaf", true}}}) {
        dispatch("VOICE_SETTINGS_UPDATE", state);
        controller.unmuteAndUndeafen();
        EXPECT_TRUE(actionNonce().isEmpty());
        EXPECT_FALSE(controller.controlError().isEmpty());
    }
    dispatch("VOICE_SETTINGS_UPDATE", {{"mute", true}, {"deaf", true}});
    controller.unmuteAndUndeafen();
    const QString pending = actionNonce();
    ASSERT_FALSE(pending.isEmpty());
    controller.unmuteAndUndeafen();
    EXPECT_EQ(actionNonce(), pending);
    answerAction(QJsonObject{{"code", 4005}}, true);
    EXPECT_TRUE(controller.selfMuted());
    EXPECT_TRUE(controller.selfDeafened());
}

TEST_F(DiscordVoiceControllerTest, ReportsWhenDiscordCouplesAnIndividualAction) {
    enableControls();
    dispatch("VOICE_SETTINGS_UPDATE", {{"mute", true}, {"deaf", true}});
    QSignalSpy failures(&controller, &DiscordVoiceController::controlErrorOccurred);
    controller.setSelfMuted(false);
    answerAction(QJsonObject{{"mute", false}, {"deaf", false}});
    EXPECT_FALSE(controller.selfMuted());
    EXPECT_FALSE(controller.selfDeafened());
    EXPECT_EQ(failures.count(), 1);
    EXPECT_TRUE(controller.controlError().contains("requested mute and deafen states"));
    EXPECT_TRUE(actionNonce().isEmpty());
}

TEST_F(DiscordVoiceControllerTest, VoiceControlsRejectInvalidTargetsFailuresAndStaleReplies) {
    enableControls();
    controller.setParticipantMuted("1", true);
    EXPECT_TRUE(actionNonce().isEmpty());
    controller.setParticipantMuted("missing", true);
    EXPECT_TRUE(actionNonce().isEmpty());
    controller.setSelfMuted(true);
    const auto pending = actionNonce();
    controller.leaveVoiceChannel();
    EXPECT_EQ(actionNonce(), pending);
    answerAction(QJsonObject{{"code", 4006}}, true);
    EXPECT_FALSE(controller.selfMuted());
    EXPECT_FALSE(controller.controlError().isEmpty());
    EXPECT_TRUE(controller.canControlVoice());
    controller.setParticipantMuted("2", true);
    answerAction(QJsonObject{{"user_id", "different-user"}, {"mute", true}});
    EXPECT_FALSE(participantData(1, DiscordParticipantModel::LocallyMutedRole).toBool());
    EXPECT_TRUE(controller.controlError().contains("invalid voice settings"));
    controller.setSelfMuted(true);
    expireAction();
    EXPECT_TRUE(actionNonce().isEmpty());
    EXPECT_FALSE(controller.selfMuted());
    EXPECT_TRUE(controller.controlError().contains("did not confirm"));
    controller.setSelfMuted(true);
    const auto stale = actionNonce();
    dispatch("VOICE_CHANNEL_SELECT", {{"channel_id", "new-channel"}});
    selectChannel("new-channel", QJsonArray{member()});
    lateAction(stale, {{"mute", true}, {"deaf", false}});
    EXPECT_FALSE(controller.selfMuted());
    controller.setEnabled(false);
    controller.leaveVoiceChannel();
    EXPECT_TRUE(actionNonce().isEmpty());
}
TEST(Win32ControllersTest, VolumeMixerDefaultsEmptyAndIgnoresBadIndices) {
    VolumeMixer mixer;
    EXPECT_TRUE(mixer.sessions().isEmpty());
    mixer.setSessionVolume(0, 50);
    mixer.setSessionVolume(-1, 10);
    mixer.setSessionMute(3, true);
    EXPECT_TRUE(mixer.sessions().isEmpty());
}

TEST(Win32ControllersTest, WindowEffectsToleratesNullWindow) {
    WindowEffects effects;
    effects.setDarkFrame(nullptr, true);
    effects.setDarkFrame(nullptr, false);
    effects.pinTopmost(nullptr);
    SUCCEED();
}

TEST(Win32ControllersTest, DeviceWatchersCanStartRepeatedly) {
    BluetoothConnectionWatcher bluetooth;
    HidChangeWatcher hid;

    bluetooth.start();
    bluetooth.start();
    hid.start();
    hid.start();
    QCoreApplication::processEvents();
    SUCCEED();
}

TEST(Win32ControllersTest, WiredProviderReportsUsableDevicesOnly) {
    WiredPeripheralProvider provider;
    const QVector<BatteryDeviceInfo> devices = provider.poll();

    for(const BatteryDeviceInfo& device : devices) {
        EXPECT_EQ(device.connectionKind, QStringLiteral("usb"));
        EXPECT_EQ(device.percent, -1);
        EXPECT_FALSE(device.name.trimmed().isEmpty());
        EXPECT_FALSE(mf::isGenericDeviceName(device.name));
    }
}

TEST(Win32ControllersTest, StoreLicensingIsUnsupportedOutsideAPackage) {
    // No package identity here. Every call must answer, not hang or throw.
    StoreLicensing store(QStringLiteral(" 9NTEST0000 "));
    EXPECT_EQ(store.proAddOnStoreId(), QStringLiteral("9NTEST0000"));
    EXPECT_FALSE(store.supported());

    QSignalSpy ready(&store, &StoreGateway::snapshotReady);
    store.refresh();
    ASSERT_EQ(ready.count(), 1);
    const StoreSnapshot snapshot = ready.at(0).at(0).value<StoreSnapshot>();
    EXPECT_FALSE(snapshot.available);
    EXPECT_FALSE(snapshot.addOnLicensed);
    EXPECT_FALSE(snapshot.acquired.isValid());
    EXPECT_EQ(snapshot.error, QStringLiteral("notPackaged"));

    QSignalSpy done(&store, &StoreGateway::purchaseFinished);
    store.purchase(QStringLiteral("9NTEST0000"));
    ASSERT_EQ(done.count(), 1);
    EXPECT_FALSE(done.at(0).at(1).toBool());
    EXPECT_EQ(done.at(0).at(2).toString(), mf::purchase::kUnavailable);

    store.purchase(QString());
    ASSERT_EQ(done.count(), 2);
    EXPECT_EQ(done.at(1).at(2).toString(), mf::purchase::kNotConfigured);
    store.setWindow(nullptr);
}

TEST(Win32ControllersTest, StoreLicensingMapsPurchaseStatuses) {
    using winrt::Windows::Services::Store::StorePurchaseStatus;
    bool ok = false;
    EXPECT_EQ(StoreLicensing::statusIdFor(StorePurchaseStatus::Succeeded, &ok), mf::purchase::kSucceeded);
    EXPECT_TRUE(ok);
    EXPECT_EQ(StoreLicensing::statusIdFor(StorePurchaseStatus::AlreadyPurchased, &ok), mf::purchase::kAlreadyPurchased);
    EXPECT_TRUE(ok);
    EXPECT_EQ(StoreLicensing::statusIdFor(StorePurchaseStatus::NotPurchased, &ok), mf::purchase::kNotPurchased);
    EXPECT_FALSE(ok);
    EXPECT_EQ(StoreLicensing::statusIdFor(StorePurchaseStatus::NetworkError, &ok), mf::purchase::kNetworkError);
    EXPECT_FALSE(ok);
    EXPECT_EQ(StoreLicensing::statusIdFor(StorePurchaseStatus::ServerError, &ok), mf::purchase::kServerError);
    EXPECT_FALSE(ok);
}

TEST(Win32ControllersTest, StoreLicensingMatchesAddOnKeysWithAndWithoutSkuSuffix) {
    const QString id = QStringLiteral("9NABCDEF1234");
    EXPECT_TRUE(StoreLicensing::licenseKeyMatches(id, id));
    EXPECT_TRUE(StoreLicensing::licenseKeyMatches(QStringLiteral("9nabcdef1234"), id));
    EXPECT_TRUE(StoreLicensing::licenseKeyMatches(QStringLiteral("9NABCDEF1234/0010"), id));
    EXPECT_FALSE(StoreLicensing::licenseKeyMatches(QStringLiteral("9NABCDEF12345"), id));
    EXPECT_FALSE(StoreLicensing::licenseKeyMatches(QStringLiteral("9NOTHER00000/0010"), id));
    EXPECT_FALSE(StoreLicensing::licenseKeyMatches(QString(), id));
    EXPECT_FALSE(StoreLicensing::licenseKeyMatches(id, QString()));
}

TEST(Win32ControllersTest, PowerStatusStartRaisesNoChargerEvent) {
    PowerStatusController power;
    int events = 0;
    QObject::connect(&power, &PowerStatusController::chargerChanged, &power, [&events] { ++events; });

    power.start();
    power.refresh();
    QCoreApplication::processEvents();

    EXPECT_EQ(events, 0);
    EXPECT_GE(power.percent(), -1);
    EXPECT_LE(power.percent(), 100);
}

TEST(Win32ControllersTest, TaskbarWidgetPositionsStayOnTheSelectedScreen) {
    MonitorMapper monitors;
    TaskbarInfo taskbar(&monitors);
    taskbar.pinTopmost(nullptr);
    taskbar.pinAboveTaskbar(nullptr);
    const QRect screen = monitors.geometry(0);
    if(screen.isEmpty())
        GTEST_SKIP() << "No QScreen is available in the guiless test host.";

    constexpr int width = 220;
    constexpr int height = 40;
    for(int side : {0, 1, 2}) {
        const QPoint position = taskbar.widgetPosition(0, side, 0, width, height);
        EXPECT_GE(position.x(), screen.left());
        EXPECT_LE(position.x() + width, screen.right() + 1);
        EXPECT_GE(position.y(), screen.top());
        EXPECT_LE(position.y() + height, screen.bottom() + 1);
    }
}

TEST(Win32ControllersTest, TaskbarBackdropStartsDarkAndToleratesNullWindow) {
    TaskbarBackdrop backdrop;
    EXPECT_FALSE(backdrop.known());
    EXPECT_FALSE(backdrop.light());
    EXPECT_LT(backdrop.luminance(), 0.0);
    backdrop.sample(nullptr);
    EXPECT_FALSE(backdrop.known());
}

TEST(Win32ControllersTest, TaskbarBackdropFlipsToneAndNotifiesOnce) {
    TaskbarBackdrop backdrop;
    int notified = 0;
    QObject::connect(&backdrop, &TaskbarBackdrop::changed, &backdrop, [&notified] { ++notified; });

    backdrop.applyLuma(0.1);
    EXPECT_TRUE(backdrop.known());
    EXPECT_FALSE(backdrop.light());
    EXPECT_EQ(notified, 1);

    backdrop.applyLuma(0.1); // No movement. No signal.
    EXPECT_EQ(notified, 1);

    for(int i = 0; i < 10 && !backdrop.light(); ++i)
        backdrop.applyLuma(1.0);
    EXPECT_TRUE(backdrop.light());
    EXPECT_GE(notified, 2);
}

TEST(Win32ControllersTest, TaskbarBackdropReadableKeepsHueAndAlpha) {
    TaskbarBackdrop backdrop;
    const QColor white("#FFFFFF");
    const QColor black("#000000");
    EXPECT_LT(backdrop.readable(white, true).lightnessF(), 0.5);
    EXPECT_GT(backdrop.readable(black, false).lightnessF(), 0.5);
    EXPECT_EQ(backdrop.readable(white, false), white);
    EXPECT_EQ(backdrop.readable(black, true), black);

    QColor accent("#7FD6FF");
    accent.setAlphaF(0.5f);
    const QColor onLight = backdrop.readable(accent, true);
    EXPECT_NEAR(onLight.hueF(), accent.hueF(), 0.01);
    EXPECT_NEAR(onLight.alphaF(), 0.5, 0.01);
    EXPECT_LT(onLight.lightnessF(), accent.lightnessF());

    EXPECT_FALSE(backdrop.readable(QColor(), true).isValid());
}

class Win32ComTest : public ::testing::Test {
    protected:
        void SetUp() override {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        }
        void TearDown() override {
            CoUninitialize();
        }
};

TEST_F(Win32ComTest, VolumeMixerRefreshProducesValidSessions) {
    VolumeMixer mixer;
    mixer.refresh();
    for(const QVariant& entry : mixer.sessions()) {
        const QVariantMap m = entry.toMap();
        EXPECT_GE(m.value(QStringLiteral("volume")).toInt(), 0);
        EXPECT_LE(m.value(QStringLiteral("volume")).toInt(), 100);
        EXPECT_FALSE(m.value(QStringLiteral("name")).toString().isEmpty());
    }
}

TEST_F(Win32ComTest, AudioCaptureStartStopIsSafe) {
    AudioCapture capture(16);
    capture.start();
    capture.stop();
    EXPECT_FALSE(capture.active());
    EXPECT_EQ(capture.bands().size(), 16);
}

TEST_F(Win32ComTest, RightAlignedWidgetClearsEachMonitorsOwnTray) {
    MonitorMapper monitors;
    TaskbarInfo taskbar(&monitors);
    if(monitors.count() == 0)
        GTEST_SKIP() << "No QScreen is available in the guiless test host.";

    constexpr int width = 220;
    constexpr int height = 40;
    constexpr int right = static_cast<int>(mf::TaskbarSide::Right);
    for(int i = 0; i < monitors.count(); ++i) {
        const QRect screen = monitors.geometry(i);
        const QPoint position = taskbar.widgetPosition(i, right, 0, width, height);
        EXPECT_LT(position.x() + width, screen.right() + 1) << "monitor " << i;
        EXPECT_GE(position.x(), screen.left()) << "monitor " << i;
        EXPECT_GT(position.x() + width, screen.left() + screen.width() / 2) << "monitor " << i;
    }
}

TEST_F(Win32ComTest, WidgetPositionIsStableAcrossRapidPolls) {
    MonitorMapper monitors;
    TaskbarInfo taskbar(&monitors);
    if(monitors.count() == 0)
        GTEST_SKIP() << "No QScreen is available in the guiless test host.";

    const int last = monitors.count() - 1;
    const QPoint first = taskbar.widgetPosition(last, 2, 0, 220, 40);
    for(int i = 0; i < 20; ++i)
        EXPECT_EQ(taskbar.widgetPosition(last, 2, 0, 220, 40), first);
}
