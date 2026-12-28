/*******************************************************************************
 * 项目名称：ESP32S3 ADS1299 8通道脑电采集系统
 *
 * 硬件平台：
 * - 主控：ESP32S3
 * - ADC：ADS1299（8通道24位生物电采集芯片）
 * - 显示：0.96寸OLED（SSD1306，I2C接口）
 * - 通信：串口/蓝牙双模式
 *
 * 开发平台：
 * - Arduino IDE
 * - ESP32S3 Arduino core
 *
 * 功能描述：
 * 1. 8通道同步采样，采样率最高250Hz
 * 2. 支持串口/蓝牙数据传输，可实时切换
 * 3. OLED显示系统状态和波形
 * 4. 三种显示模式：普通/调试/波形
 * 5. 支持实时采样率计算
 *
 * 引脚定义：
 * ADS1299:
 * - DRDY: GPIO3  (数据就绪中断)
 * - MISO: GPIO46 (SPI数据输入)
 * - MOSI: GPIO14 (SPI数据输出)
 * - CS  : GPIO12 (SPI片选)
 * - START: GPIO13 (启动转换)
 * - SCK : GPIO11 (SPI时钟)
 *
 * OLED:
 * - SDA: GPIO9  (I2C数据线)
 * - SCL: GPIO10 (I2C时钟线)
 *
 * 按键:
 * - SW1: GPIO36 (模式切换)
 * - SW2: GPIO41 (上一个)
 * - SW3: GPIO2  (下一个)
 * - SW4: GPIO1  (通信模式切换)
 *
 * 作者：LYY
 * 日期：2024.11.7
 * 版本：1.0
 ******************************************************************************/
#include "ESP32S3_ADS1299_8CH_v2.h"
#include "display.h"
#include "pins.h"
#include "key.h"
#include "ble.h"
// #include "wifi_module.h"
#include <soc/soc.h>
#include <soc/usb_serial_jtag_reg.h>

#include <SD.h>
#include <SPI.h>

// 设置相关变量
volatile SettingItem currentSetting = SETTING_NONE;

// 时间相关变量
unsigned long currentTime = 0;        // 当前系统时间
unsigned long lastRateUpdateTime = 0; // 采样率更新时间

// 采样相关变量
volatile uint32_t windowSampleCounter = 0; // 采样窗口计数器(中断修改)
volatile uint32_t totalSampleCount = 0;    // 总采样计数
static uint32_t sampleSequence = 0;
int currentSampleRate = 0;                 // 当前采样率

// 数据缓冲区相关变量
volatile SampleData sampleBuffer[BUFFER_SIZE]; // 采样数据缓冲区
volatile uint16_t writeIndex = 0;              // 写入位置
volatile uint16_t readIndex = 0;               // 读取位置
volatile bool bufferOverflow = false;          // 缓冲区溢出标志
volatile bool dataReady = false;               // 数据就绪标志

// SD卡相关变量
uint8_t sdWriteBuffer[SD_BLOCK_SIZE]; // SD写入缓冲区
volatile uint16_t sdBufferIndex = 0;  // SD缓冲区索引
static SDWriteStats sdStats;          // SD卡写入统计

// SD卡文件管理相关变量（全局变量，用于模式切换时管理）
File sdDataFile;                      // SD卡数据文件
bool sdFileOpened = false;            // SD卡文件是否已打开
uint32_t sdFileCounter = 0;           // SD卡文件计数器
uint32_t sdSampleCounter = 0;         // SD卡采样计数器

// ADS1299相关变量
ADS1299 ads; // ADS1299实例

// 通信相关变量
volatile CommMode commMode = BLE_MODE; // 开机进入 BLE 模式
SPIClass *hspi = NULL;                  // SPI实例指针

// 导联脱落检测相关变量
volatile DataSubMode dataSubMode = DATA_NORMAL; // 数据模式子模式
volatile bool leadOffDetectionEnabled = false;  // 导联脱落检测使能标志

// WIFI传输相关变量
bool wifiConnected = false;       // WIFI连接状态
bool wifiClientConnected = false; // 客户端连接状态

// 阻抗检测相关变量和常量
const float LEADOFF_CURRENT_NA = 10.0;     // 导联脱落检测电流 (nA) - 已调整为10.0nA
const float LEADOFF_FREQ_HZ = 31.2;        // 导联脱落检测频率 (Hz)
const float VREF_VOLTAGE = 2.4;            // ADC参考电压 (V)
const int IMPEDANCE_BUFFER_SIZE = 512;     // 阻抗计算缓冲区大小 (512样本)
const int IMPEDANCE_UPDATE_INTERVAL = 200; // 阻抗更新间隔 (ms)
float channelImpedance[8] = {0};           // 8个通道的阻抗值 (kΩ)
unsigned long lastImpedanceTime = 0;       // 上次阻抗计算时间

// 带通滤波器相关常量
const float SAMPLE_RATE = 250.0; // 采样率 (Hz)
const float CENTER_FREQ = 31.2;  // 中心频率 (Hz)
const float BANDWIDTH = 4.0;     // 带宽 (Hz)，允许31.2±2Hz

// 滚动阻抗检测缓冲区 (避免栈溢出)
static long impedanceDataBuffer[8][512]; // 静态分配，不占用栈空间
static int impedanceBufferIndex = 0;     // 当前缓冲区索引
static bool impedanceBufferFull = false; // 缓冲区是否已满

