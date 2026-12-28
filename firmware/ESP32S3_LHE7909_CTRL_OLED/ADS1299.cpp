//
//  ADS1299.cpp
//
//  Created by Conor Russomanno on 6/17/13.
//

#include "pins_arduino.h"
#include "ADS1299.h"
#include <SPI.h>

void ADS1299::setup(int _CS, int _MOSI, int _MISO, int _SCK)
{
    // 保存引脚配置
    CS = _CS;
    MOSI = _MOSI;
    MISO = _MISO;
    SCK = _SCK;

    // 初始化FSPI
    spi = new SPIClass(FSPI);

    if (MOSI >= 0 && MISO >= 0 && SCK >= 0)
    {
        spi->begin(SCK, MISO, MOSI, CS); // 使用自定义引脚
    }
    else
    {
        spi->begin(); // 使用默认SPI引脚
    }

    // 设置默认SPI参数
    spiSpeed = 20000000; // 20MHz
    spiBitOrder = MSBFIRST;
    spiDataMode = SPI_MODE1;

    // 配置SPI参数
    spi->setFrequency(spiSpeed);
    spi->setDataMode(spiDataMode); // Set the SPI data mode to 0
    spi->setBitOrder(spiBitOrder);

    // 配置控制引脚
    pinMode(CS, OUTPUT);
    digitalWrite(CS, HIGH);

    tCLK = 0.000666; // 666 ns (Datasheet, pg. 8)
}

void ADS1299::setSPISettings(uint32_t speedHz, uint8_t bitOrder, uint8_t dataMode)
{
    spiSpeed = speedHz;
    spiBitOrder = bitOrder;
    spiDataMode = dataMode;

    // 配置SPI参数
    spi->setFrequency(spiSpeed);
    spi->setDataMode(spiDataMode); // Set the SPI data mode to 0
    spi->setBitOrder(spiBitOrder);
}

// System Commands
void ADS1299::WAKEUP()
{
    digitalWrite(CS, LOW);
    spi->transfer(_WAKEUP);
    digitalWrite(CS, HIGH);
    delay(4.0 * tCLK);
}
void ADS1299::STANDBY()
{
    digitalWrite(CS, LOW);
    spi->transfer(_STANDBY);
    digitalWrite(CS, HIGH);
}
void ADS1299::RESET()
{
    digitalWrite(CS, LOW);
    spi->transfer(_RESET);
    delay(10);
    //    delay(18.0*tCLK); //must wait 18 tCLK cycles to execute this command (Datasheet, pg. 35)
    digitalWrite(CS, HIGH);
}
void ADS1299::START()
{
    digitalWrite(CS, LOW);
    spi->transfer(_START);
    digitalWrite(CS, HIGH);
}
void ADS1299::STOP()
{
    digitalWrite(CS, LOW);
    spi->transfer(_STOP);
    digitalWrite(CS, HIGH);
}
// Data Read Commands
void ADS1299::RDATAC()
{
    digitalWrite(CS, LOW);
    spi->transfer(_RDATAC);
    digitalWrite(CS, HIGH);
}
void ADS1299::SDATAC()
{
    digitalWrite(CS, LOW);
    spi->transfer(_SDATAC);
    digitalWrite(CS, HIGH);
}
void ADS1299::RDATA()
{
    digitalWrite(CS, LOW);
    spi->transfer(_RDATA);
    digitalWrite(CS, HIGH);
}

// Register Read/Write Commands
void ADS1299::getDeviceID()
{
    digitalWrite(CS, LOW);           // Low to communicated
    spi->transfer(_SDATAC);          // SDATAC
    spi->transfer(_RREG);            // RREG
    spi->transfer(0x00);             // Asking for 1 byte
    byte data = spi->transfer(0x00); // byte to read (hopefully 0b???11110)
    spi->transfer(_RDATAC);          // turn read data continuous back on
    digitalWrite(CS, HIGH);          // Low to communicated
    Serial.println(data, BIN);
}

