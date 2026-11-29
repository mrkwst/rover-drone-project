#include <Arduino.h>
#include "pinout.h"
#include "battery.h"

// ==================== BATTERY ====================
// OP ADC1 (GPIO 33) - werkt normaal met WiFi, geen workaround nodig
float read_battery_voltage() {
  int adc = analogRead(PIN_BAT_VOLTAGE);
  float v_adc = adc * 3.3 / 4095.0;
  return v_adc * BAT_DIVIDER_RATIO;
}