// 带通滤波器状态变量 (每个通道独立)
struct BandpassFilter
{
  float x1, x2;             // 输入历史
  float y1, y2;             // 输出历史
  float a0, a1, a2, b1, b2; // 滤波器系数
};
static BandpassFilter filters[8]; // 8个通道的滤波器

// 初始化带通滤波器
void initBandpassFilters()
{
  // 计算带通滤波器系数 (二阶Butterworth带通滤波器)
  float omega = 2.0 * PI * CENTER_FREQ / SAMPLE_RATE; // 归一化角频率
  float bw = BANDWIDTH / SAMPLE_RATE;                 // 归一化带宽
  float alpha = sin(omega) * sinh(log(2.0) / 2.0 * bw * omega / sin(omega));

  float cosw = cos(omega);
  float a0 = 1.0 + alpha;

  // 计算滤波器系数
  for (int i = 0; i < 8; i++)
  {
    filters[i].a0 = alpha / a0;
    filters[i].a1 = 0.0;
    filters[i].a2 = -alpha / a0;
    filters[i].b1 = -2.0 * cosw / a0;
    filters[i].b2 = (1.0 - alpha) / a0;

    // 初始化历史值
    filters[i].x1 = filters[i].x2 = 0.0;
    filters[i].y1 = filters[i].y2 = 0.0;
  }

  Serial.println("带通滤波器初始化完成");
}

// 带通滤波器处理函数
float bandpassFilter(int channel, float input)
{
  BandpassFilter *f = &filters[channel];

  // 计算输出
  float output = f->a0 * input + f->a1 * f->x1 + f->a2 * f->x2 - f->b1 * f->y1 - f->b2 * f->y2;

  // 更新历史值
  f->x2 = f->x1;
  f->x1 = input;
  f->y2 = f->y1;
  f->y1 = output;

  return output;
}

// SD卡相关函数声明
void flushSDBuffer(File &dataFile);
// bool testSDCard(); // 函数已注释，声明也注释掉

// SD卡文件管理函数实现
void closeSDCardFile()
{
  if (sdFileOpened && sdDataFile)
  {
    // 刷新剩余的缓冲区数据
    if (sdBufferIndex > 0)
    {
      Serial.printf("关闭文件前刷新缓冲区(%d bytes)...\n", sdBufferIndex);
      flushSDBuffer(sdDataFile);
    }
    
    // 关闭文件
    sdDataFile.close();
    sdFileOpened = false;
    Serial.println("SD卡文件已关闭");
  }
}

void resetSDCardFileState()
{
  // 重置文件状态，使下次进入SD卡模式时创建新文件
  sdFileOpened = false;
  sdSampleCounter = 0;
  Serial.println("SD卡文件状态已重置，下次将创建新文件");
}

// 中断服务函数
void IRAM_ATTR drdyInterrupt()
{
  const uint32_t sequence = sampleSequence++;
  const unsigned long timestamp = millis();
  // 计算下一个写入位置
  uint16_t nextWriteIndex = (writeIndex + 1) % BUFFER_SIZE;

  // 检查缓冲区是否已满
  if (nextWriteIndex != readIndex)
  {
    // 读取ADS1299数据
    ads.updateData();

    // 保存数据到缓冲区
    sampleBuffer[writeIndex].channelData[0] = ads.channelData[0]; // 状态字节
    for (int i = 1; i <= 8; i++)
    {
      sampleBuffer[writeIndex].channelData[i] = ads.channelData[i];
    }
    sampleBuffer[writeIndex].timestamp = timestamp;
    sampleBuffer[writeIndex].sequence = sequence;

    // 更新写入索引
    writeIndex = nextWriteIndex;

    // 更新采样计数
    windowSampleCounter = windowSampleCounter + 1; // 采样计数器
    totalSampleCount = totalSampleCount + 1;       // 累计总计数
  }
  else
  {
    bufferOverflow = true; // 标记缓冲区溢出
  }
}
// 在setup()函数中修改SD卡初始化部分
void setup()
{
  initializeSerial(); // 调用串口初始化函数

  initDisplay(); // 初始化显示

  initializeADS1299(); // 初始化ADS1299
  configureADS1299();  // 配置ADS1299

  initializeKeys(); // 初始化按键

  initWaveBuffer(); // 初始化波形缓冲区

  initBandpassFilters(); // 初始化阻抗检测带通滤波器

  initializeBLE(); // 调用BLE初始化函数

  // 设置初始采样率
  setSampleRate(currentSampleRateIndex);

  // 初始化SD卡
  Serial.println("\n=== 开始SD卡初始化 ===");
  Serial.println("配置SPI引脚:");
  Serial.printf("MOSI: %d\n", sdMosiPin);
  Serial.printf("MISO: %d\n", sdMisoPin);
  Serial.printf("SCK: %d\n", sdSckPin);
  Serial.printf("CS: %d\n", sdCsPin);

  hspi = new SPIClass(HSPI);
  hspi->begin(sdSckPin, sdMisoPin, sdMosiPin, sdCsPin);

  Serial.println("尝试初始化SD卡...");
  if (!SD.begin(sdCsPin, *hspi, 40000000))
  {
    Serial.println("SD卡 Card Init Failed");
    Serial.println("请检查:");
    Serial.println("1. SD卡是否正确插入");
    Serial.println("2. SPI引脚连接是否正确");
    Serial.println("3. SD卡是否损坏");

    showMessage("SD Card Init Failed!", 0, 20);
    delay(2000);
  }
  else
  {
    Serial.println("SD Init OK!");

    // 执行SD卡测试
    // if (testSDCard())
    // {
    //   Serial.println("SD卡功能测试全部通过!");
    //   showMessage("SD Card Test OK!", 0, 20);
    //   delay(1000);
    // }
    // else
    // {
    //   Serial.println("SD卡功能测试失败!");
    //   showMessage("SD Card Test Failed!", 0, 20);
    //   delay(2000);
    // }
  }

  startADSsampling();
}

