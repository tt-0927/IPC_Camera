#pragma once

#include <string>

/*
 * BLE 配网对外标识和长期密钥文件必须由 GATT、认证模块及 ActionCode
 * 查询接口共用，避免二维码内容与设备实际服务配置不一致。
 */
#define BLE_PROVISIONING_PROTOCOL_VERSION 1
#define BLE_PROVISIONING_SERVICE_UUID "7A1E0001-7D8B-4F31-9E45-545650524F56"
#define BLE_SETUP_SECRET_FILE "/opt/course/config/ble_setup_secret"

inline std::string bleProvisioningName(const std::string &model, const std::string &serial)
{
#if CAP_BLUETOOTH_AT_UART
    // TL4G 使用 19 字节广播名，避开实机在 20 字节时出现的末位缺失。
    const std::string prefix = model.substr(0, 11) + "-";
    const std::size_t suffixLength = 7;
    return prefix + serial.substr(serial.size() > suffixLength ? serial.size() - suffixLength : 0);
#else
    return model + "-" + serial;
#endif
}
