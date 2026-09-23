#include <Arduino.h>
#include <BleGamepad.h>
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

#define SONY_VID   0x054C
#define DS4_PID    0x05C4
#define MOTION_MIN -32767
#define MOTION_MAX  32767
#define TAU         (6.28318530718f)

BleGamepad bleGamepad("IFMove", "AuraFarmers", 67);

struct Oscillator
{
    float frequency;
    float phase;
    float amplitude;
    float center;

    Oscillator(float freq, float ph, float amp, float ctr)
        : frequency(freq), phase(ph), amplitude(amp), center(ctr)
    {
    }

    int16_t value(float t) const
    {
        return (int16_t)(center + amplitude * sinf(TAU * frequency * t + phase));
    }
};

Oscillator leftX(0.30f, 0.0f, 32767.0f, 0.0f);
Oscillator leftY(0.40f, 1.3f, 32767.0f, 0.0f);
Oscillator rightZ(0.50f, 2.1f, 32767.0f, 0.0f);
Oscillator rightRZ(0.35f, 0.6f, 32767.0f, 0.0f);
Oscillator gyroX(0.60f, 1.7f, (float)MOTION_MAX, 0.0f);
Oscillator gyroY(0.70f, 2.8f, (float)MOTION_MAX, 0.0f);
Oscillator gyroZ(0.80f, 0.4f, (float)MOTION_MAX, 0.0f);

float simTime = 0.0f;
uint32_t lastLoopMs = 0;

void setup()
{
    // Desativa a proteção de Brownout no boot
    WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);

    Serial.begin(115200);
    Serial.println("Iniciando IFMove (Emulação DualShock 4 para Godot)...");

    BleGamepadConfiguration config;
    config.setVid(SONY_VID);
    config.setPid(DS4_PID);
    
    config.setAutoReport(false);
    config.setControllerType(CONTROLLER_TYPE_GAMEPAD);
    config.setButtonCount(14);
    config.setHatSwitchCount(1);
    
    config.setWhichAxes(true, true, true, false, false, true, false, false);
    config.setIncludeGyroscope(true);
    config.setIncludeAccelerometer(true);
    config.setMotionMin(MOTION_MIN);
    config.setMotionMax(MOTION_MAX);

    bleGamepad.begin(&config);

    bleGamepad.setGyroscope(0, 0, 0);
    bleGamepad.setAccelerometer(0, 0, 0);
    bleGamepad.sendReport();

    lastLoopMs = millis();
}

void loop()
{
    // Aguarda conexão BLE ativamente para economizar CPU
    if (!bleGamepad.isConnected())
    {
        delay(100);
        return;
    }

    uint32_t now = millis();
    uint32_t deltaMs = now - lastLoopMs;
    lastLoopMs = now;

    if (deltaMs < 1)
    {
        deltaMs = 1;
    }
    simTime += deltaMs / 1000.0f;

    bleGamepad.setAxes(
        leftX.value(simTime),
        leftY.value(simTime),
        rightZ.value(simTime),
        0,
        0,
        rightRZ.value(simTime));

    bleGamepad.setGyroscope(
        gyroX.value(simTime),
        gyroY.value(simTime),
        gyroZ.value(simTime));

    simulateButtonCycle(now);

    bleGamepad.sendReport();

    delay(10); // ~100Hz
}

// Presses one button every 800ms (held for 200ms), cycling through the face,
// shoulder, share/options, stick and PS/touchpad buttons. Lets gamepad testers
// that require an explicit press confirm input is streaming.
void simulateButtonCycle(uint32_t now)
{
    const uint8_t testButtons[] = { 1, 2, 3, 4, 5, 6, 9, 10, 11, 12, 13, 14 };
    const uint32_t pressDurationMs = 200;
    const uint32_t gapMs = 600;

    static uint8_t nextButtonIndex = 0;
    static uint32_t stateSinceMs = 0;
    static bool buttonHeld = false;

    if (buttonHeld)
    {
        if (now - stateSinceMs >= pressDurationMs)
        {
            bleGamepad.release(testButtons[nextButtonIndex]);
            buttonHeld = false;
            stateSinceMs = now;
        }
    }
    else if (now - stateSinceMs >= gapMs)
    {
        bleGamepad.press(testButtons[nextButtonIndex]);
        buttonHeld = true;
        stateSinceMs = now;
        nextButtonIndex = (nextButtonIndex + 1) % (sizeof(testButtons) / sizeof(testButtons[0]));
    }
}