void ADS1299::RREG(byte _address)
{
    byte opcode1 = _RREG + _address; // 001rrrrr; _RREG = 00100000 and _address = rrrrr
    digitalWrite(CS, LOW);           // Low to communicated
    spi->transfer(_SDATAC);          // SDATAC
    spi->transfer(opcode1);          // RREG
    spi->transfer(0x00);             // opcode2
    byte data = spi->transfer(0x00); // returned byte should match default of register map unless edited manually (Datasheet, pg.39)
    printRegisterName(_address);
    Serial.print("0x");
    if (_address < 16)
        Serial.print("0");
    Serial.print(_address, HEX);
    Serial.print(", ");
    Serial.print("0x");
    if (data < 16)
        Serial.print("0");
    Serial.print(data, HEX);
    Serial.print(", ");
    for (byte j = 0; j < 8; j++)
    {
        Serial.print(bitRead(data, 7 - j), BIN);
        if (j != 7)
            Serial.print(", ");
    }
    spi->transfer(_RDATAC); // turn read data continuous back on
    digitalWrite(CS, HIGH); // High to end communication
    Serial.println();
}

void ADS1299::RREG(byte _address, byte _numRegistersMinusOne)
{
    byte opcode1 = _RREG + _address;      // 001rrrrr; _RREG = 00100000 and _address = rrrrr
    digitalWrite(CS, LOW);                // Low to communicated
    spi->transfer(_SDATAC);               // SDATAC
    spi->transfer(opcode1);               // RREG
    spi->transfer(_numRegistersMinusOne); // opcode2
    for (byte i = 0; i <= _numRegistersMinusOne; i++)
    {
        byte data = spi->transfer(0x00); // returned byte should match default of register map unless previously edited manually (Datasheet, pg.39)
        printRegisterName(i);
        Serial.print("0x");
        if (i < 16)
            Serial.print("0"); // lead with 0 if value is between 0x00-0x0F to ensure 2 digit format
        Serial.print(i, HEX);
        Serial.print(", ");
        Serial.print("0x");
        if (data < 16)
            Serial.print("0"); // lead with 0 if value is between 0x00-0x0F to ensure 2 digit format
        Serial.print(data, HEX);
        Serial.print(", ");
        for (byte j = 0; j < 8; j++)
        {
            Serial.print(bitRead(data, 7 - j), BIN);
            if (j != 7)
                Serial.print(", ");
        }
        Serial.println();
    }
    spi->transfer(_RDATAC); // turn read data continuous back on
    digitalWrite(CS, HIGH); // High to end communication
}

void ADS1299::WREG(byte _address, byte _value)
{
    byte opcode1 = _WREG + _address; // 001rrrrr; _RREG = 00100000 and _address = rrrrr
    digitalWrite(CS, LOW);           // Low to communicated
    spi->transfer(_SDATAC);          // SDATAC
    spi->transfer(opcode1);
    spi->transfer(0x00);
    spi->transfer(_value);
    spi->transfer(_RDATAC);
    digitalWrite(CS, HIGH); // Low to communicated
    Serial.print("Register 0x");
    Serial.print(_address, HEX);
    Serial.println(" modified.");
}
//
// void ADS1299::WREG(byte _address, byte _value, byte _numRegistersMinusOne) {
//
//}

void ADS1299::updateData()
{
    digitalWrite(CS, LOW);
    long dataPacket;

    spi->beginTransaction(SPISettings(spiSpeed, spiBitOrder, spiDataMode));
    for (int i = 0; i < 9; i++)
    {
        dataPacket = 0;
        for (int j = 0; j < 3; j++)
        {
            byte dataByte = spi->transfer(0x00);
            dataPacket = (dataPacket << 8) | dataByte;
        }
        channelData[i] = dataPacket;
    }
    spi->endTransaction();
    digitalWrite(CS, HIGH);

    // reformat the numbers
    for (int i = 0; i < 9; i++)
    {
        if (bitRead(channelData[i], 23) == 1)
        {
            channelData[i] |= 0xFF000000;
        }
        else
        {
            channelData[i] &= 0x00FFFFFF;
        }
    }
}

