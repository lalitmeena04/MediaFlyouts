#include <gtest/gtest.h>

#include <QJsonObject>
#include <QJsonArray>
#include <QtEndian>

#include "DiscordRpcProtocol.h"

TEST(DiscordRpcProtocolTest, EncodesAndReadsLittleEndianFrames) {
    const QByteArray payload = QByteArrayLiteral("{\"cmd\":\"READY\"}");
    QByteArray buffer = mf::discordRpcFrame(1, payload);
    ASSERT_EQ(buffer.left(8).toHex(), QByteArrayLiteral("010000000f000000"));

    mf::DiscordRpcFrame frame;
    QString error;
    EXPECT_EQ(mf::takeDiscordRpcFrame(&buffer, &frame, &error), mf::DiscordRpcReadResult::Ready);
    EXPECT_TRUE(error.isEmpty());
    EXPECT_EQ(frame.opcode, 1u);
    EXPECT_EQ(frame.payload, payload);
    EXPECT_TRUE(buffer.isEmpty());
}

TEST(DiscordRpcProtocolTest, KeepsIncompleteFramesBuffered) {
    QByteArray buffer = mf::discordRpcFrame(1, QByteArrayLiteral("{}"));
    mf::DiscordRpcFrame frame;
    buffer.chop(1);

    EXPECT_EQ(mf::takeDiscordRpcFrame(&buffer, &frame), mf::DiscordRpcReadResult::Incomplete);
    EXPECT_EQ(mf::takeDiscordRpcFrame(&buffer, &frame), mf::DiscordRpcReadResult::Incomplete);
}

TEST(DiscordRpcProtocolTest, RejectsOversizedFrames) {
    QByteArray buffer(8, '\0');
    auto* bytes = reinterpret_cast<uchar*>(buffer.data());
    qToLittleEndian<quint32>(1, bytes);
    qToLittleEndian<quint32>(1024 * 1024 + 1, bytes + 4);

    mf::DiscordRpcFrame frame;
    QString error;
    EXPECT_EQ(mf::takeDiscordRpcFrame(&buffer, &frame, &error), mf::DiscordRpcReadResult::Invalid);
    EXPECT_FALSE(error.isEmpty());
}

TEST(DiscordRpcProtocolTest, ParsesSelectedVoiceChannelAndDisconnect) {
    mf::DiscordVoiceChannel channel;
    QJsonObject object{{QStringLiteral("id"), QStringLiteral("channel-id")},
                       {QStringLiteral("name"), QStringLiteral("General")},
                       {QStringLiteral("guild_id"), QStringLiteral("guild-id")},
                       {QStringLiteral("type"), 2}};

    ASSERT_TRUE(mf::parseDiscordVoiceChannel(object, &channel));
    EXPECT_EQ(channel.id, QStringLiteral("channel-id"));
    EXPECT_EQ(channel.name, QStringLiteral("General"));
    EXPECT_EQ(channel.guildId, QStringLiteral("guild-id"));

    ASSERT_TRUE(mf::parseDiscordVoiceChannel(QJsonValue::Null, &channel));
    EXPECT_TRUE(channel.id.isEmpty());
    EXPECT_TRUE(channel.name.isEmpty());
}

TEST(DiscordRpcProtocolTest, IgnoresNonVoiceChannelsAndRejectsMalformedVoiceChannels) {
    mf::DiscordVoiceChannel channel;
    QJsonObject textChannel{{QStringLiteral("id"), QStringLiteral("channel-id")},
                            {QStringLiteral("name"), QStringLiteral("general")},
                            {QStringLiteral("type"), 0}};
    ASSERT_TRUE(mf::parseDiscordVoiceChannel(textChannel, &channel));
    EXPECT_TRUE(channel.id.isEmpty());

    QJsonObject stageChannel{{QStringLiteral("id"), QStringLiteral("stage-id")},
                             {QStringLiteral("name"), QStringLiteral("Announcements")},
                             {QStringLiteral("type"), 13}};
    ASSERT_TRUE(mf::parseDiscordVoiceChannel(stageChannel, &channel));
    EXPECT_EQ(channel.id, QStringLiteral("stage-id"));
    EXPECT_EQ(channel.name, QStringLiteral("Announcements"));

    QJsonObject groupCall{{QStringLiteral("id"), QStringLiteral("group-call-id")},
                          {QStringLiteral("name"), QStringLiteral("Friends")},
                          {QStringLiteral("type"), 3}};
    ASSERT_TRUE(mf::parseDiscordVoiceChannel(groupCall, &channel));
    EXPECT_EQ(channel.id, QStringLiteral("group-call-id"));

    QJsonObject malformed{{QStringLiteral("id"), QStringLiteral("channel-id")},
                          {QStringLiteral("type"), 2}};
    EXPECT_FALSE(mf::parseDiscordVoiceChannel(malformed, &channel));
    EXPECT_TRUE(channel.id.isEmpty());
}

