/**
 * sonar.h - HC-SR04 ultrasoon, non-blocking (issue #32)
 */
#ifndef SONAR_H
#define SONAR_H

#include <Arduino.h>

// IRAM_ATTR staat op de definitie in sonar.cpp (niet hier).
void us_isr_front();
void us_isr_rear();
void us_service();              // elke 1 ms vanuit de Core-0-lus
extern int us_dist[2];          // [0]=voor, [1]=achter (cm, -1 = ?)

#endif // SONAR_H