// String-Byte converters for RREG and WREG
void ADS1299::printRegisterName(byte _address)
{
    if (_address == ID)
    {
        Serial.print("ID, ");
    }
    else if (_address == CONFIG1)
    {
        Serial.print("CONFIG1, ");
    }
    else if (_address == CONFIG2)
    {
        Serial.print("CONFIG2, ");
    }
    else if (_address == CONFIG3)
    {
        Serial.print("CONFIG3, ");
    }
    else if (_address == LOFF)
    {
        Serial.print("LOFF, ");
    }
    else if (_address == CH1SET)
    {
        Serial.print("CH1SET, ");
    }
    else if (_address == CH2SET)
    {
        Serial.print("CH2SET, ");
    }
    else if (_address == CH3SET)
    {
        Serial.print("CH3SET, ");
    }
    else if (_address == CH4SET)
    {
        Serial.print("CH4SET, ");
    }
    else if (_address == CH5SET)
    {
        Serial.print("CH5SET, ");
    }
    else if (_address == CH6SET)
    {
        Serial.print("CH6SET, ");
    }
    else if (_address == CH7SET)
    {
        Serial.print("CH7SET, ");
    }
    else if (_address == CH8SET)
    {
        Serial.print("CH8SET, ");
    }
    else if (_address == BIAS_SENSP)
    {
        Serial.print("BIAS_SENSP, ");
    }
    else if (_address == BIAS_SENSN)
    {
        Serial.print("BIAS_SENSN, ");
    }
    else if (_address == LOFF_SENSP)
    {
        Serial.print("LOFF_SENSP, ");
    }
    else if (_address == LOFF_SENSN)
    {
        Serial.print("LOFF_SENSN, ");
    }
    else if (_address == LOFF_FLIP)
    {
        Serial.print("LOFF_FLIP, ");
    }
    else if (_address == LOFF_STATP)
    {
        Serial.print("LOFF_STATP, ");
    }
    else if (_address == LOFF_STATN)
    {
        Serial.print("LOFF_STATN, ");
    }
    else if (_address == GPIO)
    {
        Serial.print("GPIO, ");
    }
    else if (_address == MISC1)
    {
        Serial.print("MISC1, ");
    }
    else if (_address == MISC2)
    {
        Serial.print("MISC2, ");
    }
    else if (_address == CONFIG4)
    {
        Serial.print("CONFIG4, ");
    }
}

uint8_t ADS1299::readRegister(byte registerAddress)
{
    byte opcode1 = _RREG + registerAddress; // 组合读取命令和寄存器地址
    uint8_t result;

    digitalWrite(CS, LOW);        // 开始通信
    spi->transfer(_SDATAC);       // 停止连续读取模式
    spi->transfer(opcode1);       // 发送读取命令
    spi->transfer(0x00);          // 读取1个寄存器
    result = spi->transfer(0x00); // 读取寄存器值
    spi->transfer(_RDATAC);       // 恢复连续读取模式
    digitalWrite(CS, HIGH);       // 结束通信

    return result;
}

// 高地址寄存器读写命令实现

// 高地址寄存器读取缓冲区
static byte highRegisterBuffer[256];
static uint16_t lastReadAddress = 0;
static byte lastReadCount = 0;

// RTREG: 从高地址寄存器读取单个
void ADS1299::RTREG(uint16_t _address)
{
    RTREG(_address, 0); // 读取1个寄存器 (numRegistersMinusOne = 0)
}

// RTREG: 从高地址寄存器读取多个
void ADS1299::RTREG(uint16_t _address, byte _numRegistersMinusOne)
{
    // 检查地址范围 (13位寻址，0-8191)
    if (_address > 8191) {
        Serial.println("错误: RTREG地址超出范围 (0-8191)");
        return;
    }

    // 检查寄存器数量范围 (最大256个)
    if (_numRegistersMinusOne > 255) {
        Serial.println("错误: RTREG寄存器数量超出范围 (最大256个)");
        return;
    }

    // 构建OPCODE
    // OPCODE1: 100r_rrrr (高5位地址)
    byte opcode1 = 0x80 | ((_address >> 8) & 0x1F); // 100r_rrrr

    // OPCODE2: aaaa_aaaa (低8位地址)
    byte opcode2 = _address & 0xFF;

    // OPCODE3: nnnn_nnnn (寄存器数量-1)
    byte opcode3 = _numRegistersMinusOne;

    digitalWrite(CS, LOW);           // 开始通信
    spi->transfer(_SDATAC);          // 停止连续读取模式
    spi->transfer(opcode1);          // 发送OPCODE1
    spi->transfer(opcode2);          // 发送OPCODE2
    spi->transfer(opcode3);          // 发送OPCODE3

    // 读取寄存器值
    for (int i = 0; i <= _numRegistersMinusOne; i++) {
        highRegisterBuffer[i] = spi->transfer(0x00);
    }

    spi->transfer(_RDATAC);          // 恢复连续读取模式
    digitalWrite(CS, HIGH);          // 结束通信

    // 保存读取信息
    lastReadAddress = _address;
    lastReadCount = _numRegistersMinusOne + 1;

    Serial.printf("RTREG: 从地址0x%04X读取%d个寄存器\n", _address, lastReadCount);
}

