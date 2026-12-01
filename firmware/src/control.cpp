#include <Arduino.h>
#include "pinout.h"
#include "control_logic.h"
#include "pid_work.h"
#include "state.h"
#include "motor.h"
#include "control.h"

// ==================== TEST-MODI VOOR HET TUNEN (issue #15) ====================
// Twee manieren om de PID te bekijken zonder handmatig te sturen:
//
//   {"ramp":1}          -> setpoint loopt lineair op van 0 naar RAMP-doel
//   {"step":200}        -> setpoint springt direct naar 200 mm/s (beide wielen)
//   {"ramp":1,"step":150} -> ramp tot 150 mm/s
//
// De ground station herhaalt het commando (~10 Hz) zodat de veiligheids-timeout
// niet afgaat. Een nieuwe "ramp" start NIET opnieuw zolang er al een loopt.
// (De variabelen test_ramp_* staan in state.cpp / state.h - issue #32.)

void start_test_ramp(float target_mm_s) {
  test_ramp_target   = constrain(target_mm_s, 0.0f, MAX_SPEED_MM_S);
  test_ramp_start_ms = millis();
  test_ramp_active   = true;
  Serial.printf("TEST: ramp 0 -> %.0f mm/s @ %.0f mm/s per s\n",
                test_ramp_target, RAMP_MM_S_PER_S);
}

// Elke 1 ms vanuit de Core-0-lus, vóór update_pid_speed()
void update_test_ramp() {
  if (!test_ramp_active) return;
  float elapsed = (millis() - test_ramp_start_ms) / 1000.0f;
  float sp = ramp_setpoint(elapsed, RAMP_MM_S_PER_S, test_ramp_target);
  if (sp >= test_ramp_target) {
    test_ramp_active = false;
    Serial.println("TEST: ramp klaar");
  }
  // Publiceren onder de portMUX (issue #33): nooit een losse double schrijven
  // die Core 1 (telemetrie) tegelijk leest.
  control_apply_setpoint(sp, sp);
  control_touch_last_cmd(millis());   // de ramp houdt zichzelf in leven

  // Voortgang op de seriele poort (2 Hz) - zodat je het ook op de werkbank ziet
  static uint32_t last_print = 0;
  if (millis() - last_print > 500) {
    last_print = millis();
    Serial.printf("RAMP set=%.0f  links %.0f mm/s (pwm %d)  rechts %.0f mm/s (pwm %d)\n",
                  sp, speed_L, motor.pwm_L, speed_R, motor.pwm_R);
  }
}

// ==================== SIMULATIEMODUS (issue #23) ====================
// Doet de encoderpulsen na alsof de motoren draaien. Daarmee zijn de PID-lus,
// de telemetrie en het dashboard END-TO-END te testen zonder motoren.
//
// ⚠️ Alleen voor de werkbank. Staat NIET in NVS: een reboot zet hem uit.
// In de telemetrie verschijnt "sim":true zodat je het nooit vergeet.
// (sim_enabled / sim_v_* / sim_delta_* staan in state.cpp / state.h - #32.)

// Snelheid bij volle duty + BAT_NOMINAL. = MAX_SPEED_MM_S (issue #34): de
// feed-forward rekent op MAX_SPEED-scaling, en een volle duty hoort dan tot
// MAX_SPEED te leiden -> schaal klopt met de feed-forward, PID hoeft minder.
#define SIM_MAX_MM_S  MAX_SPEED_MM_S
#define SIM_TAU_L     0.40f          // tijdconstante links (s)
#define SIM_TAU_R     0.55f          // rechts trager - zoals echte motoren verschillen

// Model: de snelheid volgt de TOEGEPASTE duty (PID + batterij-feed-forward,
// zie apply_pid_output) met een eerste-orde respons (traagheid), EN is
// spannings-bewust (issue #34): snelheid ∝ duty × v_bat. Fysiek kloppend:
// een lagere accuspanning geeft minder snelheid, tenzij de feed-forward de
// duty omhoog bijstelt - precies wat dit laat zien vóór de accu er is.
//
// We rekenen met pid_output + feed-forward en NIET motor.pwm: op de bank is er
// geen accu, dus de accu-noodstop zet de motoren uit - maar de regelaar hoort
// wel te rekenen. In simulatie is v_bat = sim_v_bat (issue #34-knop).
void update_sim_motor(float dt, bool pid_mode) {
  // zelfde totale duty als apply_pid_output() toepast (issue #34); in
  // handmatige modus (mode!=1) is er geen PID-uitgave/verse setpoint.
  int duty_L = sim_applied_duty((float)pid_output_L, (float)pid_setpoint_L, sim_v_bat, MOTOR_MAX_DUTY, pid_mode);
  int duty_R = sim_applied_duty((float)pid_output_R, (float)pid_setpoint_R, sim_v_bat, MOTOR_MAX_DUTY, pid_mode);

  // Richtingbewuste obstakel-rem ook hier toepassen (issue #26/#34-pariteit):
  // zelfde clamp_obstacle_pwm als apply_pid_output() op de echte motorweg, zodat
  // de sim GEEN beweging toont waar de echte firmware stopt.
  duty_L = clamp_obstacle_pwm(duty_L, obst_front, obst_rear, obst_stop_enabled);
  duty_R = clamp_obstacle_pwm(duty_R, obst_front, obst_rear, obst_stop_enabled);

  float tgt_L = sim_target_speed_mm_s(duty_L, MOTOR_MAX_DUTY, sim_v_bat, SIM_MAX_MM_S, BAT_NOMINAL);
  float tgt_R = sim_target_speed_mm_s(duty_R, MOTOR_MAX_DUTY, sim_v_bat, SIM_MAX_MM_S, BAT_NOMINAL);
  sim_v_L += (tgt_L - sim_v_L) * (dt / SIM_TAU_L);
  sim_v_R += (tgt_R - sim_v_R) * (dt / SIM_TAU_R);
  sim_delta_L = lroundf(sim_v_L * TICKS_PER_MM * dt);
  sim_delta_R = lroundf(sim_v_R * TICKS_PER_MM * dt);
}

