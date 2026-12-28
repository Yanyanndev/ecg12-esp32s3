#include "key.h"
#include "display.h"
#include "pins.h"
// #include "wifi_module.h"
#include "ESP32S3_ADS1299_8CH_v2.h"

// 修改按键相关变量定义
volatile bool sw1Pressed = false;         // Debug模式切换按键
volatile bool sw2Pressed = false;         // 上一个
volatile bool sw3Pressed = false;         // 下一个
volatile bool sw4Pressed = false;         // 通信模式切换按键
volatile bool sleepButtonPressed = false; // 休眠按键

unsigned long lastSW1PressTime = 0;
unsigned long lastSW2PressTime = 0;
unsigned long lastSW3PressTime = 0;
unsigned long lastSW4PressTime = 0;
unsigned long lastSleepButtonPressTime = 0;

const unsigned long buttonDebounceTime = 250; // 按键防抖时间，单位ms

// 添加按键中断处理函数
void IRAM_ATTR SW4_ISR()
{
    unsigned long currentMillis = millis();
    if (currentMillis - lastSW4PressTime > buttonDebounceTime)
    {
        sw4Pressed = true;
        lastSW4PressTime = currentMillis;
    }
}

// 添加SW1中断处理函数
void IRAM_ATTR SW1_ISR()
{
    unsigned long currentMillis = millis();
    if (currentMillis - lastSW1PressTime > buttonDebounceTime)
    {
        sw1Pressed = true;
        lastSW1PressTime = currentMillis;
    }
}

// 添加SW2和SW3中断处理函数
void IRAM_ATTR SW2_ISR()
{
    unsigned long currentMillis = millis();
    if (currentMillis - lastSW2PressTime > buttonDebounceTime)
    {
        sw2Pressed = true;
        lastSW2PressTime = currentMillis;
    }
}

void IRAM_ATTR SW3_ISR()
{
    unsigned long currentMillis = millis();
    if (currentMillis - lastSW3PressTime > buttonDebounceTime)
    {
        sw3Pressed = true;
        lastSW3PressTime = currentMillis;
    }
}

// 添加休眠按键中断处理函数
void IRAM_ATTR SLEEP_ISR()
{
    unsigned long currentMillis = millis();
    if (currentMillis - lastSleepButtonPressTime > buttonDebounceTime)
    {
        sleepButtonPressed = true;
        lastSW4PressTime = currentMillis;
    }
}

void initializeKeys()
{
    Serial.println("开始初始化按键...");
    // 初始化按键
    pinMode(sw1Pin, INPUT_PULLUP);
    pinMode(sw2Pin, INPUT_PULLUP);
    pinMode(sw3Pin, INPUT_PULLUP);
    pinMode(sw4Pin, INPUT_PULLUP);
    pinMode(sleepPin, INPUT_PULLUP);

    Serial.println("开始配置按键中断...");
    // 配置SW中断
    attachInterrupt(digitalPinToInterrupt(sw4Pin), SW4_ISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(sw1Pin), SW1_ISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(sw2Pin), SW2_ISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(sw3Pin), SW3_ISR, FALLING);
    attachInterrupt(digitalPinToInterrupt(sleepPin), SLEEP_ISR, FALLING);
}

// 修改按键处理逻辑
void handleNormalModeKeys()
{
    // 处理SW1(Mode)按键事件
    if (sw1Pressed)
    {
        if (currentSetting == SETTING_NONE)
        {
            switchDisplayMode();
        }
        sw1Pressed = false;
    }

    // 处理SW2(Prev)按键事件
    if (sw2Pressed)
    {
        if (currentSetting == SETTING_MODE)
        {
            // 切换通信模式
            CommMode oldMode = commMode;
            int newMode = (static_cast<int>(commMode) - 1);
            if (newMode < 0)
            {
                newMode = COMM_MODE_COUNT - 1;
            }
            commMode = static_cast<CommMode>(newMode);

            // 处理模式切换的初始化和清理
            handleCommModeSwitch(oldMode, commMode);
        }
        else if (currentSetting == SETTING_RATE)
        {
            // 降低采样率(循环)
            if (currentSampleRateIndex > 0)
            {
                setSampleRate(currentSampleRateIndex - 1);
            }
            else
            {
                setSampleRate(sizeof(SAMPLE_RATES) / sizeof(SAMPLE_RATES[0]) - 1);
            }
        }
        sw2Pressed = false;
    }

    // 处理SW3(Next)按键事件
    if (sw3Pressed)
    {
        if (currentSetting == SETTING_MODE)
        {
            // 切换通信模式
            CommMode oldMode = commMode;
            commMode = static_cast<CommMode>((static_cast<int>(commMode) + 1) % COMM_MODE_COUNT);

            // 处理模式切换的初始化和清理
            handleCommModeSwitch(oldMode, commMode);
        }
        else if (currentSetting == SETTING_RATE)
        {
            // 提高采样率(循环)
            if (currentSampleRateIndex < sizeof(SAMPLE_RATES) / sizeof(SAMPLE_RATES[0]) - 1)
            {
                setSampleRate(currentSampleRateIndex + 1);
            }
            else
            {
                setSampleRate(0); // 回到第一个采样率
            }
        }
        sw3Pressed = false;
    }

    // 处理SW4(Func)按键事件
    if (sw4Pressed)
    {
        if (currentSetting == SETTING_NONE)
        {
            // 开始设置模式
            currentSetting = SETTING_MODE;
        }
        else if (currentSetting == SETTING_MODE)
        {
            // 切换到采样率设置
            currentSetting = SETTING_RATE;
        }
        else if (currentSetting == SETTING_RATE)
        {
            // 退出设置模式
            currentSetting = SETTING_NONE;
        }
        sw4Pressed = false;
    }
}

