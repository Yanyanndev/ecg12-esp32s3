#include "display.h"
#include <U8g2lib.h>
#include <Wire.h>
#include <arduinoFFT.h>

// 外部变量声明
extern volatile SampleData sampleBuffer[];
extern volatile uint16_t readIndex;
extern volatile DataSubMode dataSubMode;
extern float channelImpedance[8]; // 阻抗数据

// 外部函数声明
extern void calculateImpedance();
extern void printImpedanceValues();

// 创建U8g2显示对象 (使用硬件I2C)
U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);

// 显示更新间隔常量
const int DISPLAY_UPDATE_NORMAL = 100; // 普通模式显示更新间隔 (ms)
const int DISPLAY_UPDATE_WAVE = 20;    // 波形模式显示更新间隔 (ms)
const int DISPLAY_UPDATE_FFT = 50;     // FFT模式显示更新间隔 (ms)

// 波形显示区域常量
const int WAVE_TOP = 14;                            // 波形区域顶部位置
const int WAVE_BOTTOM = 52;                         // 波形区域底部位置
const int WAVE_LEFT = 2;                            // 波形区域左边界
const int WAVE_RIGHT = 126;                         // 波形区域右边界
const int WAVE_POINTS = WAVE_RIGHT - WAVE_LEFT + 1; // 波形点数
const int WAVE_HEIGHT = WAVE_BOTTOM - WAVE_TOP;     // 波形高度

// Retain 8.192 s in a time-indexed ring, irrespective of the ADC rate.
const uint32_t WAVE_BIN_MS = 4;
const uint32_t WAVE_BIN_COUNT = 2048;
const uint32_t WAVE_TICK_MASK = UINT32_MAX / WAVE_BIN_MS;
struct WaveBin
{
    uint32_t tick;
    int32_t minimum;
    int32_t maximum;
};
static WaveBin waveBins[WAVE_BIN_COUNT];

// 时间窗口相关常量
const uint16_t TIME_WINDOWS[] = {500, 1000, 2000, 5000}; // 可选时间窗口(ms)

// FFT相关常量
const uint16_t FFT_SAMPLES = 256;                 // FFT采样点数，必须是2的幂
const double SAMPLING_FREQUENCY = 250;            // 默认采样频率
const uint8_t FFT_DISPLAY_POINTS = 200;           // FFT显示点数（对应0-100Hz）
const uint16_t FFT_RANGES[] = {25, 50, 100, 200}; // 可选频率范围(Hz)
const float PEAK_THRESHOLD = 0.5;                 // 显著频率的阈值
const int MAX_PEAKS = 3;                          // 最多显示的峰值数量

static int32_t fftSamples[FFT_SAMPLES];
static uint16_t fftWriteIndex = 0;
static uint16_t fftSampleCount = 0;

// 显示相关变量
volatile uint8_t displayMode = 0;
uint8_t currentChannel = 1;  // 当前显示的通道
int32_t displayMaxValue = 0; // 显示用的最大值
int32_t displayMinValue = 0; // 显示用的最小值

// 时间窗口变量
volatile uint8_t currentTimeWindowIndex = 1;                       // 当前时间窗口索引
uint16_t displayTimeWindow = TIME_WINDOWS[currentTimeWindowIndex]; // 当前显示时间窗口(ms)

// 采样率相关变量
unsigned long lastSampleTime = 0;
volatile uint8_t currentSampleRateIndex = 0;                 // 默认使用250Hz
int targetSampleRate = SAMPLE_RATES[currentSampleRateIndex]; // 目标采样率

// FFT相关变量
double vReal[FFT_SAMPLES];
double vImag[FFT_SAMPLES];
// arduinoFFT 2.x 是模板类，必须显式给出类型参数（原来写成 ArduinoFFT 会报
// "invalid use of template-name 'ArduinoFFT' without an argument list"）
ArduinoFFT<double> FFT = ArduinoFFT<double>(vReal, vImag, FFT_SAMPLES, SAMPLING_FREQUENCY);
double fftDisplayBuffer[FFT_DISPLAY_POINTS];
double fftMaxValue = 1.0;                                    // FFT显示的最大值，用于自适应缩放
volatile uint8_t currentFFTRangeIndex = 2;                   // 默认使用100Hz (索引2)
uint16_t displayFFTRange = FFT_RANGES[currentFFTRangeIndex]; // 当前显示频率范围(Hz)

