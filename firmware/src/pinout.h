/**
 * Pinout definities voor ESP32 Rover
 * Hardware: ESP32 DevKitC V1 (USB-C, WROOM-32)
 * 
 * Let op: Alle pinnen zijn GPIO nummers (niet fysieke pin nummers!)
 * Check datasheet DevKitC V1 voor mapping.
 */

#ifndef PINOUT_H
#define PINOUT_H

// ==================== MOTOR DRIVER (TB6612FNG) ====================
// Kanaal A = Linker motor, Kanaal B = Rechter motor
// TB6612FNG pinout: PWMA, AIN1, AIN2, STBY, BIN1, BIN2, PWMB
// Geen conflicten, alle PWM capable:

#define PIN_MOTOR_STBY      4    // GPIO4  - STBY
#define PIN_MOTOR_AIN1      5    // GPIO5  - AIN1
#define PIN_MOTOR_AIN2      18   // GPIO18 - AIN2
#define PIN_MOTOR_PWMA      19   // GPIO19 - PWMA (LEDc Ch 0)
#define PIN_MOTOR_BIN1      21   // GPIO21 - BIN1
#define PIN_MOTOR_BIN2      22   // GPIO22 - BIN2
#define PIN_MOTOR_PWMB      23   // GPIO23 - PWMB (LEDc Ch 1)

// PWM instellingen
#define MOTOR_PWM_FREQ      20000   // 20 kHz (inaudible, efficiënt voor TB6612FNG)
#define MOTOR_PWM_RES       10      // 10-bit resolutie (0-1023)
#define MOTOR_PWM_MAX       1023    // Volledige PWM-schaal (10-bit)

// MOTOR_MAX_DUTY begrenst de duty cycle. De TB6612FNG geeft de accu-spanning
// 1:1 door aan de motoren, en de Romi-motoren zijn 3-6V (2S vol = 8.4V).
// 716/1023 = 70% -> max 5.9V bij volle accu. Zie docs/wiring.md.
#define MOTOR_MAX_DUTY      716

// ==================== ENCODERS (Pololu magnetisch, 12 CPR) ====================
// Encoder A en B per motor (quadrature)
// Gebruik GPIO met interrupt capability
// VERPLAATST naar vrije pinnen om ADC1 vrij te maken voor line sensors + battery
//
// ⚠️ ALLE VIER de kanalen zijn nu VERPLICHT: A levert de pulsen (CHANGE-interrupt),
//    B de RICHTING (zie de ISR's). Alleen A aansluiten = teller netto 0 = rover
//    meet 0 snelheid. Zie issue #14.
#define PIN_ENC_LA          14   // Encoder Linker A (GPIO14 - free, interrupt OK)
#define PIN_ENC_LB          25   // Encoder Linker B (GPIO25 - free, interrupt OK, ADC2 but digital)
#define PIN_ENC_RA          26   // Encoder Rechter A (GPIO26 - free, interrupt OK, ADC2 but digital)
#define PIN_ENC_RB          27   // Encoder Rechter B (GPIO27 - free, interrupt OK, ADC2 but digital)

// Encoder specificaties (Pololu Romi 120:1 + magnetische encoder)
// 12 CPR = pulsen per motoromwenteling (vóór de gearbox)
// Beide flanken van kanaal A worden geteld (CHANGE-interrupt) -> x2
// Gear ratio: 1:120
// Wheel diameter: 70mm (meegeleverd bij de Romi Chassis Kit)
#define ENCODER_PPR         12      // Pulsen per motoromwenteling (magnetische encoder)
#define ENCODER_EDGES       2       // CHANGE-interrupt telt opgaande + neergaande flank
#define GEAR_RATIO          120.0   // Gearbox ratio
#define WHEEL_DIAMETER_MM   70.0    // Wiel diameter in mm
#define WHEEL_CIRCUMFERENCE_MM (WHEEL_DIAMETER_MM * 3.14159265359)

// 12 x 2 x 120 = 2880 ticks per wielomwenteling -> 2880 / 219.9mm = 13.10 ticks/mm
#define TICKS_PER_WHEEL_REV (ENCODER_PPR * ENCODER_EDGES * GEAR_RATIO)
#define TICKS_PER_MM        (TICKS_PER_WHEEL_REV / WHEEL_CIRCUMFERENCE_MM)

