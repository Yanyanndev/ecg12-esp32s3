#ifndef ESP32S3_ADS1299_8CH_V2_H
#define ESP32S3_ADS1299_8CH_V2_H

#include <Arduino.h>
#include "ADS1299.h"

// 采样数据结构体
struct SampleData
{
    long channelData[9];     // 通道数据(0:状态字节, 1-8:通道数据)
    unsigned long timestamp; // 采样时间戳
    uint32_t sequence;       // ADC 数据就绪序号
};

// SD卡写入统计结构体
struct SDWriteStats
{
    uint32_t totalBytesWritten = 0;  // 总写入字节数
    uint32_t blockWriteCount = 0;    // 块写入次数
    uint32_t flushCount = 0;         // 缓冲区刷新次数
    unsigned long lastStatsTime = 0; // 上次统计时间
    float writeSpeed = 0;            // 写入速度(KB/s)
};

// 显示模式枚举
enum DisplayMode
{
    NORMAL_MODE = 0,   // 普通显示模式
    DATA_MODE = 1,     // 数据显示模式
    WAVE_MODE = 2,     // 波形显示模式
    FFT_MODE = 3,      // 新增FFT模式
    DISPLAY_MODE_COUNT // 自动计数显示模式数量
};

// 数据模式子模式枚举
enum DataSubMode
{
    DATA_NORMAL = 0,    // 普通数据显示
    DATA_LEADOFF = 1,   // 导联脱落检测模式
    DATA_SUB_MODE_COUNT // 自动计数子模式数量
};

// 添加设置相关枚举和变量
enum SettingItem
{
    SETTING_NONE = 0,
    SETTING_MODE = 1,
    SETTING_RATE = 2
};

// 添加采样率枚举和相关变量
enum SampleRateSetting
{
    SPS_250 = 250,
    SPS_500 = 500,
    SPS_1000 = 1000,
    SPS_2000 = 2000,
    SPS_4000 = 4000,
    SPS_8000 = 8000,
};

// 通信模式枚举
enum CommMode
{
    COMM_NONE = 0,
    SERIAL_MODE = 1, // 串口模式
    BLE_MODE = 2,    // 蓝牙模式
    SDCARD_MODE = 3, // SD卡模式
    WIFI_MODE = 4,   // WIFI传输模式
    COMM_MODE_COUNT  // 自动计数通信模式数量
};

// 通信相关常量
const unsigned long BLE_SEND_TIMEOUT = 100;  // 100ms超时发送
const int DATA_PACKET_SIZE = 28;             // 单个数据包大小: 8通道 * 3字节 + 帧头(2) + 帧尾(2)
const uint8_t FRAME_HEADER[] = {0xAB, 0xCD}; // 帧头
const uint8_t FRAME_FOOTER[] = {0xDC, 0xBA}; // 帧尾
const uint8_t CLOCK_FRAME_TYPE = 0xCE;     // AB CE，独立于 28 字节采样帧

// 采样率相关常量
const SampleRateSetting SAMPLE_RATES[] = {SPS_250, SPS_500, SPS_1000, SPS_2000, SPS_4000, SPS_8000}; // 采样率设置
const uint8_t SAMPLE_RATE_REGS[] = {0x96, 0x95, 0x94, 0x93, 0x92, 0x91};                             // 采样率配置值
const int SAMPLE_WINDOW = 1000;                                                                      // 用于计算采样率的采样窗口，单位为ms

// 缓冲区相关常量
const int BUFFER_SIZE = 512;                          // 数据环形缓冲区大小
extern volatile SampleData sampleBuffer[BUFFER_SIZE]; // 采样缓冲区
extern volatile uint16_t readIndex;                   // 读取索引

// SD卡相关常量
const uint16_t SD_BLOCK_SIZE = 512; // SD卡块大小
const uint16_t PACKET_SIZE = 64;    // 数据包大小

// 采样计数相关变量
extern volatile uint32_t sampleCounter;       // 使用volatile因为在中断中修改
extern volatile uint32_t windowSampleCounter; // 使用volatile因为在中断中修改
extern volatile uint32_t totalSampleCount;    // 使用32位无符号整型以存储大的计数值

// 时间和状态相关变量
extern unsigned long lastRateUpdateTime; // 采样率更新时间
extern unsigned long currentTime;        // 当前系统时间
extern int currentSampleRate;            // 当前采样率
extern volatile bool deviceBLEConnected; // BLE连接状态
extern volatile CommMode commMode;       // 开机使用 BLE 模式
extern volatile SettingItem currentSetting;

// 导联脱落检测相关变量
extern volatile DataSubMode dataSubMode; // 数据模式子模式
extern volatile bool leadOffDetectionEnabled;     // 导联脱落检测使能标志

// WIFI传输相关变量
extern bool wifiConnected;               // WIFI连接状态
extern bool wifiClientConnected;        // 客户端连接状态

// ADS1299相关函数声明
void initializeADS1299();
void configureADS1299();
void startADSsampling();
void stopADSsampling();

// 串口初始化函数声明
void initializeSerial();

// 数据处理相关函数声明
void sendData(const SampleData &sample);

// SD卡文件管理函数声明
void closeSDCardFile();
void resetSDCardFileState();

// 采样率设置函数声明
void setSampleRate(uint8_t rateIndex);

// 进入休眠模式函数声明
void enterSleepMode();

// 导联脱落检测相关函数声明
void enableLeadOffDetection();
void disableLeadOffDetection();
void configureLeadOffDetection();

// 阻抗检测相关函数声明
void calculateImpedance();
void printImpedanceValues();
void initBandpassFilters();
float bandpassFilter(int channel, float input);
float calculateChannelImpedanceBandpass(int channel, long* dataBuffer, int bufferSize);
float estimateChannelImpedance(int channel, long* dataBuffer, int bufferSize);

// 带通滤波器方案不需要额外的缓冲区管理函数

// WIFI传输相关函数声明 (暂未实现)
// void initWiFi();
// void handleWiFiClient();
// void sendDataOverWiFi(const SampleData& data);

#endif // ESP32S3_ADS1299_8CH_V2_H