void loop()
{
  currentTime = millis();

  // 处理按键事件
  switch (displayMode)
  {
  case NORMAL_MODE:
    handleNormalModeKeys();
    break;
  case DATA_MODE:
    handleDataModeKeys();
    break;
  case WAVE_MODE:
    handleWaveModeKeys();
    break;
  case FFT_MODE:
    handleFFTModeKeys();
    break;
  }
  handleSleepButton();

  // 处理缓冲区溢出警告
  if (bufferOverflow)
  {
    Serial.println("警告：数据缓冲区溢出！");
    bufferOverflow = false;
  }

  // 处理缓冲区中的数据
  while (readIndex != writeIndex)
  {
    // 创建临时变量来存 volatile 数据
    SampleData currentSample;
    memcpy(&currentSample, (const void *)&sampleBuffer[readIndex], sizeof(SampleData));

    // 如果导联脱落检测开启，更新滚动阻抗缓冲区
    if (leadOffDetectionEnabled)
    {
      for (int ch = 0; ch < 8; ch++)
      {
        impedanceDataBuffer[ch][impedanceBufferIndex] = currentSample.channelData[ch + 1];
      }
      impedanceBufferIndex = (impedanceBufferIndex + 1) % IMPEDANCE_BUFFER_SIZE;
      if (impedanceBufferIndex == 0)
      {
        impedanceBufferFull = true;
      }
    }

    if (displayMode == WAVE_MODE || displayMode == FFT_MODE)
    {
      // 更新波形显示缓冲区
      updateWaveBuffer(&currentSample);
    }

    // 发送数据
    sendData(currentSample);

    // 更新读取索引
    readIndex = (readIndex + 1) % BUFFER_SIZE;
  }

  // 更新采样率
  calculateSampleRate();

  // 更新显示
  updateDisplay();

  // 检查是否需要强制发送BLE缓冲区数据
  if (commMode == BLE_MODE && deviceBLEConnected && bleBufferIndex > 0)
  {
    if (currentTime - lastBleSendTime >= BLE_SEND_TIMEOUT)
    {
      // 发送当前缓冲区中的数据
      sendBLEBufferData();
      lastBleSendTime = currentTime;
    }
  }

  // // 处理WIFI客户端连接
  // if (commMode == WIFI_MODE)
  // {
  //   handleWiFiClient();
  // }

  // // 定期输出BLE状态信息（每10秒）
  // static unsigned long lastBleStatusTime = 0;
  // if (commMode == BLE_MODE && currentTime - lastBleStatusTime >= 10000)
  // {
  //   Serial.printf("BLE状态: 连接=%s, 缓冲区=%d字节\n",
  //                 deviceBLEConnected ? "是" : "否", bleBufferIndex);
  //   lastBleStatusTime = currentTime;
  // }

  // // 定期输出WIFI状态信息（每10秒）
  // static unsigned long lastWifiStatusTime = 0;
  // if (commMode == WIFI_MODE && currentTime - lastWifiStatusTime >= 10000)
  // {
  //   Serial.printf("WIFI状态: AP连接=%s, 客户端连接=%s\n",
  //                 wifiConnected ? "是" : "否", wifiClientConnected ? "是" : "否");
  //   lastWifiStatusTime = currentTime;
  // }

  // 定期刷新SD卡缓冲区（如果有打开的文件）
  static unsigned long lastFlushTime = 0;
  if (commMode == SDCARD_MODE && millis() - lastFlushTime >= 1000)
  {
    if (sdBufferIndex > 0 && sdFileOpened && sdDataFile)
    {
      Serial.printf("定期刷新缓冲区(%d bytes)...\n", sdBufferIndex);
      flushSDBuffer(sdDataFile);
    }
    lastFlushTime = millis();
  }

  // 阻抗检测现在在display.cpp的drawLeadOffMode函数中处理
}

void initializeADS1299()
{
  Serial.println("开始初始化ADS1299...");

  // 配置START引脚
  pinMode(startPin, OUTPUT);
  digitalWrite(startPin, LOW);

  // CTRL drives the AFE RESET net through the board-to-board connector.
  pinMode(resetPin, OUTPUT);
  digitalWrite(resetPin, LOW);
  delay(20);
  digitalWrite(resetPin, HIGH);
  delay(500);

  // 配置DRDY中断引脚
  // CTRL uses UART0 through CH343; release the native USB pads for DRDY/MISO.
  REG_CLR_BIT(USB_SERIAL_JTAG_CONF0_REG, USB_SERIAL_JTAG_USB_PAD_ENABLE);
  pinMode(drdyPin, INPUT);
  attachInterrupt(digitalPinToInterrupt(drdyPin), drdyInterrupt, FALLING);

  // 初始化ADS1299
  ads.setup(csPin, mosiPin, misoPin, sckPin);
  Serial.println("ADS1299引脚配置成功");

  // 等待ADS1299启动
  delay(100);

  // 配置ADS1299进行连续读
  ads.SDATAC(); // 停止连续读取模式
  Serial.println("已停止连续读取模式");
  delay(10);
}

