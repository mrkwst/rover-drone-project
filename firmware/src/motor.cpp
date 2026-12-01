#include <Arduino.h>
#include "pinout.h"
#include "control_logic.h"
#include "pid_work.h"
#include "state.h"
#include "motor.h"

// ==================== MOTOR HELPERS ====================
void motor_set_pwm(int pwm_L, int pwm_R) {
  pwm_L = constrain(pwm_L, -MOTOR_MAX_DUTY, MOTOR_MAX_DUTY);
  pwm_R = constrain(pwm_R, -MOTOR_MAX_DUTY, MOTOR_MAX_DUTY);
  
  // Linker motor
  if (pwm_L >= 0) {
    digitalWrite(PIN_MOTOR_AIN1, HIGH);
    digitalWrite(PIN_MOTOR_AIN2, LOW);
  } else {
    digitalWrite(PIN_MOTOR_AIN1, LOW);
    digitalWrite(PIN_MOTOR_AIN2, HIGH);
  }
  ledcWrite(0, abs(pwm_L));
  
  // Rechter motor
  if (pwm_R >= 0) {
    digitalWrite(PIN_MOTOR_BIN1, HIGH);
    digitalWrite(PIN_MOTOR_BIN2, LOW);
  } else {
    digitalWrite(PIN_MOTOR_BIN1, LOW);
    digitalWrite(PIN_MOTOR_BIN2, HIGH);
  }
  ledcWrite(1, abs(pwm_R));

  // Onthouden voor de telemetrie (issue #15: spd.pwm)
  motor.pwm_L = pwm_L;
  motor.pwm_R = pwm_R;
}

void motor_enable(bool en) {
  motor.enabled = en;
  digitalWrite(PIN_MOTOR_STBY, en ? HIGH : LOW);
  if (!en) motor_set_pwm(0, 0);
}

// ==================== OBSTAKEL-REMMEN (issue #17 / #26) ====================
// De richtingbewuste clamp zelf (`clamp_obstacle_pwm` / `clamp_obstacle_sp`)
// staat in control_logic.h - puur en native getest (issue #24).
//
// Toegepast op twee plekken:
//   1. In de COMMANDO-weg (motor_drive / motor_drive_pid) -> setpoint/PWM.
//   2. In apply_pid_output() als extra slot op de deur (issue #26): de clamp op
//      het setpoint is niet genoeg, want de PID-integraal kan bij setpoint 0 nog
//      een positieve uitgave geven -> de rover kruipt door in het obstakel.
//
// De ramp-/staptests (#15) zetten de setpoints rechtstreeks en blijven werken
// op de bank (daar staat altijd iets binnen 10 cm -> gebruik 'Z').

// Differential drive: throttle + steer (open-loop, for manual mode)
void motor_drive(int throttle, int steer) {
  // throttle: -100..100, steer: -100..100
  int left = throttle + steer;
  int right = throttle - steer;
  
  // Schaal naar PWM range (max MOTOR_MAX_DUTY = 70%, zie pinout.h)
  left = map(constrain(left, -200, 200), -200, 200, -MOTOR_MAX_DUTY, MOTOR_MAX_DUTY);
  right = map(constrain(right, -200, 200), -200, 200, -MOTOR_MAX_DUTY, MOTOR_MAX_DUTY);

  // Richtingbewust obstakel-remmen (#17)
  motor_set_pwm(clamp_obstacle_pwm(left, obst_front, obst_rear, obst_stop_enabled),
                clamp_obstacle_pwm(right, obst_front, obst_rear, obst_stop_enabled));
}

// PID speed control: converteer throttle + steer naar snelheid setpoints
void motor_drive_pid(int throttle, int steer) {
  // Additief (niet multiplicatief): T=0 + S=100 moet op de plaats draaien.
  // De mix + begrenzing staan in control_logic.h (native getest, issue #24).
  SpeedPair sp = mix_differential(throttle, steer, MAX_SPEED_MM_S, MAX_TURN_MM_S);

  // Richtingbewust obstakel-remmen (#17): alleen de kant van het obstakel wordt
  // geblokkeerd, dus draaien en wegrijden kan altijd.
  // Publiceren onder de portMUX (issue #33): Core 0 leest de setpoints in de
  // PID-lus, dus geen losse double-write vanaf Core 1.
  control_apply_setpoint(
      clamp_obstacle_sp(sp.L, obst_front, obst_rear, obst_stop_enabled),
      clamp_obstacle_sp(sp.R, obst_front, obst_rear, obst_stop_enabled));

  // De PID rekent op 100 Hz in update_pid_speed() en zet daar de motoren;
  // hier alleen de setpoints aanpassen.
}

// Anti-windup voor de obstakel-rem (issue #26).
// PID_v1 heeft geen nette "wis de integraal"-knop. Initialize() - aangeroepen
// bij de MANUAL->AUTOMATIC-overgang - zet `outputSum = *myOutput`. Door de
// uitgave eerst op 0 te zetten en dan MANUAL->AUTOMATIC te doen, begint de
// integraal schoon. Zonder dit blijft de opgebouwde integraal bij setpoint 0
// de uitgave positief duwen -> de rover kruipt in het obstakel.
void pid_clear_integral(PID &pid, double &out) {
  out = 0;
  pid.SetMode(MANUAL);
  pid.SetMode(AUTOMATIC);
}

// Pas PID output toe op motoren
void apply_pid_output() {
  // Batterij-feed-forward op PWM (issue #34): snelheid ∝ duty × v_bat.
  //   duty_ff = (setpoint / MAX_SPEED_MM_S) * MOTOR_MAX_DUTY * (BAT_NOMINAL / v_bat)
  // De PID (pid_output_*) corrigeert alleen de restfout; totaal begrensd op
  // ±MOTOR_MAX_DUTY. v_bat: echte accuspanning, of sim_v_bat in simulatie.
  // Onderdeel van de motorsturing: dit is de expliciet gevraagde wijziging (#34).
  float v_bat = sim_enabled ? sim_v_bat : sensors.bat_voltage;

  int out_L = duty_with_feedforward((float)pid_output_L, (float)pid_setpoint_L, v_bat, MOTOR_MAX_DUTY);
  int out_R = duty_with_feedforward((float)pid_output_R, (float)pid_setpoint_R, v_bat, MOTOR_MAX_DUTY);

  // Richtingbewuste rem ook HIER toepassen (issue #26). De clamp op het setpoint
  // in motor_drive_pid() is niet genoeg, want de integraal kan bij setpoint 0
  // nog een positieve uitgave geven.
  int pwm_L = clamp_obstacle_pwm(out_L, obst_front, obst_rear, obst_stop_enabled);
  int pwm_R = clamp_obstacle_pwm(out_R, obst_front, obst_rear, obst_stop_enabled);

  // Als de rem de uitgave heeft afgekapt, de integraal van die kant wissen.
  if (pwm_L != out_L) pid_clear_integral(pid_L, pid_output_L);
  if (pwm_R != out_R) pid_clear_integral(pid_R, pid_output_R);

  motor_set_pwm(pwm_L, pwm_R);
}
