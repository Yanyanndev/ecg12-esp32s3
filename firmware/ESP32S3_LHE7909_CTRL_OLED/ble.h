#ifndef BLE_H
#define BLE_H
#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include "ESP32S3_ADS1299_8CH_v2.h"

extern volatile bool deviceBLEConnected;
extern uint16_t bleBufferIndex; // 当前缓冲区写入位置
extern unsigned long lastBleSendTime; // 上次发送时间

void initializeBLE();
void sendBLEFrame(const uint8_t *frame);
void sendBLEBufferData();
void testBLEConnection();

#endif /* BLE_H */