TEST(DiscordRpcProtocolTest, ParsesParticipantAvatarsAndVoiceStates) {
    const QJsonObject user{{"id", "190320984123768832"}, {"username", "Username"}, {"global_name", "Display name"},
                           {"avatar", "a_b004ec1740a63ca06ae2e14c5cee11f3"}};
    const QJsonObject state{{"user", user}, {"nick", "Channel nickname"},
                            {"voice_state", QJsonObject{{"self_mute", true}, {"self_deaf", true}}}};
    mf::DiscordVoiceParticipant participant;
    ASSERT_TRUE(mf::parseDiscordVoiceParticipant(state, &participant));
    EXPECT_EQ(participant.name, QStringLiteral("Channel nickname"));
    EXPECT_EQ(participant.avatarUrl,
              QStringLiteral("https://cdn.discordapp.com/avatars/190320984123768832/a_b004ec1740a63ca06ae2e14c5cee11f3.png?size=64"));
    EXPECT_TRUE(participant.muted());
    EXPECT_FALSE(participant.locallyMuted);
    EXPECT_TRUE(participant.deafened);
    EXPECT_FALSE(participant.speaking);

    QJsonObject defaultUser = user;
    defaultUser.remove("avatar");
    ASSERT_TRUE(mf::parseDiscordVoiceParticipant(QJsonObject{{"user", defaultUser}}, &participant));
    EXPECT_EQ(participant.name, QStringLiteral("Display name"));
    EXPECT_EQ(participant.avatarUrl, QStringLiteral("https://cdn.discordapp.com/embed/avatars/4.png"));
    defaultUser.remove("global_name");
    defaultUser.insert("discriminator", "7479");
    ASSERT_TRUE(mf::parseDiscordVoiceParticipant(QJsonObject{{"user", defaultUser}}, &participant));
    EXPECT_EQ(participant.name, QStringLiteral("Username"));
    EXPECT_EQ(participant.avatarUrl, QStringLiteral("https://cdn.discordapp.com/embed/avatars/4.png"));
}

TEST(DiscordRpcProtocolTest, ParsesMembersAndRejectsMalformedSnapshots) {
    const QJsonObject member{{"user", QJsonObject{{"id", "190320984123768832"}, {"username", "Member"}}}};
    QJsonObject channelData{{"id", "channel"}, {"name", "General"}, {"type", 2},
                            {"voice_states", QJsonArray{member, member}}};
    mf::DiscordVoiceChannel channel;
    ASSERT_TRUE(mf::parseDiscordVoiceChannel(channelData, &channel));
    ASSERT_EQ(channel.participants.size(), 1);
    EXPECT_EQ(channel.participants[0].name, QStringLiteral("Member"));
    channelData.insert("voice_states", QJsonArray{QJsonObject{{"user", QJsonObject{{"id", "1"}}}}});
    QString error;
    EXPECT_FALSE(mf::parseDiscordVoiceChannel(channelData, &channel, &error));
    EXPECT_FALSE(error.isEmpty());
    EXPECT_TRUE(channel.id.isEmpty());
    EXPECT_TRUE(channel.participants.isEmpty());
    mf::DiscordVoiceParticipant participant;
    EXPECT_FALSE(mf::parseDiscordVoiceParticipant(
        QJsonObject{{"user", QJsonObject{{"id", "1"}, {"username", "Member"}, {"avatar", "../private"}}}},
        &participant, &error));
    EXPECT_FALSE(error.isEmpty());
}