void handleWaveModeKeys()
{
    // 处理SW1(Mode)按键事件
    if (sw1Pressed)
    {
        switchDisplayMode(); // 切换显示模式
        sw1Pressed = false;
    }
    // 处理SW2(Prev)按键事件
    if (sw2Pressed)
    {
        channelDown();
        sw2Pressed = false;
    }
    if (sw3Pressed)
    {
        channelUp(); // 向上切换通道
        sw3Pressed = false;
    }
    // 处理SW4按键事件
    if (sw4Pressed)
    {
        switchTimeWindow();
        sw4Pressed = false;
    }
}

void handleFFTModeKeys()
{ // 处理SW1(Mode)按键事件
    if (sw1Pressed)
    {
        switchDisplayMode(); // 切换显示模式
        sw1Pressed = false;
    }
    // 处理SW2(Prev)按键事件
    if (sw2Pressed)
    {
        channelDown();
        sw2Pressed = false;
    }
    // 处理SW3(Next)按键事件
    if (sw3Pressed)
    {
        channelUp(); // 向上切换通道
        sw3Pressed = false;
    }
    // 处理SW4按键事件
    if (sw4Pressed)
    {
        switchFFTRange();
        sw4Pressed = false;
    }
}

void handleDataModeKeys()
{
    // 处理SW1(Mode)按键事件
    if (sw1Pressed)
    {
        switchDisplayMode(); // 切换显示模式
        sw1Pressed = false;
    }
    // 处理SW2(Prev)按键事件 - 暂时无功能
    if (sw2Pressed)
    {
        sw2Pressed = false;
    }

    if (sw3Pressed)
    {
        if (dataSubMode == DATA_LEADOFF)
        {
            if (leadOffDetectionEnabled)
            {
                disableLeadOffDetection();
            }
            else
            {
                enableLeadOffDetection();
            }
        }
        sw3Pressed = false;
    }
    // 处理SW4(Func)按键事件 - 切换模式
    if (sw4Pressed)
    {
        // 切换数据子模式
        dataSubMode = static_cast<DataSubMode>((static_cast<int>(dataSubMode) + 1) % DATA_SUB_MODE_COUNT);
        sw4Pressed = false;
    }
}

void handleSleepButton()
{
    if (sleepButtonPressed)
    {
        enterSleepMode();
        sleepButtonPressed = false;
    }
}

// 通信模式切换处理函数
void handleCommModeSwitch(CommMode oldMode, CommMode newMode)
{
    Serial.printf("通信模式切换: %d -> %d\n", oldMode, newMode);

    // 停止旧模式
    switch (oldMode)
    {
    // case WIFI_MODE:
    //     stopWiFi();
    //     Serial.println("WIFI模式已停止");
    //     break;
    case BLE_MODE:
        // BLE模式暂时不需要特殊停止处理
        Serial.println("BLE模式切换");
        break;
    case SERIAL_MODE:
        Serial.println("串口模式切换");
        break;
    case SDCARD_MODE:
        Serial.println("SD卡模式切换");
        // 从SD卡模式切换到其他模式时，关闭当前文件
        closeSDCardFile();
        break;
    default:
        break;
    }

    // 启动新模式
    switch (newMode)
    {
    // case WIFI_MODE:
    //     initWiFi();
    //     Serial.println("WIFI模式已启动");
    //     break;
    case BLE_MODE:
        // BLE在setup中已初始化，这里不需要重新初始化
        Serial.println("切换到BLE模式");
        break;
    case SERIAL_MODE:
        Serial.println("切换到串口模式");
        break;
    case SDCARD_MODE:
        Serial.println("切换到SD卡模式");
        // 从其他模式切换到SD卡模式时，重置文件状态以创建新文件
        resetSDCardFileState();
        break;
    default:
        break;
    }
}
