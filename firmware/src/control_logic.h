/**
 * control_logic.h - Pure, hardware-vrije regel-logica (issue #24)
 * ===============================================================
 *
 * Hier staat de rekenkundige kern die GEEN Arduino nodig heeft: geen
 * `Arduino.h`, geen globalen, alles via parameters. Daardoor kan precies
 * dezelfde code native getest worden met `pio test -e native`
 * (zie firmware/test/test_control_logic/), zonder ESP32.
 *
 * main.cpp gebruikt deze functies ongewijzigd, zodat de tests en de firmware
 * niet uit elkaar kunnen lopen. Alles is `inline` -> header-only, geen extra
 * .cpp en geen link-gedoe.
 */

#ifndef CONTROL_LOGIC_H
#define CONTROL_LOGIC_H

#include "pinout.h"   // MOTOR_MAX_DUTY, MAX_SPEED_MM_S, MAX_TURN_MM_S, TICKS_PER_MM

// ==================== RICHTINGBEWUSTE OBSTAKEL-REM (issue #17 / #26) ========
// Alleen de richting waarin het obstakel zit wordt geblokkeerd; wegrijden of
// wegdraaien blijft dus altijd mogelijk. `enabled` = de obstakel-rem staat aan
// (met 'Z' uit te zetten op de bank, waar altijd iets binnen 10 cm staat).

inline int clamp_obstacle_pwm(int pwm, bool obst_front, bool obst_rear, bool enabled) {
  if (!enabled) return pwm;
  if (obst_front && pwm > 0) return 0;   // voor-obstakel: niet vooruit
  if (obst_rear  && pwm < 0) return 0;   // achter-obstakel: niet achteruit
  return pwm;
}

inline double clamp_obstacle_sp(double mm_s, bool obst_front, bool obst_rear, bool enabled) {
  if (!enabled) return mm_s;
  if (obst_front && mm_s > 0) return 0;
  if (obst_rear  && mm_s < 0) return 0;
  return mm_s;
}

// ==================== DIFFERENTIEEL: throttle/steer -> setpoints ============
// Additief (niet multiplicatief): T=0 + S=100 moet op de plaats draaien.
// De som wordt begrensd op ±max_speed (zelfde gedrag als de oude `constrain`).
struct SpeedPair {
  float L;
  float R;
};

inline SpeedPair mix_differential(float throttle_pct, float steer_pct,
                                  float max_speed, float max_turn) {
  float base = (throttle_pct / 100.0f) * max_speed;
  float turn = (steer_pct / 100.0f) * max_turn;

  SpeedPair p;
  p.L = base + turn;
  p.R = base - turn;

  if (p.L >  max_speed) p.L =  max_speed;
  if (p.L < -max_speed) p.L = -max_speed;
  if (p.R >  max_speed) p.R =  max_speed;
  if (p.R < -max_speed) p.R = -max_speed;
  return p;
}

// ==================== ENCODER: ticks -> mm/s ================================
// delta_ticks = aantal ticks in het venster (met teken!), dt_s = vensterlengte.
// Teken: kanaal B bepaalt de richting (zie de ISR's / issue #14).
inline float ticks_to_mm_s(long delta_ticks, float dt_s) {
  if (dt_s <= 0.0f) return 0.0f;
  return (float)((delta_ticks / TICKS_PER_MM) / dt_s);
}

// ==================== LIJNSENSOREN: gewogen gemiddelde ======================
// raw[4] = ruwe ADC (0..4095) op [L2, L1, R1, R2] (zie pinout.h).
// De firmware inverteert (4095 - raw): hoog = lijn. Alleen waarden boven de
// drempel tellen mee. Geen lijn gezien -> 0.0 (midden).
// Positie: -1.5 (uiterst links) .. +1.5 (uiterst rechts).
inline float compute_line_pos(const int raw[4], int threshold) {
  static const int weights[4] = {-150, -50, 50, 150};   // x100 voor integer math
  long weighted_sum = 0;
  long total = 0;

  for (int i = 0; i < 4; i++) {
    int val = 4095 - raw[i];                 // inverteren: hoog = lijn
    if (val > threshold) {
      weighted_sum += (long)val * weights[i];
      total += val;
    }
  }

  if (total <= 0) return 0.0f;
  return (float)weighted_sum / (float)total / 100.0f;
}

// ==================== RAMP-TEST (issue #15) =================================
// Lineair oplopend setpoint; stopt op `target_mm_s`.
inline float ramp_setpoint(float elapsed_s, float rate_mm_s_per_s, float target_mm_s) {
  float sp = rate_mm_s_per_s * elapsed_s;
  if (sp >= target_mm_s) return target_mm_s;
  return sp;
}

#endif // CONTROL_LOGIC_H