// ==================== PID SPEED CONTROL ====================
// Snelheid wordt gemeten over een venster van PID_SAMPLE_MS (10 ms).
// Bij 1 kHz was één tick al ~26% fout (3.8 ticks per ms bij volle snelheid);
// over 10 ms zijn het ~38 ticks (~2.6%). De PID rekent daarom op 100 Hz.
void update_pid_speed() {
  static long last_enc_L = 0, last_enc_R = 0;
  static uint32_t last_sample_us = 0;

  uint32_t now_us = micros();
  uint32_t elapsed_us = now_us - last_sample_us;
  if (elapsed_us < (uint32_t)PID_SAMPLE_MS * 1000UL) return;

  // Echte verstreken tijd - geen aanname dat de loop exact 1 ms duurt
  float dt = elapsed_us / 1000000.0;
  last_sample_us = now_us;

  // Issue #33: commando/setpoints/noodstop in ÉÉN snapshot. PID_v1 houdt
  // pointers naar pid_setpoint_L/R; die Core-0-werkkopie wordt hier uit de
  // gedeelde state bijgewerkt. Core 1 leest het setpoint uit control_snapshot().
  ControlState cs = control_snapshot();
  pid_setpoint_L = cs.setpoint_L;
  pid_setpoint_R = cs.setpoint_R;

  long delta_L, delta_R;
  if (sim_enabled) {
    // Gesimuleerde encoder (issue #23): geen hardware nodig
    update_sim_motor(dt, cs.mode == 1);
    delta_L = sim_delta_L;
    delta_R = sim_delta_R;
    noInterrupts();                    // teller laten meelopen voor de telemetrie
    enc_count_L += delta_L;
    enc_count_R += delta_R;
    interrupts();
    last_enc_L = enc_count_L;
    last_enc_R = enc_count_R;
  } else {
    // Atomair uitlezen: de ISR kan de teller tussen twee reads ophogen
    noInterrupts();
    long enc_L = enc_count_L;
    long enc_R = enc_count_R;
    interrupts();
    delta_L = enc_L - last_enc_L;
    delta_R = enc_R - last_enc_R;
    last_enc_L = enc_L;
    last_enc_R = enc_R;
  }

  // Ticks -> mm/s MET TEKEN (TICKS_PER_MM uit pinout.h: 13.10 ticks/mm).
  // Negatief = achteruit (kanaal B bepaalt de richting, zie de ISR's / #14).
  speed_L = ticks_to_mm_s(delta_L, dt);
  speed_R = ticks_to_mm_s(delta_R, dt);

  // PID input = gemeten snelheid, setpoint = gewenste snelheid
  pid_input_L = speed_L;
  pid_input_R = speed_R;

  // Alleen in AUTO (mode 1) laten rekenen en toepassen (issue #38).
  // In handmatige modus NIET doorrekenen: het setpoint is dan verouderd (nog
  // van een vorige auto-run) terwijl pid_input de echte snelheid volgt, dus de
  // integraal loopt op -> bij het omschakelen naar auto schiet de rover eerst
  // verkeerd. Door de regelaar in MANUAL te houden (en de uitgave op 0) begint
  // de overgang naar AUTO via Initialize() met een SCHONE integraal:
  //   outputSum = *myOutput = 0, lastInput = huidige snelheid.
  if (cs.mode == 1) {
    pid_L.SetMode(AUTOMATIC);
    pid_R.SetMode(AUTOMATIC);
    pid_L.Compute();
    pid_R.Compute();
    apply_pid_output();
  } else {
    pid_L.SetMode(MANUAL);
    pid_R.SetMode(MANUAL);
    pid_output_L = 0;
    pid_output_R = 0;
  }

  // Publiceer de PID-uitgave onder dezelfde portMUX (#33): de telemetrie op
  // Core 1 leest nooit een losse double. Dit gebeurt NA Compute() en na een
  // eventuele integraal-reset, zodat de snapshot de werkelijk gebruikte waarde
  // bevat.
  control_set_pid_output(pid_output_L, pid_output_R);

  // Simulatiemodus: 2 Hz statusregel zodat je op de bank kunt meekijken (#23).
  // `uit` = PID-uitgave (EXCLUSIEF duty_ff; wat de regelaar zelf wil);
  // `pwm` = toegepaste PWM inclusief feed-forward + obstakel-clamp, net als
  // spd.pwmL/R. Op de bank (geen accu) kan de accu-noodstop de werkelijke
  // motorsturing daarna nog op 0 zetten; de regelaar hoort wel te rekenen.
  if (sim_enabled) {
    static uint32_t last_sim = 0;
    if (millis() - last_sim > 500) {
      last_sim = millis();
      Serial.printf("SIM set=%4.0f/%4.0f  meet=%4.0f/%4.0f  uit=%4.0f/%4.0f  pwm=%4d/%4d\n",
                    pid_setpoint_L, pid_setpoint_R, speed_L, speed_R,
                    pid_output_L, pid_output_R, motor.pwm_L, motor.pwm_R);
    }
  }
}