// ADS1299配置函数优化
void configureADS1299()
{
  ads.SDATAC(); // 停止连续读取模式
  delay(10);

  // 基本配置
  // ads.WREG(CONFIG1, 0x96); // 250SPS采样率，
  ads.WREG(CONFIG1, 0x16); // 250SPS采样率，兼容LHE7909

  // ads.WREG(CONFIG2, 0xD0); // 内部参考电压开启
  ads.WREG(CONFIG2, 0xD8); // 内部参考电压开启，兼容LHE7909

  // ads.WREG(CONFIG3, 0xEC); // 内部偏置参考，偏置缓冲器开启
  ads.WREG(CONFIG3, 0xCC); // 兼容LHE7909，内部偏置参考，偏置缓冲器开启，ILEADOFF关闭

  // 通道配置
  // const uint8_t CHANNEL_CONFIG = 0x60; // 增益24，正常输入
  const uint8_t CHANNEL_CONFIG = 0x70; // 增益24，正常输入，兼容LHE7909
  for (int i = 1; i <= 8; i++)
  {
    ads.WREG(CH1SET + i - 1, CHANNEL_CONFIG);
  }

  // 偏置和导联检测配置
  ads.WREG(BIAS_SENSP, 0xFF); // 将全部信号送入BIAS生成器
  ads.WREG(BIAS_SENSN, 0xFF);

  // 其他配置
  // ads.WREG(CONFIG4, 0x00); // 关闭导联脱落比较器
  ads.WREG(CONFIG4, 0x01); // 关闭导联脱落比较器，兼容LHE7909

  // UserKey保护寄存器配置
  Serial.println("配置UserKey保护寄存器...");

  // 1. 解锁UserKey保护
  ads.WTREG(USERKEY, 0xAC); // 向USERKEY寄存器写入0xAC解锁
  delay(10);                // 等待解锁生效
  Serial.println("UserKey已解锁");

  // 2. 配置导联脱落频率寄存器
  ads.WTREG(LOFF_FREQ, 0x07); // 向LOFF_FREQ寄存器写入0x07
  delay(10);
  Serial.println("LOFF_FREQ寄存器已配置为0x07");

  // 3. 验证LOFF_FREQ寄存器配置
  ads.RTREG(LOFF_FREQ); // 读取LOFF_FREQ寄存器
  byte loffFreqValue = ads.getHighRegisterValue(LOFF_FREQ);
  Serial.printf("LOFF_FREQ寄存器读取值: 0x%02X\n", loffFreqValue);

  if (loffFreqValue == 0x07)
  {
    Serial.println("LOFF_FREQ寄存器配置验证成功");
  }
  else
  {
    Serial.printf("警告: LOFF_FREQ寄存器配置验证失败，期望0x07，实际0x%02X\n", loffFreqValue);
  }

  // 验证基本寄存器配置
  ads.RREG(0x00, 0x17);

  // 启动数采集
  ads.RDATAC();
  delay(10);
  // ads.START();
  // digitalWrite(startPin, HIGH);      // 通START引脚启动采样
  Serial.println("ADS1299配置成功"); // 添加调试信息
}

void startADSsampling()
{
  digitalWrite(startPin, HIGH);        // 通START引脚启动采样
  Serial.println("ADS1299采样已启动"); // 添加调试信息
}

void stopADSsampling()
{
  digitalWrite(startPin, LOW);         // 停止采样
  Serial.println("ADS1299采样已停止"); // 添加调试信息
}

void initializeSerial()
{
  Serial.begin(3000000); // 初始化串口通信
  while (!Serial)
    ;                               // 等待串口准备就绪
  Serial.println("串口初始化完成"); // 添加初始化确认信息
}

// 修改后的 flushSDBuffer 函数
void flushSDBuffer(File &dataFile)
{
  if (commMode == SDCARD_MODE && sdBufferIndex > 0 && dataFile)
  {
    unsigned long startTime = micros();

    size_t bytesWritten = dataFile.write(sdWriteBuffer, sdBufferIndex);

    unsigned long writeTime = micros() - startTime;

    // 更新统计信息
    sdStats.totalBytesWritten += bytesWritten;
    sdStats.flushCount++;

    // 如果写入字节数不匹配，记录错误
    if (bytesWritten != sdBufferIndex)
    {
      Serial.printf("SD写入警告: 预期写入%d字节, 实际写入%d字节\n",
                    sdBufferIndex, bytesWritten);
    }

    // 每秒更新一次写入速度
    if (millis() - sdStats.lastStatsTime >= 1000)
    {
      sdStats.writeSpeed = (sdStats.totalBytesWritten / 1024.0f) /
                           ((millis() - sdStats.lastStatsTime) / 1000.0f);

      // 打印写入统计信息
      Serial.printf("SD卡写入统计:\n");
      Serial.printf("- 总写入: %.2f KB\n", sdStats.totalBytesWritten / 1024.0f);
      Serial.printf("- 块写入次数: %d\n", sdStats.blockWriteCount);
      Serial.printf("- 缓冲区刷新次数: %d\n", sdStats.flushCount);
      Serial.printf("- 写入速度: %.2f KB/s\n", sdStats.writeSpeed);

      // 重置统计
      sdStats.totalBytesWritten = 0;
      sdStats.lastStatsTime = millis();
    }

    // 重置缓冲区索引
    sdBufferIndex = 0;

    // 确保数据写入到SD卡
    dataFile.flush();
  }
}