// WTREG: 向高地址寄存器写入单个
void ADS1299::WTREG(uint16_t _address, byte _value)
{
    WTREG(_address, _value, 0); // 写入1个寄存器 (numRegistersMinusOne = 0)
}

// WTREG: 向高地址寄存器写入多个
void ADS1299::WTREG(uint16_t _address, byte _value, byte _numRegistersMinusOne)
{
    // 检查地址范围 (13位寻址，0-8191)
    if (_address > 8191) {
        Serial.println("错误: WTREG地址超出范围 (0-8191)");
        return;
    }

    // 检查寄存器数量范围 (最大256个)
    if (_numRegistersMinusOne > 255) {
        Serial.println("错误: WTREG寄存器数量超出范围 (最大256个)");
        return;
    }

    // 构建OPCODE
    // OPCODE1: 101r_rrrr (高5位地址)
    byte opcode1 = 0xA0 | ((_address >> 8) & 0x1F); // 101r_rrrr

    // OPCODE2: aaaa_aaaa (低8位地址)
    byte opcode2 = _address & 0xFF;

    // OPCODE3: nnnn_nnnn (寄存器数量-1)
    byte opcode3 = _numRegistersMinusOne;

    digitalWrite(CS, LOW);           // 开始通信
    spi->transfer(_SDATAC);          // 停止连续读取模式
    spi->transfer(opcode1);          // 发送OPCODE1
    spi->transfer(opcode2);          // 发送OPCODE2
    spi->transfer(opcode3);          // 发送OPCODE3

    // 写入寄存器值 (对于多个寄存器，都写入相同的值)
    for (int i = 0; i <= _numRegistersMinusOne; i++) {
        spi->transfer(_value);
    }

    spi->transfer(_RDATAC);          // 恢复连续读取模式
    digitalWrite(CS, HIGH);          // 结束通信

    Serial.printf("WTREG: 向地址0x%04X写入%d个寄存器，值=0x%02X\n",
                  _address, _numRegistersMinusOne + 1, _value);
}

// 获取指定高地址寄存器的值
byte ADS1299::getHighRegisterValue(uint16_t _address)
{
    // 检查是否在最近读取的范围内
    if (_address >= lastReadAddress && _address < (lastReadAddress + lastReadCount)) {
        uint16_t index = _address - lastReadAddress;
        return highRegisterBuffer[index];
    }

    // 如果不在范围内，重新读取
    RTREG(_address);
    return highRegisterBuffer[0];
}

// 获取多个高地址寄存器的值
void ADS1299::getHighRegisterValues(uint16_t _address, byte* _buffer, byte _numRegisters)
{
    if (_buffer == NULL || _numRegisters == 0) {
        Serial.println("错误: getHighRegisterValues参数无效");
        return;
    }

    // 检查是否需要重新读取
    bool needRead = false;
    if (_address < lastReadAddress ||
        (_address + _numRegisters) > (lastReadAddress + lastReadCount)) {
        needRead = true;
    }

    if (needRead) {
        // 重新读取所需的寄存器
        RTREG(_address, _numRegisters - 1);
    }

    // 复制数据到用户缓冲区
    uint16_t startIndex = _address - lastReadAddress;
    for (int i = 0; i < _numRegisters; i++) {
        _buffer[i] = highRegisterBuffer[startIndex + i];
    }
}
