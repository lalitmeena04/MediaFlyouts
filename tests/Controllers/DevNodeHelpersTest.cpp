#include <gtest/gtest.h>

#include "BatteryProviders/DevNodeHelpers.h"

#include <initguid.h>
#include <devpkey.h>
#include <QStringList>

TEST(DevNodeHelpersTest, ParsesTwelveDigitHexAddress) {
    quint64 out = 0;
    ASSERT_TRUE(parseBluetoothAddressHex(QStringLiteral("A1B2C3D4E5F6"), out));
    EXPECT_EQ(out, 0xA1B2C3D4E5F6ULL);
}

TEST(DevNodeHelpersTest, HexParseIsCaseInsensitiveAndTrimsWhitespace) {
    quint64 upper = 0, lower = 0, padded = 0;
    ASSERT_TRUE(parseBluetoothAddressHex(QStringLiteral("0123456789AB"), upper));
    ASSERT_TRUE(parseBluetoothAddressHex(QStringLiteral("0123456789ab"), lower));
    ASSERT_TRUE(parseBluetoothAddressHex(QStringLiteral("  0123456789AB "), padded));
    EXPECT_EQ(upper, lower);
    EXPECT_EQ(upper, padded);
}

TEST(DevNodeHelpersTest, RejectsMalformedHexAddress) {
    quint64 out = 0xDEAD;
    EXPECT_FALSE(parseBluetoothAddressHex(QString(), out));
    EXPECT_FALSE(parseBluetoothAddressHex(QStringLiteral("not-hex"), out));
    EXPECT_FALSE(parseBluetoothAddressHex(QStringLiteral("0123456789ABC"), out)); // 13 digits
    EXPECT_FALSE(parseBluetoothAddressHex(QStringLiteral("12:34:56:78:9A:BC"), out));
    EXPECT_EQ(out, 0xDEADULL);
}

TEST(DevNodeHelpersTest, ConnectedCheckRejectsBadHexWithoutQuerying) {
    EXPECT_FALSE(bluetoothAddressConnected(QString()));
    EXPECT_FALSE(bluetoothAddressConnected(QStringLiteral("zz")));
}

TEST(DevNodeHelpersTest, ConnectedCheckIsFalseForNullAddress) {
    EXPECT_FALSE(bluetoothAddressConnected(quint64{0}));
}

TEST(DevNodeHelpersTest, InvalidDevInstFailsClosed) {
    constexpr DEVINST kBogus = 0xFFFFFFF0u;
    EXPECT_TRUE(devNodeStringProperty(kBogus, DEVPKEY_Device_FriendlyName).isEmpty());
    EXPECT_TRUE(devNodeContainerId(kBogus).isEmpty());
    EXPECT_FALSE(devNodeIsActive(kBogus));
}

TEST(DevNodeHelpersTest, FormatsContainerIdAsBracedGuid) {
    const GUID containerId = {0x01234567, 0x89AB, 0xCDEF, {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF}};
    EXPECT_EQ(formatDevNodeContainerId(containerId),
              QStringLiteral("{01234567-89AB-CDEF-0123-456789ABCDEF}"));
}

TEST(DevNodeHelpersTest, DeviceIdListStopsAtDoubleNull) {
    const wchar_t ids[] = L"USB\\VID_046D&PID_C52B\0USB\\VID_045E&PID_07A5\0";
    QStringList visited;
    forEachDeviceIdList(ids, [&](const QString& instanceId) {
        visited.append(instanceId);
    });

    EXPECT_EQ(visited, (QStringList{
        QStringLiteral("USB\\VID_046D&PID_C52B"),
        QStringLiteral("USB\\VID_045E&PID_07A5"),
    }));
}

TEST(DevNodeHelpersTest, DeviceIdListIgnoresNullInput) {
    int calls = 0;
    forEachDeviceIdList(nullptr, [&calls](const QString&) {
        ++calls;
    });
    EXPECT_EQ(calls, 0);
}