// 添加新的函数用于串口数据打包和发送
static void sendStreamFrame(CommMode mode, const uint8_t *frame)
{
  if (mode == BLE_MODE)
    sendBLEFrame(frame);
  else
    Serial.write(frame, DATA_PACKET_SIZE);
}

static void sendSamplesWithClock(CommMode mode, const SampleData &sample)
{
  static CommMode previousMode = COMM_NONE;
  static uint32_t previousSequence = 0;
  static uint32_t clockTime = 0;
  static uint16_t clockRate = 0;
  const uint32_t timestamp = sample.timestamp;
  const uint16_t rate = targetSampleRate;
  if (mode != previousMode)
    bleBufferIndex = 0;
  if (mode == BLE_MODE && !deviceBLEConnected)
  {
    previousMode = COMM_NONE;
    bleBufferIndex = 0;
    return;
  }
  if (mode != previousMode || rate != clockRate || sample.sequence != previousSequence + 1
      || timestamp - clockTime >= 64)
  {
    // The sequence, timer and rate describe the first sample after the marker.
    uint8_t marker[DATA_PACKET_SIZE] = {0xAB, CLOCK_FRAME_TYPE, 'E', 'C', 'G', '1'};
    marker[6] = rate & 0xFF;
    marker[7] = rate >> 8;
    for (uint8_t i = 0; i < 4; ++i)
    {
      marker[8 + i] = sample.sequence >> (8 * i);
      marker[12 + i] = timestamp >> (8 * i);
    }
    memcpy(marker + 26, FRAME_FOOTER, 2);
    sendStreamFrame(mode, marker);
    clockTime = timestamp;
    clockRate = rate;
  }
  previousMode = mode;
  previousSequence = sample.sequence;

  uint8_t dataPacket[DATA_PACKET_SIZE];
  memcpy(dataPacket, FRAME_HEADER, 2);
  int index = 2;
  for (int i = 1; i <= 8; i++)
  {
    long value = sample.channelData[i];
    dataPacket[index++] = value & 0xFF;
    dataPacket[index++] = (value >> 8) & 0xFF;
    dataPacket[index++] = (value >> 16) & 0xFF;
  }

  memcpy(&dataPacket[index], FRAME_FOOTER, 2);
  sendStreamFrame(mode, dataPacket);
}

void sendData(const SampleData &sample)
{
  const long *channelData = sample.channelData;
  const uint8_t FRAME_HEADER[] = {0xAB, 0xCD};
  const uint8_t FRAME_FOOTER[] = {0xDC, 0xBA};

  switch (commMode)
  {
  case COMM_NONE:
    break;
  case SERIAL_MODE:
  case BLE_MODE:
  {
    sendSamplesWithClock(commMode, sample);
    break;
  }

    // case WIFI_MODE:
    // {
    //   // 构建SampleData结构体用于WIFI传输
    //   SampleData wifiData;
    //   wifiData.timestamp = sampleBuffer[(readIndex - 1 + BUFFER_SIZE) % BUFFER_SIZE].timestamp;
    //   for (int i = 0; i <= 8; i++) {
    //     wifiData.channelData[i] = channelData[i];
    //   }
    //   sendDataOverWiFi(wifiData);
    //   break;
    // }

    case SDCARD_MODE:
    {
      const uint32_t SAMPLES_PER_FILE = 60000;

      if (!sdFileOpened)
      {
        if (sdBufferIndex > 0 && sdDataFile)
        {
          Serial.println("切换文件前刷新缓冲区...");
          flushSDBuffer(sdDataFile);
        }

        char fileName[32];
        sprintf(fileName, "/ECG_%d.txt", sdFileCounter++);
        Serial.printf("创建新文件: %s\n", fileName);

        sdDataFile = SD.open(fileName, FILE_WRITE);
        if (sdDataFile)
        {
          // 写入CSV文件头
          sdDataFile.println("Timestamp(ms),CH1,CH2,CH3,CH4,CH5,CH6,CH7,CH8");
          sdFileOpened = true;
          sdSampleCounter = 0;
          sdBufferIndex = 0;
          Serial.printf("文件创建成功\n");
        }
        else
        {
          Serial.printf("错误: 无法创建文件 %s\n", fileName);
          return;
        }
      }

      if (sdFileOpened)
      {
        // 获取当前样本的时间戳
        unsigned long timestamp = sampleBuffer[(readIndex - 1 + BUFFER_SIZE) % BUFFER_SIZE].timestamp;

        // 格式化数据为CSV格式,使用结构体中的时间戳
        int written = snprintf((char *)sdWriteBuffer + sdBufferIndex,
                               SD_BLOCK_SIZE - sdBufferIndex,
                               "%lu,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld\n",
                               timestamp,
                               channelData[1], channelData[2], channelData[3], channelData[4],
                               channelData[5], channelData[6], channelData[7], channelData[8]);

        if (written > 0)
        {
          sdBufferIndex = sdBufferIndex + written;
        }

        if (sdBufferIndex >= SD_BLOCK_SIZE - PACKET_SIZE)
        {
          Serial.printf("缓冲区已满(%d bytes), 执行写入...\n", sdBufferIndex);
          flushSDBuffer(sdDataFile);
          sdStats.blockWriteCount++;
        }

        sdSampleCounter++;

        if (sdSampleCounter >= SAMPLES_PER_FILE)
        {
          Serial.printf("达到文件样本数限制(%d), 准备创建新文件\n", SAMPLES_PER_FILE);

          if (sdBufferIndex > 0)
          {
            Serial.printf("写入剩余数据(%d bytes)...\n", sdBufferIndex);
            flushSDBuffer(sdDataFile);
          }

          Serial.printf("关闭当前文件\n");
          sdDataFile.close();
          sdFileOpened = false;
        }
      }
      break;
    }
  }
}

