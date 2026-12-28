#ifndef DISPLAY_H
#define DISPLAY_H
#include "ESP32S3_ADS1299_8CH_v2.h"

// 外部变量声明
extern volatile uint8_t displayMode;
extern volatile SettingItem currentSetting;
extern volatile uint8_t currentSampleRateIndex; // 默认使用250Hz
extern int targetSampleRate; // 目标采样率

void initDisplay();       // 初始化显示
void initWaveBuffer();    // 初始化波形缓冲区
void switchDisplayMode(); // 切换显示模式
void channelUp();         // 通道号加1
void channelDown();       // 通道号减1
void switchTimeWindow();  // 切换时间窗口
void switchFFTRange();    // 切换FFT频率范围
void updateDisplay();     // 更新显示

// 显示模式绘制函数
void drawNormalMode();      // 绘制普通模式界面
void drawDataMode();        // 绘制数据模式界面
void drawDataNormalMode();  // 绘制普通数据显示模式界面
void drawLeadOffMode();     // 绘制导联脱落检测模式界面
void drawWaveMode();        // 绘制波形模式界面
void drawFFTMode();         // 绘制FFT模式界面
void drawWaveform();        // 绘制波形
void calculateFFT();        // 计算FFT
void calculateSampleRate(); // 计算实时采样率
void shutdownDisplay();     // 关闭OLED显示函数
void reinitializeFFT();     // 重新初始化FFT

// 波形缓冲区更新函数（使用指针参数）
void updateWaveBuffer(const SampleData *currentSample);

void showMessage(const char *message, int x = 0, int y = 20); // 显示消息函数

#endif // DISPLAY_H
