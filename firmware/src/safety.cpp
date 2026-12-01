#include <Arduino.h>
#include "pinout.h"
#include "state.h"
#include "motor.h"
#include "safety.h"

const uint32_t CMD_TIMEOUT_MS = 500;  // Noodstop na 500ms geen commando
// ==================== SAFETY CHECKS ====================
void safety_check() {
  // Issue #33: last_cmd_ms/emergency_stop zijn gedeeld met Core 1. Eén
  // snapshot per check; wijzigingen publiceren we via control_set_emergency_stop.
  ControlState cs = control_snapshot();

  // 1. Commando timeout (alleen in auto mode of als motors enabled)
  if (motor.enabled && (millis() - cs.last_cmd_ms > CMD_TIMEOUT_MS)) {
    Serial.println("SAFETY: Command timeout - EMERGENCY STOP");
    motor_enable(false);
    control_set_emergency_stop(true);
    cs.emergency_stop = true;   //zelfde tick: niet nog eens loggen bij accu
  }
  
  // 2. Batterij laag
  // Edge-triggered: safety_check loopt op 1 kHz - alleen loggen bij de overgang,
  // anders overspoelt het de seriële poort.
  if (sensors.bat_voltage < BAT_CRITICAL) {
    if (!cs.emergency_stop) {
      Serial.printf("SAFETY: Battery critical %.2fV - EMERGENCY STOP\n", sensors.bat_voltage);
    }
    motor_enable(false);
    control_set_emergency_stop(true);
  } else if (sensors.bat_voltage < BAT_LOW_WARNING) {
    // Alleen waarschuwing via telemetrie
  }

  // 3. Obstakel-detectie: voor EN achter apart, met HYSTERESE (issue #17).
  //    Trigger onder US_STOP_CM, pas vrijgeven boven US_RELEASE_CM.
  //    Zonder hysterese flikkert de log zodra de afstand op de grens staat.
  //    Bij een timeout (-1) houden we de vorige toestand vast: fail-safe.
  //
  //    LET OP: dit REMT NIET zelf. Het zet alleen de vlaggen; het remmen
  //    gebeurt richtingbewust in motor_drive_pid() / motor_drive(), zodat je
  //    altijd WEG kunt rijden van het obstakel.
  if (sensors.dist_front > 0) {
    if (!obst_front && sensors.dist_front < US_STOP_CM) {
      obst_front = true;
      Serial.printf("SAFETY: obstakel VOOR %dcm (< %dcm) - niet meer vooruit\n",
                    sensors.dist_front, US_STOP_CM);
    } else if (obst_front && sensors.dist_front > US_RELEASE_CM) {
      obst_front = false;
      Serial.printf("SAFETY: voor vrij %dcm (> %dcm)\n",
                    sensors.dist_front, US_RELEASE_CM);
    }
  }
  if (sensors.dist_rear > 0) {
    if (!obst_rear && sensors.dist_rear < US_STOP_CM) {
      obst_rear = true;
      Serial.printf("SAFETY: obstakel ACHTER %dcm (< %dcm) - niet meer achteruit\n",
                    sensors.dist_rear, US_STOP_CM);
    } else if (obst_rear && sensors.dist_rear > US_RELEASE_CM) {
      obst_rear = false;
      Serial.printf("SAFETY: achter vrij %dcm (> %dcm)\n",
                    sensors.dist_rear, US_RELEASE_CM);
    }
  }

  // 4. Emergency stop pin wordt in core0_task gecheckt (1kHz)
}