// 添加采样率设置函数
void setSampleRate(uint8_t rateIndex)
{
  if (rateIndex < sizeof(SAMPLE_RATES) / sizeof(SAMPLE_RATES[0]))
  {
    const bool wasRunning = digitalRead(startPin) == HIGH;
    detachInterrupt(digitalPinToInterrupt(drdyPin));
    digitalWrite(startPin, LOW);
    currentSampleRateIndex = rateIndex;
    targetSampleRate = SAMPLE_RATES[currentSampleRateIndex];

    // 更新ADS1299采样率设置
    ads.SDATAC(); // 停止连续读取模式
    delay(10);
    ads.WREG(CONFIG1, SAMPLE_RATE_REGS[currentSampleRateIndex]); // 设置新的采样率
    delay(10);
    ads.RDATAC(); // 恢复连续读取模式

    // 重置采样率计算相关变量
    windowSampleCounter = 0;
    lastRateUpdateTime = millis();
    currentSampleRate = SAMPLE_RATES[currentSampleRateIndex];

    // 重新初始化FFT
    reinitializeFFT();

    // 重置波形缓冲区
    initWaveBuffer();

    // 重置数据缓冲区
    writeIndex = 0;
    readIndex = 0;
    bufferOverflow = false;
    bleBufferIndex = 0;
    attachInterrupt(digitalPinToInterrupt(drdyPin), drdyInterrupt, FALLING);
    if (wasRunning)
      digitalWrite(startPin, HIGH);
  }
}

// // 修改SD卡测试函数，添加更详细的调试信息
// bool testSDCard()
// {
//   char testFileName[] = "/test.txt";
//   const char testData[] = "SD Card Test Data";
//   bool testResult = true;
//   String readData;

//   Serial.println("\n=== 开始SD卡测试 ===");

//   // 检查SD卡类型
//   uint8_t cardType = SD.cardType();
//   Serial.print("SD卡类型: ");
//   switch (cardType)
//   {
//   case CARD_NONE:
//     Serial.println("未检测到SD卡");
//     return false;
//   case CARD_MMC:
//     Serial.println("MMC");
//     break;
//   case CARD_SD:
//     Serial.println("SDSC");
//     break;
//   case CARD_SDHC:
//     Serial.println("SDHC");
//     break;
//   default:
//     Serial.println("未知");
//     break;
//   }

//   // 获取SD卡信息
//   uint64_t cardSize = SD.cardSize() / (1024 * 1024);
//   Serial.printf("SD卡容量: %lluMB\n", cardSize);
//   Serial.printf("总空间: %lluMB\n", SD.totalBytes() / (1024 * 1024));
//   Serial.printf("已用空间: %lluMB\n", SD.usedBytes() / (1024 * 1024));

//   // 写入测试
//   Serial.println("\n--- 开始写入测试 ---");
//   Serial.printf("尝试创建文件: %s\n", testFileName);

//   File testFile = SD.open(testFileName, FILE_WRITE);
//   if (testFile)
//   {
//     Serial.println("文件创建成功");
//     Serial.printf("写入测试数据: %s\n", testData);
//     size_t bytesWritten = testFile.println(testData);
//     testFile.close();

//     if (bytesWritten > 0)
//     {
//       Serial.printf("成功写入 %d 字节\n", bytesWritten);
//     }
//     else
//     {
//       Serial.println("写入数据失败");
//       testResult = false;
//     }
//   }
//   else
//   {
//     Serial.println("创建文件失败");
//     Serial.println("可能的原因:");
//     Serial.println("1. SD卡写保护");
//     Serial.println("2. 文件系统错误");
//     Serial.println("3. SD卡未正确格式化");
//     return false;
//   }

//   // 读取测试
//   Serial.println("\n--- 开始读取测试 ---");
//   testFile = SD.open(testFileName);
//   if (testFile)
//   {
//     Serial.printf("文件大小: %d 字节\n", testFile.size());
//     Serial.println("读取文件内容:");
//     while (testFile.available())
//     {
//       readData += (char)testFile.read();
//     }
//     testFile.close();
//     Serial.printf("读取到的数据: %s\n", readData.c_str());