// A = pulsen (beide flanken, CHANGE), B = richting (x2 kwadratuur) -> teller met
// teken. Zie de ISR's in main.cpp en issue #14. NIET A+B tellen (dubbele count).

// ==================== HC-SR04 ULTRASONIC SENSORS ====================
// Voor + Achter
// Trig = output, Echo = input (5V tolerant met spanningsdeler!)

#define PIN_US_FRONT_TRIG   13   // Voor - Trig
#define PIN_US_FRONT_ECHO   12   // Voor - Echo (via 1k/2k spanningsdeler naar 3.3V!)
#define PIN_US_REAR_TRIG    2    // Achter - Trig
#define PIN_US_REAR_ECHO    15   // Achter - Echo (via 1k/2k spanningsdeler!)

#define US_TIMEOUT_US       30000  // 30ms timeout (~5m max)
#define US_MAX_DIST_CM      400    // Max afstand in cm
#define US_INTERVAL_MS      40     // Om de 40ms een meting, sensoren wisselen af
                                   // -> elke sensor elke 80ms (datasheet: >=60ms)

// Obstakel-noodstop met HYSTERESE.
// Zonder hysterese flikkert de log zodra de afstand op de grens staat
// (9, 10, 10, 9, ...): elke keer dat hij de drempel raakt triggert hij opnieuw.
// Trigger onder STOP, pas vrijgeven boven RELEASE.
#define US_STOP_CM          10     // hieronder: obstakel
#define US_RELEASE_CM       15     // pas hierboven weer vrij

// ==================== MPU6050 (I2C) ====================
// Wire1 op GPIO 16/17 (niet Wire0 want conflict met motor driver BIN1/BIN2 op 21/22)
#define PIN_I2C_SDA         16   // GPIO16 - I2C SDA (voor MPU6050)
#define PIN_I2C_SCL         17   // GPIO17 - I2C SCL (voor MPU6050)

// MPU6050 I2C adres
#define MPU6050_ADDR        0x68

// ==================== TCRT5000 LINE SENSORS (4-kanaals) ====================
// 4 analoge ingangen voor lijnvolgen
// Layout: [Linksbuiten | Linksbinnen | Rechtsbinnen | Rechtsbuiten]
// Output: 0-3.3V (pull-up op module, laag = zwart lijn)
//
// ALLE OP ADC1 PINNEN (werken met WiFi):
// GPIO 34, 35, 36, 39 zijn ADC1 en nu vrij (encoders verplaatst)

#define PIN_LINE_L2         36   // Linksbuiten - ADC1_CH0 (GPIO36)
#define PIN_LINE_L1         39   // Linksbinnen - ADC1_CH3 (GPIO39)
#define PIN_LINE_R1         34   // Rechtsbinnen - ADC1_CH6 (GPIO34)
#define PIN_LINE_R2         35   // Rechtsbuiten - ADC1_CH7 (GPIO35)

// ADC instellingen
#define LINE_ADC_ATTEN      ADC_11db  // 0-3.3V range
// Twee keer gemeten op 2026-11-29:
//   1) op ~2 cm:   wit ~3540-3568, zwart/niets 0
//   2) op MONTAGEHOOGTE (issue #18): wit 3583-3734, donker 17-297
// De firmware inverteert (4095 - raw), dus wit = ~580 en donker = ~4045.
// LINE_THRESHOLD 2000 zit met ~1400 marge aan beide kanten -> geen aanpassing.
// Let op: de module slaat praktisch binair om - er zijn geen grijswaarden.
// Zie docs/wiring.md -> TCRT5000.
#define LINE_THRESHOLD      2000      // Gevalideerd 2026-11-29 (0-4095)

// ==================== BATTERIJ MONITORING ====================
// Spanningsdeler: 2x 100k + 1x 10k = 210k totaal
// Meet 2S (max 8.4V) -> ESP32 ADC (max 3.3V)
// Vout = Vin * (10k / 210k) = Vin / 21
// Max Vin = 8.4V -> Vout = 0.4V (veilig)
//
// OP ADC1 (GPIO 33) - werkt normaal met WiFi, geen workaround nodig