void initDisplay()
{
    Serial.println("开始初始化OLED显示..."); // 添加调试信息

    Wire.setClock(400000); // 配置I2C速率为400kHz
    Wire.begin(9, 10);     // SDA=9, SCL=10
    u8g2.begin();
    u8g2.setFont(u8g2_font_6x12_tr); // 设置字体
    u8g2.clearBuffer();
    u8g2.drawStr(0, 10, "ECG Device");
    u8g2.drawStr(0, 25, "Initializing...");
    u8g2.sendBuffer();
}

void initWaveBuffer()
{
    for (auto &bin : waveBins)
        bin.tick = UINT32_MAX;
    fftWriteIndex = 0;
    fftSampleCount = 0;
    displayMaxValue = displayMinValue = 0;
    memset(fftDisplayBuffer, 0, sizeof(fftDisplayBuffer));
}

void switchDisplayMode()
{
    // 保存当前DATA_MODE的子模式状态
    static DataSubMode savedDataSubMode = DATA_NORMAL;
    static bool savedLeadOffEnabled = false;

    // 如果当前是DATA_MODE，保存子模式状态
    if (displayMode == DATA_MODE)
    {
        savedDataSubMode = dataSubMode;
        savedLeadOffEnabled = leadOffDetectionEnabled;
        Serial.printf("保存DATA_MODE状态: 子模式=%d, 检测开启=%s\n",
                      savedDataSubMode, savedLeadOffEnabled ? "是" : "否");
    }

    displayMode = (displayMode + 1) % DISPLAY_MODE_COUNT; // 在三种模式间循环切换：0(普通) -> 1(Debug) -> 2(波形)
    Serial.printf("切换到显示模式: %d\n", displayMode);

    // 如果切换到波形模式初始化波形缓区
    if (displayMode == WAVE_MODE || displayMode == FFT_MODE)
    {
        initWaveBuffer(); // 使用之前创建的初始化函数
    }
    // 如果切换回DATA_MODE，恢复子模式状态
    else if (displayMode == DATA_MODE)
    {
        dataSubMode = savedDataSubMode;
        Serial.printf("恢复DATA_MODE状态: 子模式=%d, 需要重启检测=%s\n",
                      dataSubMode, (dataSubMode == DATA_LEADOFF && savedLeadOffEnabled) ? "是" : "否");

        // 如果之前是导联脱落模式且检测是开启的，重新启用检测
        if (dataSubMode == DATA_LEADOFF && savedLeadOffEnabled)
        {
            enableLeadOffDetection();
            Serial.println("已重新启用导联脱落检测");
        }
    }
}

void channelUp()
{
    if (displayMode == WAVE_MODE || displayMode == FFT_MODE)
    {
        // 在波形模式和FFT模式下向上切换通道
        currentChannel = currentChannel < 8 ? currentChannel + 1 : 1;
        // 重置波形缓冲区
        initWaveBuffer();
    }
}

void channelDown()
{
    if (displayMode == WAVE_MODE || displayMode == FFT_MODE)
    {
        // 在波形模式和FFT模式下向下切换通道
        currentChannel = currentChannel > 1 ? currentChannel - 1 : 8;
        // 重置波形缓冲区
        initWaveBuffer();
    }
}

void switchTimeWindow()
{
    if (displayMode == WAVE_MODE)
    {
        // 在波形模式下切换时间窗口
        currentTimeWindowIndex = (currentTimeWindowIndex + 1) % (sizeof(TIME_WINDOWS) / sizeof(TIME_WINDOWS[0]));
        displayTimeWindow = TIME_WINDOWS[currentTimeWindowIndex];
    }
}

void switchFFTRange()
{
    if (displayMode == FFT_MODE)
    {
        // 在FFT模式下切换频率范围
        currentFFTRangeIndex = (currentFFTRangeIndex + 1) % (sizeof(FFT_RANGES) / sizeof(FFT_RANGES[0]));
        displayFFTRange = FFT_RANGES[currentFFTRangeIndex];
    }
}

void updateWaveBuffer(const SampleData *currentSample)
{
    const int32_t value = currentSample->channelData[currentChannel];
    if (displayMode == FFT_MODE)
    {
        fftSamples[fftWriteIndex] = value;
        fftWriteIndex = (fftWriteIndex + 1) % FFT_SAMPLES;
        if (fftSampleCount < FFT_SAMPLES)
            ++fftSampleCount;
        return;
    }
    const uint32_t tick = currentSample->timestamp / WAVE_BIN_MS;
    auto &bin = waveBins[tick % WAVE_BIN_COUNT];
    if (bin.tick != tick)
        bin = {tick, value, value};
    else
    {
        bin.minimum = min(bin.minimum, value);
        bin.maximum = max(bin.maximum, value);
    }
}

