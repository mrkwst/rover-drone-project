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

#include <cstdint>
#include <cstddef>
#include <string>
#include <deque>
#include <vector>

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

// ==================== BATTERIJ FEED-FORWARD op PWM (issue #34) =============
// Snelheid ∝ duty × accuspanning. Bij een volle accu (8,4 V) is dezelfde duty
// ~21% sneller dan bij een lege (6,6 V); zonder compensatie moet de
// PID-integraal dat volledig opvangen (traag, windup-gevoelig).
//
// Feed-forward term:
//   duty_ff = (setpoint / MAX_SPEED_MM_S) * MOTOR_MAX_DUTY * (BAT_NOMINAL / v_bat)
//
// v_bat onbekend/ongeldig (<= 0 of NaN) -> GEEN feed-forward: val terug op
// PID-only (de accu-noodstop in safety.cpp blijft de veiligheid verzorgen).
// setpoint 0 -> duty_ff 0. De totale duty wordt begrensd op ±motor_max_duty
// (motor_set_pwm klemt nogmaals).
inline float battery_feedforward_duty(float setpoint_mm_s, float v_bat) {
  if (!(v_bat > 0.0f)) return 0.0f;             // geen geldige meting -> geen FF
  float duty_ff = (setpoint_mm_s / MAX_SPEED_MM_S) * (float)MOTOR_MAX_DUTY *
                  (BAT_NOMINAL / v_bat);
  if (duty_ff != duty_ff) return 0.0f;          // NaN-guard
  return duty_ff;
}

// Totale PWM-duty = PID-restfout + feed-forward, begrensd op ±motor_max_duty.
inline int duty_with_feedforward(float pid_out, float setpoint_mm_s, float v_bat,
                                 int motor_max_duty) {
  float total = pid_out + battery_feedforward_duty(setpoint_mm_s, v_bat);
  if (total != total) return 0;                 // NaN-guard
  if (total >  (float)motor_max_duty) return  motor_max_duty;
  if (total < -(float)motor_max_duty) return -motor_max_duty;
  return (int)total;                            // trunceren zoals (int)pid_out
}

// ==================== SPANNINGS-BEWUSTE SIMULATOR (issue #23 + #34) =========
// Motormodel: snelheid ∝ toegepaste duty × accuspanning (fysiek kloppend).
// Calibratie: bij volle duty EN v_bat == bat_nominal -> sim_max_at_nominal_mm_s.
// Toegepaste duty voor het SIMULATIEMODEL: zelfde totaal als apply_pid_output,
// maar 0 als de PID niet actief is (handmatige modus -> geen PID-uitgave en
// geen verse setpoint; anders zou de feed-forward de simulator toch laten rijden).
inline int sim_applied_duty(float pid_out, float setpoint_mm_s, float v_bat,
                            int motor_max_duty, bool auto_mode) {
  if (!auto_mode) return 0;
  return duty_with_feedforward(pid_out, setpoint_mm_s, v_bat, motor_max_duty);
}

inline float sim_target_speed_mm_s(float applied_duty, float motor_max_duty,
                                   float v_bat, float sim_max_at_nominal_mm_s,
                                   float bat_nominal) {
  if (motor_max_duty <= 0.0f || bat_nominal <= 0.0f) return 0.0f;
  return (applied_duty / motor_max_duty) * sim_max_at_nominal_mm_s *
         (v_bat / bat_nominal);
}

// ==================== RAMP-TEST (issue #15) =================================
// Lineair oplopend setpoint; stopt op `target_mm_s`.
inline float ramp_setpoint(float elapsed_s, float rate_mm_s_per_s, float target_mm_s) {
  float sp = rate_mm_s_per_s * elapsed_s;
  if (sp >= target_mm_s) return target_mm_s;
  return sp;
}


// ============================================================================
// TELEMETRIE (issue #30): schema-versie `"v":1`, instelbare rate `{"tlm":N}`,
// en een kleine ringbuffer met de laatste ~2 s telemetrie + replay.
// Pure logica; firmware (comms.cpp) + native tests (`pio test -e native`).
// ============================================================================