#define PIN_BAT_VOLTAGE     33   // GPIO33 (ADC1_CH5) - input only, werkt met WiFi

// Berekening
#define BAT_DIVIDER_RATIO   21.0   // (100k+100k+10k) / 10k = 21
#define BAT_MIN_VOLTAGE     6.6    // 2S min (3.3V per cel)
#define BAT_MAX_VOLTAGE     8.4    // 2S max (4.2V per cel)
#define BAT_LOW_WARNING     7.0    // Waarschuwing niveau
#define BAT_CRITICAL        6.6    // Noodstop niveau

// Batterij-feed-forward op PWM (issue #34): nominale accuspanning (2S ~3,7 V/cel).
// Snelheid ∝ duty × v_bat; met duty_ff = (setpoint / MAX_SPEED_MM_S) *
// MOTOR_MAX_DUTY * (BAT_NOMINAL / v_bat) vangt de feed-forward de spanningsval
// op en hoeft de PID-integraal dat alleen niet meer op te vangen.
#define BAT_NOMINAL         7.4    // V (2S nominaal); vol 8,4 / leeg 6,6

// ==================== BUZZER ====================
// LET OP: er is GEEN status-LED meer. GPIO2 was dubbel bezet (onboard LED én
// US_REAR_TRIG). De achterste ultrasoon wint - de onboard LED op GPIO2 licht
// nu alleen nog mee met de trig-pulsjes (onmerkbaar).
#define PIN_BUZZER          32   // GPIO32 (free, PWM capable, geen boot conflict)

// ==================== NOODSTOP ====================
// ⚠️ GEEN GPIO3 (RX0)! Die pin is de UART0-ontvangstlijn: zodra de firmware
// hem als input instelt, werkt de seriele RX niet meer (bewezen 2026-11-29).
// Daardoor kon de kalibratie alleen starten met tekens die al in de UART-buffer
// stonden - een valkuil.
//
// GPIO0 is de BOOT-knop die al op de DevKitC zit (externe pull-up, actief LOW).
// Geen conflict met de UART, en je hebt meteen een fysieke knop. Let op: GPIO0
// is een strapping-pin, dus niet ingedrukt houden tijdens het opstarten
// (dan gaat het bord in download-modus).
#define PIN_EMERGENCY_STOP  0    // GPIO0 (BOOT-knop, input pull-up, actief LOW)

// ==================== WIFI / WEBSOCKET ====================
// Node-ID (zwerm-voorbereiding): elk bericht krijgt "id". Een commando met
// {"id":N} richt zich tot node N; 0 of weglaten = broadcast.
#define NODE_ID             1
#define WIFI_AP_SSID        "Rover_AP"
#define WIFI_AP_PASSWORD    "rover123"
#define WIFI_AP_CHANNEL     1
#define WS_PORT             80
#define WS_PATH             "/ws"

// ==================== CORE TOEWIJZING ====================
// Core 0: Real-time motor control, sensor polling, PID (1kHz loop)
// Core 1: WiFi, WebSocket, JSON, OTA, logging

#define TASK_CORE_0         0
#define TASK_CORE_1         1

// Loop frequenties
#define LOOP_RATE_HZ        1000   // Core 0: 1kHz real-time loop
#define SENSOR_RATE_HZ      100    // Sensor polling 100Hz
#define PID_SAMPLE_MS       10     // Snelheidsvenster PID: 10ms = 100Hz

// Snelheidslimieten (mm/s). 350 is haalbaar met de 70% duty-clamp (volle accu
// ~550 mm/s); hoger laat de I-term tegen de begrenzing aanlopen (windup).
#define MAX_SPEED_MM_S      350.0f
#define MAX_TURN_MM_S       200.0f  // differentieel bij volledige stuuruitslag

// Test-modi voor het tunen (issue #15)
#define RAMP_MM_S_PER_S     100.0f  // setpoint-oploopsnelheid in de ramp-test
#define TELEMETRY_RATE_HZ   50     // Telemetrie naar Pi 50Hz (default; instelbaar `{"tlm":N}`, #30)
#define WS_HEARTBEAT_MS     1000   // WebSocket heartbeat

#endif // PINOUT_H