//     // 验证数据
//     if (readData.indexOf(testData) == -1)
//     {
//       Serial.println("数据验证失败 - 读取的数据与写入的数据不匹配");
//       testResult = false;
//     }
//     else
//     {
//       Serial.println("数据验证成功");
//     }
//   }
//   else
//   {
//     Serial.println("打开文件进行读取失败");
//     return false;
//   }

//   // 删除测试文件
//   Serial.println("\n--- 清理测试文件 ---");
//   if (!SD.remove(testFileName))
//   {
//     Serial.println("删除测试文件失败");
//     testResult = false;
//   }
//   else
//   {
//     Serial.println("测试文件删除成功");
//   }

//   Serial.println("\n=== SD卡测试完成 ===");
//   Serial.printf("测试结果: %s\n", testResult ? "通过" : "失败");

//   return testResult;
// }

// 添加进入休眠模式的函数
void enterSleepMode()
{
  // 停止ADS1299采样
  stopADSsampling();
  ads.SDATAC();
  shutdownDisplay();
  delay(10);
  // 进入深度睡眠
  esp_deep_sleep_start();
}

// 高地址寄存器读写测试函数
void testHighAddressRegisters()
{
  Serial.println("=== 高地址寄存器读写测试 ===");

  // 测试1: UserKey解锁测试
  Serial.println("测试1: UserKey解锁");
  ads.WTREG(USERKEY, 0xAC);
  delay(10);

  // 测试2: LOFF_FREQ寄存器读写测试
  Serial.println("测试2: LOFF_FREQ寄存器读写");

  // 写入测试值
  ads.WTREG(LOFF_FREQ, 0x07);
  delay(10);

  // 读取验证
  ads.RTREG(LOFF_FREQ);
  byte readValue = ads.getHighRegisterValue(LOFF_FREQ);
  Serial.printf("LOFF_FREQ写入0x07，读取0x%02X，%s\n",
                readValue, (readValue == 0x07) ? "成功" : "失败");

  // 测试3: 多寄存器读写测试
  Serial.println("测试3: 多寄存器读写测试");

  // 测试地址范围 (假设从0x180开始的几个寄存器)
  uint16_t testAddr = 0x180;
  byte testValues[] = {0x11, 0x22, 0x33, 0x44};
  byte readBuffer[4];

  // 写入多个寄存器
  for (int i = 0; i < 4; i++)
  {
    ads.WTREG(testAddr + i, testValues[i]);
    delay(5);
  }

  // 批量读取
  ads.RTREG(testAddr, 3); // 读取4个寄存器 (numRegistersMinusOne = 3)
  ads.getHighRegisterValues(testAddr, readBuffer, 4);

  // 验证结果
  bool allMatch = true;
  for (int i = 0; i < 4; i++)
  {
    Serial.printf("地址0x%04X: 写入0x%02X，读取0x%02X，%s\n",
                  testAddr + i, testValues[i], readBuffer[i],
                  (testValues[i] == readBuffer[i]) ? "匹配" : "不匹配");
    if (testValues[i] != readBuffer[i])
    {
      allMatch = false;
    }
  }

  Serial.printf("多寄存器读写测试: %s\n", allMatch ? "全部成功" : "部分失败");

  // 测试4: 边界测试
  Serial.println("测试4: 边界测试");

  // 测试最大地址
  uint16_t maxAddr = 8191; // 13位寻址的最大值
  ads.WTREG(maxAddr, 0xFF);
  delay(10);
  ads.RTREG(maxAddr);
  byte maxAddrValue = ads.getHighRegisterValue(maxAddr);
  Serial.printf("最大地址0x%04X测试: 写入0xFF，读取0x%02X\n", maxAddr, maxAddrValue);

  Serial.println("=== 高地址寄存器测试完成 ===");
}

void enableLeadOffDetection()
{
  if (!leadOffDetectionEnabled)
  {
    ads.SDATAC(); // 停止连续读取模式
    delay(10);

    // 配置导联脱落检测参数
    ads.WREG(LOFF, 0x01); // LOFF寄存器: 使能导联脱落检测，交流模式，10.0nA

    // 使能所有通道的正负端导联脱落检测
    ads.WREG(LOFF_SENSP, 0xFF); // 使能CH1-CH8正端检测
    ads.WREG(LOFF_SENSN, 0x01); // 使能CH1-CH8负端检测

    delay(10);
    ads.RDATAC(); // 恢复连续读取模式

    // 重置滚动阻抗缓冲区
    impedanceBufferIndex = 0;
    impedanceBufferFull = false;

    leadOffDetectionEnabled = true;
    Serial.println("导联脱落检测已启用");
  }
}

void disableLeadOffDetection()
{
  if (leadOffDetectionEnabled)
  {
    ads.SDATAC(); // 停止连续读取模式
    delay(10);

    // 禁用导联脱落检测
    ads.WREG(LOFF, 0x00);       // 禁用导联脱落检测
    ads.WREG(LOFF_SENSP, 0x00); // 禁用正端检测
    ads.WREG(LOFF_SENSN, 0x00); // 禁用负端检测

    delay(10);
    ads.RDATAC(); // 恢复连续读取模式

    // 重置滚动阻抗缓冲区
    impedanceBufferIndex = 0;
    impedanceBufferFull = false;

    leadOffDetectionEnabled = false;
    Serial.println("导联脱落检测已禁用");
  }
}