// ==================== SCHEMA-VERSIE ====================
// `"v":1` in elk telemetrie-frame; ground station kan het schema kiezen.
#define TELEMETRY_SCHEMA_VERSION 1

// ==================== INSTELBARE RATE ====================
// `{"tlm":N}` = telemetrie-frequentie in Hz. Default TELEMETRY_RATE_HZ (50).
#define TELEMETRY_RATE_MIN_HZ 1.0f
#define TELEMETRY_RATE_MAX_HZ 100.0f

// ==================== RINGBUFFER-OMVANG ====================
// Laatste ~2 s telemetrie bewaren (TLM_BUFFER_WINDOW_MS) + harde capacity.
#define TLM_BUFFER_FRAMES   200     // ~2 s @100Hz; ~4 s @50Hz (tijd knipt bij)
#define TLM_BUFFER_WINDOW_MS 2000   // ~2 s telemetrie bewaren voor replay

// Begrens een gevraagde rate; NaN/invalid -> default; buiten bereik -> klem.
inline float tlm_rate_clamp(float hz, float fallback = (float)TELEMETRY_RATE_HZ) {
  if (!(hz == hz)) return fallback;                 // NaN -> default
  if (hz < TELEMETRY_RATE_MIN_HZ) return TELEMETRY_RATE_MIN_HZ;
  if (hz > TELEMETRY_RATE_MAX_HZ) return TELEMETRY_RATE_MAX_HZ;
  return hz;
}

// Verzendperiode in ms voor een (geklemde) rate; nooit 0 ms.
inline uint32_t tlm_period_ms(float hz) {
  float rate = tlm_rate_clamp(hz);
  uint32_t period = (uint32_t)(1000.0f / rate + 0.5f);
  return period < 1 ? 1 : period;
}

// ==================== TELEMETRY RINGBUFFER ====================
struct TelemetryFrame {
  uint32_t seq;     // monotone volgnummer (1,2,3,...)
  uint32_t t_ms;    // frame-tijd in ms (millis() op de rover)
  std::string json; // geserialiseerde telemetrie
};

class TelemetryRingBuffer {
 public:
  explicit TelemetryRingBuffer(size_t capacity = TLM_BUFFER_FRAMES,
                               uint32_t window_ms = TLM_BUFFER_WINDOW_MS)
      : capacity_(capacity == 0 ? 1 : capacity), window_ms_(window_ms) {}

  // Voeg een frame toe; kent een nieuwe `seq` toe en geeft die terug.
  uint32_t push(uint32_t t_ms, const std::string& json) {
    uint32_t seq = ++last_seq_;
    frames_.push_back(TelemetryFrame{seq, t_ms, json});
    evict(t_ms);
    return seq;
  }

  // Alle frames met seq > since_seq, in volgorde (voor replay bij herverbinden).
  std::vector<TelemetryFrame> since(uint32_t since_seq) const {
    std::vector<TelemetryFrame> out;
    for (const TelemetryFrame& f : frames_) {
      if (f.seq > since_seq) out.push_back(f);
    }
    return out;
  }

  size_t size() const { return frames_.size(); }
  uint32_t last_seq() const { return last_seq_; }
  bool empty() const { return frames_.empty(); }

 private:
  void evict(uint32_t newest_ms) {
    while (frames_.size() > capacity_) frames_.pop_front();
    // Tijdvenster t.o.v. het nieuwste frame; (int32_t) handelt millis()-wrap af.
    while (!frames_.empty() &&
           (int32_t)(newest_ms - frames_.front().t_ms) > (int32_t)window_ms_) {
      frames_.pop_front();
    }
  }

  size_t capacity_;
  uint32_t window_ms_;
  uint32_t last_seq_ = 0;
  std::deque<TelemetryFrame> frames_;
};


#endif // CONTROL_LOGIC_H