void updateDisplay()
{
    static unsigned long lastDisplayUpdate = 0;

    // 根据显示模式确定更新间隔
    unsigned long updateInterval;
    if (displayMode == WAVE_MODE)
    {
        updateInterval = (unsigned long)displayTimeWindow / WAVE_POINTS;
        updateInterval = constrain(updateInterval, 10, 50);
    }
    else if (displayMode == FFT_MODE)
    {
        updateInterval = DISPLAY_UPDATE_FFT; // FFT模式下更新间隔100ms
    }
    else
    {
        updateInterval = DISPLAY_UPDATE_NORMAL;
    }

    if (currentTime - lastDisplayUpdate < updateInterval)
    {
        return;
    }

    u8g2.clearBuffer();

    switch (displayMode)
    {
    case NORMAL_MODE:
        drawNormalMode();
        break;
    case DATA_MODE:
        drawDataMode();
        break;
    case WAVE_MODE:
        drawWaveMode();
        break;
    case FFT_MODE:
        drawFFTMode();
        break;
    }

    u8g2.sendBuffer();
    lastDisplayUpdate = currentTime;
}

void drawNormalMode()
{
    // 绘制基本框
    u8g2.drawFrame(0, 0, 128, 64);
    u8g2.drawBox(0, 0, 128, 12);

    // 反色显示标题
    u8g2.setDrawColor(0);
    u8g2.drawStr(4, 10, "ECG Monitor");
    u8g2.setDrawColor(1);

    // 左侧按键功能提示
    u8g2.drawVLine(32, 12, 52);
    u8g2.drawStr(4, 24, "Mode");
    u8g2.drawStr(4, 36, "Prev");
    u8g2.drawStr(4, 48, "Next");
    u8g2.drawStr(4, 60, "Func");

    // 右侧状态信息
    const char *statusStr = deviceBLEConnected ? "BLE Connected" : "BLE Waiting...";
    u8g2.drawStr(36, 24, statusStr);

    char buffer[32];

    // 显示通信模式，根据是否被选中显示不同效果
    const char *modeStr;
    switch (commMode)
    {
    case COMM_NONE:
        modeStr = "None";
        break;
    case SERIAL_MODE:
        modeStr = "Serial";
        break;
    case BLE_MODE:
        modeStr = "BLE";
        break;
    case SDCARD_MODE:
        modeStr = "SD Card";
        break;
    case WIFI_MODE:
        modeStr = "WiFi";
        break;
    }
    sprintf(buffer, "Mode: %s", modeStr);

    if (currentSetting == SETTING_MODE)
    {
        // 选中状态显示反白效果
        int strWidth = u8g2.getStrWidth(buffer);
        u8g2.drawBox(35, 26, strWidth + 2, 11);
        u8g2.setDrawColor(0);
        u8g2.drawStr(36, 35, buffer);
        u8g2.setDrawColor(1);
    }
    else
    {
        u8g2.drawStr(36, 35, buffer);
    }

    // 显示采样率
    if (currentSetting == SETTING_RATE)
    {
        // 选中状态显示目标采样率，带反白效果
        sprintf(buffer, "Rate: %dHz", SAMPLE_RATES[currentSampleRateIndex]);
        int strWidth = u8g2.getStrWidth(buffer);
        u8g2.drawBox(35, 37, strWidth + 2, 11);
        u8g2.setDrawColor(0);
        u8g2.drawStr(36, 46, buffer);
        u8g2.setDrawColor(1);
    }
    else
    {
        // 未选中状态显示实时采样率
        sprintf(buffer, "Rate: %dHz", currentSampleRate);
        u8g2.drawStr(36, 46, buffer);
    }

    sprintf(buffer, "Count: %d", totalSampleCount);
    u8g2.drawStr(36, 57, buffer);
}

void drawDataMode()
{
    // 根据子模式调用不同的绘制函数
    switch (dataSubMode)
    {
    case DATA_NORMAL:
        drawDataNormalMode();
        break;

    case DATA_LEADOFF:
        drawLeadOffMode();
        break;
    }
}

