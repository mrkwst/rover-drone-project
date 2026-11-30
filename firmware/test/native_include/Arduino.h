/**
 * Arduino.h - Minimale shim voor NATIVE unit tests (geen ESP32).
 * ----------------------------------------------------------------
 * Alleen wat PID_v1.cpp nodig heeft: `millis()`. De test levert de
 * definitie (met een nep-klok, zie test_battery_feedforward).
 * Dit bestand wordt NIET op de ESP32 gebruikt.
 */
#ifndef ARDUINO_NATIVE_SHIM_H
#define ARDUINO_NATIVE_SHIM_H

unsigned long millis();

#endif
