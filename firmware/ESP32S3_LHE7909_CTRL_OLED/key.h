#ifndef KEY_H
#define KEY_H

#include "Arduino.h"
#include "ESP32S3_ADS1299_8CH_v2.h"

// ������ʼ����������
void initializeKeys();
void handleNormalModeKeys();
void handleWaveModeKeys();
void handleFFTModeKeys();
void handleDataModeKeys();
void handleSleepButton();

// 通信模式切换处理函数
void handleCommModeSwitch(CommMode oldMode, CommMode newMode);

// ����״̬��������
extern volatile bool sw1Pressed;
extern volatile bool sw2Pressed;
extern volatile bool sw3Pressed;
extern volatile bool sw4Pressed;
extern volatile bool sleepButtonPressed;

// ����ȥ������ر�������
extern unsigned long lastSW1PressTime;
extern unsigned long lastSW2PressTime;
extern unsigned long lastSW3PressTime;
extern unsigned long lastSW4PressTime;
extern unsigned long lastSleepButtonPressTime;

#endif // KEY_H