void drawDataNormalMode()
{
    // 绘制题栏边框
    u8g2.drawFrame(0, 0, 128, 64);
    u8g2.drawBox(0, 0, 128, 12); // 标题栏高度

    // 反色显示标题和采样率
    u8g2.setDrawColor(0);
    u8g2.drawStr(4, 10, "Data Mode");

    // 在标题栏右侧显示采样率
    char rateStr[16];
    sprintf(rateStr, "%dHz", currentSampleRate);
    int rateWidth = u8g2.getStrWidth(rateStr);  // 计算采样率字符串宽度
    u8g2.drawStr(124 - rateWidth, 10, rateStr); // 右对齐显示采样率
    u8g2.setDrawColor(1);

    // 绘制中间分隔线
    u8g2.drawVLine(64, 10, 54);
    char valueStr[32];

    // 左侧显示通道1-4
    for (int i = 1; i <= 4; i++)
    {
        u8g2.drawBox(2, i * 12 + 2, 10, 11);
        u8g2.setDrawColor(0);
        sprintf(valueStr, "%d", i);
        u8g2.drawStr(4, i * 12 + 10, valueStr);
        u8g2.setDrawColor(1);

        long value = sampleBuffer[(readIndex - 1 + BUFFER_SIZE) % BUFFER_SIZE].channelData[i];
        sprintf(valueStr, "%ld", value);
        u8g2.drawStr(15, i * 12 + 10, valueStr);
    }

    // 右侧显示通道5-8
    for (int i = 5; i <= 8; i++)
    {
        u8g2.drawBox(66, (i - 4) * 12 + 2, 10, 11);
        u8g2.setDrawColor(0);
        sprintf(valueStr, "%d", i);
        u8g2.drawStr(68, (i - 4) * 12 + 10, valueStr);
        u8g2.setDrawColor(1);

        long value = sampleBuffer[(readIndex - 1 + BUFFER_SIZE) % BUFFER_SIZE].channelData[i];
        sprintf(valueStr, "%ld", value);
        u8g2.drawStr(79, (i - 4) * 12 + 10, valueStr);
    }
}

void drawLeadOffMode()
{
    // 绘制标题栏边框
    u8g2.drawFrame(0, 0, 128, 64);
    u8g2.drawBox(0, 0, 128, 12); // 标题栏高度

    // 反色显示标题
    u8g2.setDrawColor(0);
    u8g2.drawStr(4, 10, "Impedance");

    // 在标题栏右侧显示状态
    const char *statusStr = leadOffDetectionEnabled ? "ON" : "OFF";
    int statusWidth = u8g2.getStrWidth(statusStr);
    u8g2.drawStr(124 - statusWidth, 10, statusStr);
    u8g2.setDrawColor(1);

    // 如果检测开启，触发带通滤波器阻抗计算
    calculateImpedance();
    printImpedanceValues();

    // 绘制阻抗显示网格
    u8g2.drawVLine(64, 12, 52);
    u8g2.drawHLine(0, 38, 128); // 中间分隔线

    char impedanceStr[16];

    // 显示通道1-4的阻抗值 (上半部分)
    for (int i = 1; i <= 4; i++)
    {
        int x = (i - 1) * 32 + 2;
        int y = 25;

        // 绘制通道号背景
        u8g2.drawBox(x, 15, 30, 8);
        u8g2.setDrawColor(0);
        char chStr[8];
        sprintf(chStr, "CH%d", i);
        u8g2.drawStr(x + 8, 21, chStr);
        u8g2.setDrawColor(1);

        // 显示阻抗值
        float impedance = channelImpedance[i - 1];
        if (impedance >= 0 && leadOffDetectionEnabled)
        {
            if (impedance < 10.0)
            {
                sprintf(impedanceStr, "%.1fK", impedance);
            }
            else if (impedance < 100.0)
            {
                sprintf(impedanceStr, "%.0fK", impedance);
            }
            else
            {
                sprintf(impedanceStr, ">99K");
            }
        }
        else
        {
            sprintf(impedanceStr, "--");
        }

        // 根据阻抗值选择显示样式
        if (leadOffDetectionEnabled && impedance >= 0)
        {
            if (impedance < 10.0)
            {
                // 优秀 - 正常显示
                u8g2.drawFrame(x, y, 30, 10);
            }
            else if (impedance < 25.0)
            {
                // 良好 - 正常显示
                u8g2.drawFrame(x, y, 30, 10);
            }
            else
            {
                // 一般/较差 - 反色显示
                u8g2.drawBox(x, y, 30, 10);
                u8g2.setDrawColor(0);
            }
        }
        else
        {
            // 未检测 - 虚线框
            u8g2.drawFrame(x, y, 30, 10);
        }

        // 显示阻抗值文字
        int textX = x + 15 - u8g2.getStrWidth(impedanceStr) / 2;
        u8g2.drawStr(textX, y + 7, impedanceStr);
        u8g2.setDrawColor(1); // 恢复正常颜色
    }

    // 显示通道5-8的阻抗值 (下半部分)
    for (int i = 5; i <= 8; i++)
    {
        int x = (i - 5) * 32 + 2;
        int y = 51;

        // 绘制通道号背景
        u8g2.drawBox(x, 41, 30, 8);
        u8g2.setDrawColor(0);
        char chStr[8];
        sprintf(chStr, "CH%d", i);
        u8g2.drawStr(x + 8, 47, chStr);
        u8g2.setDrawColor(1);

        // 显示阻抗值
        float impedance = channelImpedance[i - 1];
        if (impedance >= 0 && leadOffDetectionEnabled)
        {
            if (impedance < 10.0)
            {
                sprintf(impedanceStr, "%.1fK", impedance);
            }
            else if (impedance < 100.0)
            {
                sprintf(impedanceStr, "%.0fK", impedance);
            }
            else
            {
                sprintf(impedanceStr, ">99K");
            }
        }
        else
        {
            sprintf(impedanceStr, "--");
        }

        // 根据阻抗值选择显示样式
        if (leadOffDetectionEnabled && impedance >= 0)
        {
            if (impedance < 10.0)
            {
                // 优秀 - 正常显示
                u8g2.drawFrame(x, y, 30, 10);
            }
            else if (impedance < 25.0)
            {
                // 良好 - 正常显示
                u8g2.drawFrame(x, y, 30, 10);
            }
            else
            {
                // 一般/较差 - 反色显示
                u8g2.drawBox(x, y, 30, 10);
                u8g2.setDrawColor(0);
            }
        }
        else
        {
            // 未检测 - 虚线框
            u8g2.drawFrame(x, y, 30, 10);
        }

        // 显示阻抗值文字
        int textX = x + 15 - u8g2.getStrWidth(impedanceStr) / 2;
        u8g2.drawStr(textX, y + 7, impedanceStr);
        u8g2.setDrawColor(1); // 恢复正常颜色
    }
}

