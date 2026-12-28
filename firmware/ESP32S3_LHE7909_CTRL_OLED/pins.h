#ifndef PINS_H
#define PINS_H

// CTRL + AFE, verified from the 2026-11-18 PCB pad nets and U4 symbol.

// ADS1299引脚定义
const int drdyPin = 19;   // 数据就绪中断   U4 pad13 = IO19
const int misoPin = 20;  // SPI数据输入    U4 pad14 = IO20
const int mosiPin = 14;  // SPI数据输出    U4 pad22 = IO14
const int csPin = 12;    // SPI片选        U4 pad20 = IO12
const int startPin = 13; // 启动转换       U4 pad21 = IO13
const int sckPin = 11;   // SPI时钟        U4 pad19 = IO11
const int resetPin = 21; // ADC硬复位      U4 pad23 = IO21（新板 RESET 接到 MCU，必须主动拉高）

// 按键引脚定义
const int sw1Pin = 5;   // 模式切换
const int sw2Pin = 41;  // 上一个
const int sw3Pin = 2;   // 下一个
const int sw4Pin = 1;   // 通信模式切换
const int sleepPin = 0; // IO0作为休眠按键

// SD卡引脚定义（新板是 SDIO 走线，这里仍按 SPI 单线模式驱动）
const int sdMosiPin = 38; // SD卡MOSI（原理图 net=SDIO_CMD）   U4 pad31 = IO38
const int sdSckPin = 39;  // SD卡SCK （原理图 net=SDIO_CLK）   U4 pad32 = IO39
const int sdCsPin = 4;    // SD卡CS   U4 pad4 = IO4
const int sdMisoPin = 40; // SD卡MISO（原理图 net=SDIO_DATA0） U4 pad33 = IO40

// LED引脚定义
const int led1Pin = 48;   // LED1引脚
const int led2Pin = 45;   // LED2引脚

#endif // PINS_H