// 阻抗检测功能实现

// 计算8个通道的阻抗值 (使用滚动缓冲区和带通滤波器方法)
void calculateImpedance()
{
  // 检查滚动缓冲区是否有足够数据
  if (!impedanceBufferFull)
  {
    // 缓冲区未满，将所有通道阻抗设为无效值
    for (int ch = 0; ch < 8; ch++)
    {
      channelImpedance[ch] = -1.0;
    }
    return;
  }

  // 对每个通道进行带通滤波器阻抗计算
  for (int ch = 0; ch < 8; ch++)
  {
    channelImpedance[ch] = calculateChannelImpedanceBandpass(ch + 1, impedanceDataBuffer[ch], IMPEDANCE_BUFFER_SIZE);
  }
}

// 使用带通滤波器计算单个通道的阻抗值
float calculateChannelImpedanceBandpass(int channel, long *dataBuffer, int bufferSize)
{
  if (bufferSize < 64)
  {
    return -1.0;
  }

  // 重置滤波器状态
  filters[channel - 1].x1 = filters[channel - 1].x2 = 0.0;
  filters[channel - 1].y1 = filters[channel - 1].y2 = 0.0;

  // 对数据进行带通滤波
  float filteredSum = 0.0;
  float filteredSumSquares = 0.0;
  int validSamples = 0;

  for (int i = 0; i < bufferSize; i++)
  {
    // 将ADC数据转换为浮点数
    float input = (float)dataBuffer[i];

    // 应用带通滤波器
    float filtered = bandpassFilter(channel - 1, input);

    // 跳过前20个样本，让滤波器稳定
    if (i >= 20)
    {
      filteredSum += filtered;
      filteredSumSquares += filtered * filtered;
      validSamples++;
    }
  }

  if (validSamples < 50)
  {
    return -1.0;
  }

  // 计算滤波后信号的RMS值
  float mean = filteredSum / validSamples;
  float variance = (filteredSumSquares / validSamples) - (mean * mean);
  float rms = sqrt(variance + mean * mean); // 总RMS

  // 将滤波器输出转换为电压
  const float ADC_RESOLUTION = 16777216.0; // 2^24
  const float GAIN = 24.0;
  const float LSB_VOLTAGE = (VREF_VOLTAGE * 2) / (ADC_RESOLUTION * GAIN);

  float voltageRMS = rms * LSB_VOLTAGE;

  // 计算阻抗 Z = V / I
  float currentAmps = LEADOFF_CURRENT_NA * 1e-9; // 10.0nA转换为安培

  if (currentAmps <= 0 || voltageRMS <= 0)
  {
    return -1.0;
  }

  float impedanceOhms = voltageRMS / currentAmps;
  float impedanceKOhms = impedanceOhms / 1000.0;

  // 限制合理范围
  if (impedanceKOhms < 0)
    impedanceKOhms = 0;
  if (impedanceKOhms > 1000)
    impedanceKOhms = 1000;

  return impedanceKOhms;
}

// 保留原来的时域方法作为备用
float estimateChannelImpedance(int channel, long *dataBuffer, int bufferSize)
{
  if (bufferSize < 32)
  {
    return -1.0;
  }

  // 计算信号的均值
  long sum = 0;
  for (int i = 0; i < bufferSize; i++)
  {
    sum += dataBuffer[i];
  }
  long mean = sum / bufferSize;

  // 计算RMS值
  double sumSquares = 0;
  for (int i = 0; i < bufferSize; i++)
  {
    double diff = (double)(dataBuffer[i] - mean);
    sumSquares += diff * diff;
  }
  float rms = sqrt(sumSquares / bufferSize);

  // 转换为电压和阻抗
  const float ADC_RESOLUTION = 16777216.0;
  const float GAIN = 24.0;
  const float LSB_VOLTAGE = (VREF_VOLTAGE * 2) / (ADC_RESOLUTION * GAIN);

  float voltageRMS = rms * LSB_VOLTAGE;
  float currentAmps = LEADOFF_CURRENT_NA * 1e-9;
  float impedanceOhms = voltageRMS / currentAmps;
  float impedanceKOhms = impedanceOhms / 1000.0;

  if (impedanceKOhms < 0)
    impedanceKOhms = 0;
  if (impedanceKOhms > 1000)
    impedanceKOhms = 1000;

  return impedanceKOhms;
}

// 打印阻抗值到串口 (简化版)
void printImpedanceValues()
{
  static unsigned long lastPrintTime = 0;

  Serial.println("=== 阻抗检测结果 ===");
  for (int ch = 0; ch < 8; ch++)
  {
    const char *status;
    if (channelImpedance[ch] < 0)
    {
      status = "无效";
    }
    else if (channelImpedance[ch] < 10)
    {
      status = "优秀";
    }
    else if (channelImpedance[ch] < 25)
    {
      status = "良好";
    }
    else if (channelImpedance[ch] < 50)
    {
      status = "一般";
    }
    else
    {
      status = "较差";
    }
    Serial.printf("CH%d: %.1fkΩ (%s)\n", ch + 1, channelImpedance[ch], status);
  }
  Serial.println("==================");
  lastPrintTime = millis();
}

// 带通滤波器方案不需要额外的缓冲区管理函数
