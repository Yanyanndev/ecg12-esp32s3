//
//  ADS1299.h
//
//  Created by Conor Russomanno on 6/17/13.
//

#ifndef ____ADS1299__
#define ____ADS1299__

#include <stdio.h>
#include <Arduino.h>
#include <pgmspace.h>
#include "ADS1299Definitions.h"
#include <SPI.h>

class ADS1299
{
public:
    void setup(int _CS, int _MOSI = -1, int _MISO = -1, int _SCK = -1);

    // ADS1299 SPI Command Definitions (Datasheet, Pg. 35)
    // System Commands
    void WAKEUP();
    void STANDBY();
    void RESET();
    void START();
    void STOP();

    // Data Read Commands
    void RDATAC();
    void SDATAC();
    void RDATA();

    // Register Read/Write Commands
    void getDeviceID();
    void RREG(byte _address);
    void RREG(byte _address, byte _numRegistersMinusOne); // to read multiple consecutive registers (Datasheet, pg. 38)

    void printRegisterName(byte _address);

    void WREG(byte _address, byte _value);                             //
    void WREG(byte _address, byte _value, byte _numRegistersMinusOne); //

    // 高地址寄存器读写命令 (扩展功能)
    void RTREG(uint16_t _address);                                     // 从高地址寄存器读取单个
    void RTREG(uint16_t _address, byte _numRegistersMinusOne);         // 从高地址寄存器读取多个
    void WTREG(uint16_t _address, byte _value);                        // 向高地址寄存器写入单个
    void WTREG(uint16_t _address, byte _value, byte _numRegistersMinusOne); // 向高地址寄存器写入多个

    // 高地址寄存器读取结果获取
    byte getHighRegisterValue(uint16_t _address);                      // 获取指定高地址寄存器的值
    void getHighRegisterValues(uint16_t _address, byte* _buffer, byte _numRegisters); // 获取多个高地址寄存器的值

    void updateData();

    //------------------------//
    void attachInterrupt();
    void detachInterrupt(); // Default
    void begin();           // Default
    void end();
    void setBitOrder(uint8_t);
    void setDataMode(uint8_t);
    void setClockDivider(uint8_t);
    //------------------------//

    float tCLK;

    // 添加SPI配置方法
    void setSPISettings(uint32_t speedHz, uint8_t bitOrder, uint8_t dataMode);

    // 公共数据访问变量
    long channelData[9]; // 索引0存储状态位，1-8存储通道数据

    // 添加readRegister方法声明
    uint8_t readRegister(byte registerAddress);

private:
    int MOSI, MISO, SCK, CS;
    // 添加SPI设置成员变量
    uint32_t spiSpeed;
    uint8_t spiBitOrder;
    uint8_t spiDataMode;
    SPIClass *spi = NULL; // 添加SPI对象指针
};

#endif