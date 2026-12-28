#include "ble.h"

// BLE相关
const int BLE_BUFFER_PACKETS = 18;                                 // 缓冲区可以存储的数据包数量
const int BLE_BUFFER_SIZE = DATA_PACKET_SIZE * BLE_BUFFER_PACKETS; // 总缓冲区大小

// 添加BLE相关变量
BLECharacteristic *pCharacteristic;
static BLEServer *bleServer;
volatile bool deviceBLEConnected = false;

// 在全局变量部分添加BLE发送缓冲区定义
uint8_t bleBuffer[BLE_BUFFER_SIZE]; // BLE发送缓冲区
uint16_t bleBufferIndex = 0;        // 当前缓冲区写入位置

unsigned long lastBleSendTime = 0; // 上次发送时间

// 添加BLE服务回调类
class MyServerCallbacks : public BLEServerCallbacks
{
    void onConnect(BLEServer *pServer)
    {
        deviceBLEConnected = true;
    };

    void onDisconnect(BLEServer *pServer)
    {
        deviceBLEConnected = false;
        pServer->startAdvertising();
    }
};

// 添加BLE初始化函数
void initializeBLE()
{
    Serial.println("开始初始化BLE设备..."); // 添加调试信息
    BLEDevice::init("ESP32 EEG Device");
    BLEDevice::setMTU(517);
    BLEServer *pServer = BLEDevice::createServer();
    bleServer = pServer;
    pServer->setCallbacks(new MyServerCallbacks());

    BLEService *pService = pServer->createService(BLEUUID("6E400001-B5A3-F393-E0A9-E50E24DCCA9E"));

    pCharacteristic = pService->createCharacteristic(
        BLEUUID("6E400002-B5A3-F393-E0A9-E50E24DCCA9E"),
        BLECharacteristic::PROPERTY_READ |
            BLECharacteristic::PROPERTY_WRITE |
            BLECharacteristic::PROPERTY_NOTIFY |
            BLECharacteristic::PROPERTY_INDICATE);

    pCharacteristic->addDescriptor(new BLE2902());
    pService->start();
    pServer->getAdvertising()->start();

    Serial.println("BLE设备初始化成功"); // 添加调试信息
}

// Send the binary stream without exceeding the negotiated ATT payload.
static void notifySamples(uint16_t length)
{
    const uint16_t mtu = bleServer->getPeerMTU(bleServer->getConnId());
    const uint16_t payload = mtu > 3 ? mtu - 3 : 20;
    for (uint16_t offset = 0; offset < length && deviceBLEConnected;)
    {
        const uint16_t bytes = min(payload, uint16_t(length - offset));
        pCharacteristic->setValue(bleBuffer + offset, bytes);
        pCharacteristic->notify();
        offset += bytes;
    }
}

// 添加新的函数用于BLE数据打包和发送
void sendBLEFrame(const uint8_t *frame)
{
    if (!deviceBLEConnected)
        return;

    memcpy(bleBuffer + bleBufferIndex, frame, DATA_PACKET_SIZE);
    bleBufferIndex += DATA_PACKET_SIZE;

    // 缓冲区满时发送数据
    if (bleBufferIndex >= BLE_BUFFER_SIZE)
    {
        notifySamples(BLE_BUFFER_SIZE);
        bleBufferIndex = 0;
        lastBleSendTime = currentTime;
    }
}

// 添加新的BLE发送函数
void sendBLEBufferData() {
  if (commMode == BLE_MODE && deviceBLEConnected && bleBufferIndex > 0) {
    uint16_t packetsToSend = bleBufferIndex / DATA_PACKET_SIZE;
    if (packetsToSend > 0) {
      uint16_t bytesToSend = packetsToSend * DATA_PACKET_SIZE;
      notifySamples(bytesToSend);

      // 移动剩余数据到缓冲区开始
      if (bleBufferIndex > bytesToSend) {
        memmove(bleBuffer, &bleBuffer[bytesToSend], bleBufferIndex - bytesToSend);
      }
      bleBufferIndex -= bytesToSend;
    }
  }
}