void drawWaveMode()
{
    // 绘制标题栏和边框
    u8g2.drawFrame(0, 0, 128, 64);
    u8g2.drawBox(0, 0, 128, 12);

    // 反色显示标题栏内容
    u8g2.setDrawColor(0);
    // 左显示Wave
    u8g2.drawStr(4, 10, "Wave");

    // 中间显示通道号
    char chStr[8];
    sprintf(chStr, "CH%d", currentChannel);
    int chWidth = u8g2.getStrWidth(chStr);

    // 绘制圆角矩形背景
    u8g2.setDrawColor(0);
    u8g2.drawRBox(64 - (chWidth + 6) / 2, 2, chWidth + 6, 9, 2);

    // 反色显示通道号文字
    u8g2.setDrawColor(1);
    u8g2.drawStr(64 - chWidth / 2, 10, chStr);

    u8g2.setDrawColor(0);

    // 右侧显示采样率
    char rateStr[16];
    sprintf(rateStr, "%dHz", currentSampleRate);
    int rateWidth = u8g2.getStrWidth(rateStr);
    u8g2.setDrawColor(0);
    u8g2.drawStr(124 - rateWidth, 10, rateStr);
    u8g2.setDrawColor(1);

    // 绘制波形
    drawWaveform();
}

// 修改 calculateFFT 函数，添加调试输出
void calculateFFT()
{
    // 确保有足够的数据进行FFT计算
    if (fftSampleCount < FFT_SAMPLES)
    {
        return; // 如果数据不足，直接返回
    }

    // 填充实部数组，虚部置零
    for (uint16_t i = 0; i < FFT_SAMPLES; i++)
    {
        uint16_t idx = (fftWriteIndex + i) % FFT_SAMPLES;
        vReal[i] = (double)fftSamples[idx];
        vImag[i] = 0.0;
    }

    // 执行FFT
    FFT.windowing(FFT_WIN_TYP_HAMMING, FFT_FORWARD);
    FFT.compute(FFT_FORWARD);
    FFT.complexToMagnitude();

    // 使用实际采样率计算频率分辨率
    double freqResolution = (double)currentSampleRate / FFT_SAMPLES;

    // 更新显示缓冲区（根据当前显示范围）
    uint16_t maxFFTIndex = (uint16_t)min(
        (int)(displayFFTRange / freqResolution),
        (int)(FFT_SAMPLES / 2));

    // 重置最大值
    fftMaxValue = 1.0;

    // 填充显示缓冲区并找到最大值
    for (uint8_t i = 0; i < FFT_DISPLAY_POINTS; i++)
    {
        double freq = i * ((double)displayFFTRange / FFT_DISPLAY_POINTS);
        uint16_t idx = (uint16_t)(freq / freqResolution);
        if (idx < maxFFTIndex)
        {
            fftDisplayBuffer[i] = vReal[idx];
            if (fftDisplayBuffer[i] > fftMaxValue)
            {
                fftMaxValue = fftDisplayBuffer[i];
            }
        }
        else
        {
            fftDisplayBuffer[i] = 0;
        }
    }
}

