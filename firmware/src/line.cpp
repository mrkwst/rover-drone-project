#include <Arduino.h>
#include "pinout.h"
#include "control_logic.h"
#include "state.h"
#include "line.h"

// ==================== LINE SENSORS ====================
// ALLE 4 OP ADC1 PINNEN (GPIO 36, 39, 34, 35) - werken normaal met WiFi
// Layout: [L2, L1, R1, R2] = indexes [0, 1, 2, 3]
void read_line_sensors() {
  // Alle 4 direct lezen (ADC1, geen WiFi conflict)
  sensors.line_raw[0] = analogRead(PIN_LINE_L2);  // GPIO36 - Linksbuiten
  sensors.line_raw[1] = analogRead(PIN_LINE_L1);  // GPIO39 - Linksbinnen
  sensors.line_raw[2] = analogRead(PIN_LINE_R1);  // GPIO34 - Rechtsbinnen
  sensors.line_raw[3] = analogRead(PIN_LINE_R2);  // GPIO35 - Rechtsbuiten

  // 'l' op de seriele poort: min/max bijhouden om het bereik op de ECHTE
  // montagehoogte te bepalen (issue #18). Zie docs/wiring.md.
  if (line_debug) {
    for (int i = 0; i < 4; i++) {
      if (sensors.line_raw[i] < line_min[i]) line_min[i] = sensors.line_raw[i];
      if (sensors.line_raw[i] > line_max[i]) line_max[i] = sensors.line_raw[i];
    }
    static uint32_t last_line_dbg = 0;
    if (millis() - last_line_dbg > 500) {
      last_line_dbg = millis();
      Serial.printf("LINE %4d %4d %4d %4d | min %4d %4d %4d %4d | max %4d %4d %4d %4d\n",
                    sensors.line_raw[0], sensors.line_raw[1],
                    sensors.line_raw[2], sensors.line_raw[3],
                    line_min[0], line_min[1], line_min[2], line_min[3],
                    line_max[0], line_max[1], line_max[2], line_max[3]);
    }
  }
  
  // Gewogen gemiddelde voor lijnpositie (-1.5 .. +1.5).
  // De berekening staat in control_logic.h (native getest, issue #24); hier
  // alleen de aanroep met de LINE_THRESHOLD uit pinout.h.
  sensors.line_pos = compute_line_pos(sensors.line_raw, LINE_THRESHOLD);
  sensors.line_last_ms = millis();
}

