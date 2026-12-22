#include <gtest/gtest.h>

#include "BatteryProviders/WirelessReceiverProvider.h"

TEST(WirelessReceiverProviderTest, RecognizesKnownPresenceOnlyReceivers) {
    const mf::ReceiverProfile* g435 = wirelessReceiverProfile(0x046D, 0x0ADF);
    ASSERT_NE(g435, nullptr);
    EXPECT_EQ(g435->name, QStringLiteral("Logitech G435"));
    EXPECT_EQ(g435->category, QStringLiteral("headset"));

    const mf::ReceiverProfile* aula = wirelessReceiverProfile(0x3554, 0xFA09);
    ASSERT_NE(aula, nullptr);
    EXPECT_EQ(aula->name, QStringLiteral("AULA wireless keyboard"));
    EXPECT_EQ(aula->category, QStringLiteral("keyboard"));
}

TEST(WirelessReceiverProviderTest, RejectsUnsupportedAndWiredDeviceIds) {
    EXPECT_EQ(wirelessReceiverProfile(0x258A, 0x010C), nullptr);
    EXPECT_EQ(wirelessReceiverProfile(0x1A2C, 0x9407), nullptr);
    EXPECT_EQ(wirelessReceiverProfile(0x046D, 0xC539), nullptr);
}

TEST(WirelessReceiverProviderTest, KnowsTheWiredTwinOfTheAulaKeyboard) {
    const mf::ReceiverProfile* aula = wirelessReceiverProfile(0x3554, 0xFA09);
    ASSERT_NE(aula, nullptr);
    EXPECT_EQ(aula->wiredVendorId, 0x258A);
    EXPECT_EQ(aula->wiredProductId, 0x010C);
    EXPECT_EQ(wirelessReceiverProfileForWired(0x258A, 0x010C), aula);
    EXPECT_EQ(wirelessReceiverProfileForWired(0x258A, 0x010D), nullptr);
}

TEST(WirelessReceiverProviderTest, ReceiversWithoutACableModeDeclareNoTwin) {
    const mf::ReceiverProfile* g435 = wirelessReceiverProfile(0x046D, 0x0ADF);
    ASSERT_NE(g435, nullptr);
    EXPECT_EQ(g435->wiredVendorId, 0);
    EXPECT_EQ(g435->wiredProductId, 0);
}

TEST(WirelessReceiverProviderTest, ReceiverPresenceDoesNotProveDeviceConnection) {
    const mf::ReceiverProfile* profile = wirelessReceiverProfile(0x3554, 0xFA09);
    ASSERT_NE(profile, nullptr);
    const BatteryDeviceInfo device = receiverDevice(*profile);
    EXPECT_EQ(device.name, profile->name);
    EXPECT_FALSE(device.connectionStateKnown);
    EXPECT_EQ(device.physicalId, profile->name);
}

TEST(WirelessReceiverProviderTest, DecodesCapturedWirelessLinkReports) {
    const QByteArray connected = QByteArray::fromHex("130a010004020100000000000000000000000025");
    const QByteArray disconnected = QByteArray::fromHex("130a010004020000000000000000000000000024");
    ASSERT_TRUE(aulaReceiverConnectionState(connected).has_value());
    EXPECT_TRUE(*aulaReceiverConnectionState(connected));
    ASSERT_TRUE(aulaReceiverConnectionState(disconnected).has_value());
    EXPECT_FALSE(*aulaReceiverConnectionState(disconnected));
}

TEST(WirelessReceiverProviderTest, IgnoresOtherOrInvalidReports) {
    const QByteArray battery = QByteArray::fromHex("130a01000405641100000000000000000000009c");
    QByteArray invalid = QByteArray::fromHex("130a010004020100000000000000000000000025");
    EXPECT_FALSE(aulaReceiverConnectionState(battery).has_value());
    EXPECT_FALSE(aulaReceiverConnectionState(invalid.left(19)).has_value());
    invalid[19] = 0;
    EXPECT_FALSE(aulaReceiverConnectionState(invalid).has_value());
    invalid = QByteArray::fromHex("130a010004020200000000000000000000000026");
    EXPECT_FALSE(aulaReceiverConnectionState(invalid).has_value());
    invalid = QByteArray::fromHex("130a010004020101000000000000000000000026");
    EXPECT_FALSE(aulaReceiverConnectionState(invalid).has_value());
}