// 修改 drawFFTMode 函数，添加更多信息显示
void drawFFTMode()
{
    // 计算新的FFT数据
    calculateFFT();

    // 绘制标题栏和边框
    u8g2.drawFrame(0, 0, 128, 64);
    u8g2.drawBox(0, 0, 128, 12);

    // 反色显示标题栏内容
    u8g2.setDrawColor(0);
    u8g2.drawStr(4, 10, "FFT");

    // 中间显示通道号
    char chStr[8];
    sprintf(chStr, "CH%d", currentChannel);
    int chWidth = u8g2.getStrWidth(chStr);

    // 绘制圆角矩形背景
    u8g2.setDrawColor(0);
    u8g2.drawRBox(64 - (chWidth + 6) / 2, 2, chWidth + 6, 9, 2);

    // 反色显示通道号文字
    u8g2.setDrawColor(1);
    u8g2.drawStr(64 - chWidth / 2, 10, chStr);

    u8g2.setDrawColor(0);
    // 右侧显示采样率
    char rateStr[16];
    sprintf(rateStr, "%dHz", currentSampleRate);
    int rateWidth = u8g2.getStrWidth(rateStr);
    u8g2.drawStr(124 - rateWidth, 10, rateStr);

    // 恢复正常显示颜色
    u8g2.setDrawColor(1);

    // 修改绘图区域边界，为底部刻度留出更多空间
    const int GRAPH_LEFT = 15;   // 左边距，为Y轴刻度留空间
    const int GRAPH_RIGHT = 120; // 右边距，确保不超出屏幕
    const int GRAPH_TOP = 16;    // 标题栏下方留出空间
    const int GRAPH_BOTTOM = 52; // 增加底部边距，为刻度值留出更多空间
    const int GRAPH_HEIGHT = GRAPH_BOTTOM - GRAPH_TOP;
    const int GRAPH_WIDTH = GRAPH_RIGHT - GRAPH_LEFT;

    // 绘制坐标轴
    u8g2.drawHLine(GRAPH_LEFT, GRAPH_BOTTOM, GRAPH_WIDTH); // X轴
    u8g2.drawVLine(GRAPH_LEFT, GRAPH_TOP, GRAPH_HEIGHT);   // Y轴

    // 绘制频谱
    for (uint8_t i = 0; i < FFT_DISPLAY_POINTS; i++)
    {
        int x = GRAPH_LEFT + (i * GRAPH_WIDTH) / FFT_DISPLAY_POINTS;
        int height = (int)((fftDisplayBuffer[i] * GRAPH_HEIGHT) / fftMaxValue);
        height = min(height, GRAPH_HEIGHT);
        if (height > 0)
        {
            u8g2.drawVLine(x, GRAPH_BOTTOM - height, height);
        }
    }

    // 标记显著频率
    u8g2.setFont(u8g2_font_micro_tr); // 使用小字体
    int peakCount = 0;
    double freqResolution = (double)currentSampleRate / FFT_SAMPLES;

    for (uint8_t i = 1; i < FFT_DISPLAY_POINTS - 1 && peakCount < MAX_PEAKS; i++)
    {
        // 检查是否为局部峰值
        if (fftDisplayBuffer[i] > fftDisplayBuffer[i - 1] &&
            fftDisplayBuffer[i] >= fftDisplayBuffer[i + 1])
        {

            // 检查是否超过阈值
            float normalizedValue = fftDisplayBuffer[i] / fftMaxValue;
            if (normalizedValue > PEAK_THRESHOLD)
            {
                // 计算频率值
                float freq = (float)i * displayFFTRange / FFT_DISPLAY_POINTS;

                // 计算显示位置
                int x = GRAPH_LEFT + (i * GRAPH_WIDTH) / FFT_DISPLAY_POINTS;
                int y = GRAPH_BOTTOM - (int)((fftDisplayBuffer[i] * GRAPH_HEIGHT) / fftMaxValue);

                // 绘制标记线
                u8g2.drawVLine(x, y - 3, 3); // 顶部小标记线

                // 显示频率值
                char freqStr[8];
                sprintf(freqStr, "%.1f", freq);
                int strWidth = u8g2.getStrWidth(freqStr);

                // 确保文本不??超出屏幕边界
                int textX = x - strWidth / 2;
                textX = constrain(textX, GRAPH_LEFT, GRAPH_RIGHT - strWidth);

                // 根据峰值位置选择显示在上方还是下方
                int textY;
                if (y < GRAPH_TOP + 10)
                {
                    // 如果峰值靠近顶部，显示在下方
                    textY = y + 8;
                }
                else
                {
                    // 否则显示在上方
                    textY = y - 2;
                }

                // 绘制频率值
                u8g2.drawStr(textX, textY, freqStr);

                peakCount++;
            }
        }
    }

    // 绘制刻度
    u8g2.setFont(u8g2_font_micro_tr); // 使用更小的字体

    // X轴刻度（频率）和刻度线
    const int TICK_HEIGHT = 2; // 刻度线高度
    char freqStr[8];
    int strWidth; // 用于计算字符串宽度

    // 根据当前频率范围计算刻度值
    int step = displayFFTRange / 4; // 将范围分成4等份

    // 0Hz刻度
    sprintf(freqStr, "0");
    strWidth = u8g2.getStrWidth(freqStr);
    u8g2.drawVLine(GRAPH_LEFT, GRAPH_BOTTOM, TICK_HEIGHT);
    u8g2.drawStr(GRAPH_LEFT - strWidth / 2, GRAPH_BOTTOM + 8, freqStr);

    // 1/4刻
    sprintf(freqStr, "%d", step);
    strWidth = u8g2.getStrWidth(freqStr);
    int x25 = GRAPH_LEFT + GRAPH_WIDTH / 4;
    u8g2.drawVLine(x25, GRAPH_BOTTOM, TICK_HEIGHT);
    u8g2.drawStr(x25 - strWidth / 2, GRAPH_BOTTOM + 8, freqStr);

    // 2/4刻度
    sprintf(freqStr, "%d", step * 2);
    strWidth = u8g2.getStrWidth(freqStr);
    int x50 = GRAPH_LEFT + GRAPH_WIDTH / 2;
    u8g2.drawVLine(x50, GRAPH_BOTTOM, TICK_HEIGHT);
    u8g2.drawStr(x50 - strWidth / 2, GRAPH_BOTTOM + 8, freqStr);

    // 3/4刻度
    sprintf(freqStr, "%d", step * 3);
    strWidth = u8g2.getStrWidth(freqStr);
    int x75 = GRAPH_LEFT + (GRAPH_WIDTH * 3) / 4;
    u8g2.drawVLine(x75, GRAPH_BOTTOM, TICK_HEIGHT);
    u8g2.drawStr(x75 - strWidth / 2, GRAPH_BOTTOM + 8, freqStr);

    // 最大刻度
    sprintf(freqStr, "%d", displayFFTRange);
    strWidth = u8g2.getStrWidth(freqStr);
    u8g2.drawVLine(GRAPH_RIGHT, GRAPH_BOTTOM, TICK_HEIGHT);
    u8g2.drawStr(GRAPH_RIGHT - strWidth / 2, GRAPH_BOTTOM + 8, freqStr);

    // Y轴刻度
    u8g2.drawStr(2, GRAPH_TOP + 4, "1.0");
    u8g2.drawStr(2, GRAPH_BOTTOM, "0.0");

    u8g2.setFont(u8g2_font_6x12_tr); // 恢复原来的字体
}

void drawWaveform()
{
    const uint32_t span = displayTimeWindow / WAVE_BIN_MS;
    const uint32_t end = millis() / WAVE_BIN_MS;
    const uint32_t start = (end - span + 1) & WAVE_TICK_MASK;
    struct Column
    {
        int32_t minimum;
        int32_t maximum;
    };
    Column columns[WAVE_POINTS];
    int32_t currentMin = INT32_MAX;
    int32_t currentMax = INT32_MIN;

    for (int x = 0; x < WAVE_POINTS; ++x)
    {
        auto &column = columns[x];
        column = {INT32_MAX, INT32_MIN};
        const uint32_t first = x * span / WAVE_POINTS;
        const uint32_t limit = (x + 1) * span / WAVE_POINTS;
        for (uint32_t offset = first; offset < limit; ++offset)
        {
            const uint32_t tick = (start + offset) & WAVE_TICK_MASK;
            const auto &bin = waveBins[tick % WAVE_BIN_COUNT];
            if (bin.tick == tick)
            {
                column.minimum = min(column.minimum, bin.minimum);
                column.maximum = max(column.maximum, bin.maximum);
            }
        }
        currentMin = min(currentMin, column.minimum);
        currentMax = max(currentMax, column.maximum);
    }

    if (currentMin <= currentMax)
    {
        if (currentMax - currentMin < 1000)
        {
            const int32_t center = (currentMax + currentMin) / 2;
            currentMax = center + 500;
            currentMin = center - 500;
        }
        // Keep the horizontal time scale fixed and smooth only the vertical scale.
        if (displayMaxValue == displayMinValue)
        {
            displayMaxValue = currentMax;
            displayMinValue = currentMin;
        }
        else
        {
            displayMaxValue += (currentMax - displayMaxValue) * 0.15f;
            displayMinValue += (currentMin - displayMinValue) * 0.15f;
        }
        const int32_t margin = (displayMaxValue - displayMinValue) / 10;
        const int32_t bottom = displayMinValue - margin;
        const int32_t range = max(int32_t(1), displayMaxValue + margin - bottom);
        auto screenY = [bottom, range](int32_t value)
        {
            return constrain(WAVE_BOTTOM - ((value - bottom) * WAVE_HEIGHT / range), WAVE_TOP, WAVE_BOTTOM);
        };
        int previousY = -1;
        for (int x = 0; x < WAVE_POINTS; ++x)
        {
            const auto &column = columns[x];
            if (column.minimum > column.maximum)
            {
                previousY = -1;
                continue;
            }
            const int topY = screenY(column.maximum);
            const int bottomY = screenY(column.minimum);
            const int centerY = (topY + bottomY) / 2;
            u8g2.drawVLine(WAVE_LEFT + x, topY, bottomY - topY + 1);
            if (previousY >= 0)
                u8g2.drawLine(WAVE_LEFT + x - 1, previousY, WAVE_LEFT + x, centerY);
            previousY = centerY;
        }
    }

    // 绘制坐标轴和标签
    u8g2.drawHLine(WAVE_LEFT, WAVE_BOTTOM, WAVE_RIGHT - WAVE_LEFT);
    u8g2.drawVLine(WAVE_LEFT, WAVE_TOP, WAVE_BOTTOM - WAVE_TOP);

    // 显示数值范围
    char valueStr[32];
    u8g2.setFont(u8g2_font_micro_tr);

    // 显示最大值
    sprintf(valueStr, "Max:%d", (int)displayMaxValue);
    u8g2.drawStr(2, 62, valueStr);

    // 显示时间窗口
    char timeStr[8];
    if (displayTimeWindow >= 1000)
    {
        sprintf(timeStr, "%ds", displayTimeWindow / 1000);
    }
    else
    {
        sprintf(timeStr, "%dms", displayTimeWindow);
    }
    int timeWidth = u8g2.getStrWidth(timeStr);
    u8g2.drawStr(64 - timeWidth / 2, 62, timeStr);

    // 显示最小值
    sprintf(valueStr, "Min:%d", (int)displayMinValue);
    int minWidth = u8g2.getStrWidth(valueStr);
    u8g2.drawStr(125 - minWidth, 62, valueStr);

    u8g2.setFont(u8g2_font_6x12_tr);
}

void calculateSampleRate()
{
    unsigned long currentTime = millis();
    if (currentTime - lastRateUpdateTime >= SAMPLE_WINDOW)
    {
        // 使用整数计算采样率
        currentSampleRate = (windowSampleCounter * 1000) / (currentTime - lastRateUpdateTime);
        windowSampleCounter = 0;
        lastRateUpdateTime = currentTime;
    }
}

void shutdownDisplay()
{
    // 关闭OLED显示
    u8g2.clearBuffer();
    u8g2.sendBuffer();
    u8g2.setPowerSave(1); // 进入省电模式
}

void showMessage(const char *message, int x, int y)
{
    u8g2.clearBuffer();
    u8g2.drawStr(x, y, message);
    u8g2.sendBuffer();
}

void reinitializeFFT()
{
    // 重新创建 FFT 对象，使用当前采样率
    FFT = ArduinoFFT<double>(vReal, vImag, FFT_SAMPLES, currentSampleRate);
}
