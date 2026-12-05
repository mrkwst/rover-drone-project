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
#include "version.h"  // FW_VERSION (telemetrie-JSON wordt pas bij verzenden opgebouwd)

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>
#include <cmath>
#include <ArduinoJson.h>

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

// ==================== CROSS-CORE COMMANDO-STATE (issue #33) =================
// Alles wat de cores aan elkaar doorgeven en wat beide kanten lezen, in ÉÉN
// samenhangende snapshot:
//   - het rijcommando (T/S/M + tijdstempel),
//   - de PID-setpoints (mm/s),
//   - de PID-uitgave (voor de telemetrie),
//   - de noodstop en de safety-timeout (last_cmd_ms).
//
// Waarom: Core 1 schreef deze velden los en Core 0 las ze los. Een 8-byte
// `double` is op de ESP32 niet atomair, dus een lezer kon een half setpoint
// zien ("rover rijdt op een halve setpoint"). De firmware-glue (state.cpp)
// publiceert/leest daarom deze HELE struct binnen een portMUX-kritieke sectie;
// nooit meer een losse schrijfactie op een gedeeld veld.
//
// De overgangen hieronder zijn puur (geen lock, geen hardware) en worden native
// getest in test/test_control_state/. Zo blijven de semantics op één plek.
struct ControlState {
  int throttle = 0;          // -100..100
  int steer = 0;             // -100..100
  int mode = 0;              // 0=manual, 1=auto/PID, 2=estop clear
  uint32_t timestamp = 0;    // client-tijdstempel (of millis() bij ontvangst)
  double setpoint_L = 0.0;   // mm/s (64-bit: NOOIT los lezen/schrijven)
  double setpoint_R = 0.0;   // mm/s
  // PID-uitgave (exclusief batterij-feed-forward), gepubliceerd door Core 0
  // voor de telemetrie op Core 1. Ook 64-bit en daarom in dezelfde snapshot.
  double pid_output_L = 0.0;
  double pid_output_R = 0.0;
  bool emergency_stop = false;
  uint32_t last_cmd_ms = 0;  // laatste ECHTE rijcommando (safety-timeout, #20)
};

// Sla de commando-velden op. Raakt bewust last_cmd_ms, de noodstop en de
// setpoints NIET aan: een hartslag of controlebericht mag de motortimeout niet
// verversen (#20) en een lopende ramp/stap-setpoint blijft staan.
// De waarden worden ONGEWIJZIGD bewaard (net als voorheen): begrenzen gebeurt
// in de motorweg (mix_differential/constrain). Dit is puur de databrug.
inline ControlState control_state_apply_command_fields(ControlState s, int throttle,
                                                       int steer, int mode,
                                                       uint32_t timestamp) {
  s.throttle = throttle;
  s.steer = steer;
  s.mode = mode;
  s.timestamp = timestamp;
  return s;
}

// ==================== HARTSLAG IS GEEN RIJCOMMANDO (issue #63) ==============
// `{"hb":N}` is uitsluitend keepalive (#20). Zonder deze gate zouden de
// `| 0`-defaults van T/S/M van een hartslag een impliciet `M=0` maken en zo de
// auto-modus beëindigen. Daarom passen we de commandovelden alleen toe als het
// bericht GEEN hartslag is; mode, setpoints en tijdstempel blijven dan staan.
inline bool is_heartbeat_message(JsonVariantConst root) {
  JsonVariantConst hb = root["hb"];
  return hb.is<int>() || hb.is<bool>();
}

inline ControlState control_state_apply_drive_message(ControlState s,
                                                      JsonVariantConst root,
                                                      uint32_t now_ms) {
  if (is_heartbeat_message(root)) return s;
  return control_state_apply_command_fields(
      s, root["T"] | 0, root["S"] | 0, root["M"] | 0, root["t"] | now_ms);
}

// Verse rijopdracht: ververst de safety-timeout (alleen na de hb-check).
inline ControlState control_state_touch_last_cmd(ControlState s, uint32_t now_ms) {
  s.last_cmd_ms = now_ms;
  return s;
}

enum class DriveAction : uint8_t { None = 0, OpenLoop = 1, Pid = 2 };

struct DriveDecision {
  DriveAction action = DriveAction::None;
  bool clear_estop = false;
};

// Rijbeslissing voor één commando. `estop_clear` = het {"E":true}-veld.
//   - M:2 of E:true  -> noodstop wissen, maar NIET automatisch wegrijden;
//   - M:0            -> open-loop (manual);
//   - M:1            -> PID-setpoints (auto);
//   - actieve noodstop blokkeert elke motoractie (wissen moet bewust).
inline DriveDecision control_state_decide_drive(const ControlState& s,
                                                bool estop_clear) {
  DriveDecision d;
  if (s.mode == 2 || estop_clear) {
    d.clear_estop = true;
    return d;
  }
  if ((s.mode == 0 || s.mode == 1) && !s.emergency_stop) {
    d.action = (s.mode == 0) ? DriveAction::OpenLoop : DriveAction::Pid;
  }
  return d;
}

// ==================== TEST-MODI VIA DEZELFDE E-STOP-GUARD (#67) =============
// {"ramp":1}/{"step":N} schakelt naar PID en zet de motor aan, maar mag NOOIT
// zelfstandig een noodstop wissen. Daarom dezelfde beslissing als een gewoon
// rijcommando: een actieve e-stop blokkeert; wissen blijft een aparte, bewuste
// M:2/E-stap. `blocked_by_estop` geeft de comms-laag een expliciete reden om
// het testcommando te weigeren in plaats van het stil te negeren.
struct TestDriveDecision {
  bool allowed = false;
  bool blocked_by_estop = false;
};

inline TestDriveDecision control_state_decide_test_drive(const ControlState& s) {
  TestDriveDecision d;
  if (s.emergency_stop) {
    d.blocked_by_estop = true;
    return d;
  }
  // Zelfde beslispunt als een gewoon rijcommando in PID-modus (de testmodus
  // zet mode 1). clear_estop is hier bewust false: met mode 1 kan
  // control_state_decide_drive() dus nooit clear_estop zetten - dit pad wist
  // nooit iets. Alleen de PID-actie telt.
  ControlState probe = s;
  probe.mode = 1;
  DriveDecision drive = control_state_decide_drive(probe, false);
  d.allowed = (drive.action == DriveAction::Pid);
  return d;
}

// Publiceer een setpoint (ramp, stap-test of obstacle-clamp). Beide kanten
// worden op ±max_speed_mm_s begrensd; de rest van de state blijft ongemoeid.
inline ControlState control_state_apply_setpoint(ControlState s, double left,
                                                 double right,
                                                 double max_speed_mm_s) {
  if (left > max_speed_mm_s) left = max_speed_mm_s;
  if (left < -max_speed_mm_s) left = -max_speed_mm_s;
  if (right > max_speed_mm_s) right = max_speed_mm_s;
  if (right < -max_speed_mm_s) right = -max_speed_mm_s;
  s.setpoint_L = left;
  s.setpoint_R = right;
  return s;
}

inline ControlState control_state_set_estop(ControlState s, bool on) {
  s.emergency_stop = on;
  return s;
}

// ==================== NOODSTOP NIVEAU-GETRIGGERD (issue #62) ===============
// De commando-afhandeling op Core 1 neemt een snapshot en zet daarna pas
// motor_enable(true) + motor_drive*(). Zet Core 0 de noodstop precies TUSSEN
// die twee, dan zou de motor met een actieve noodstop aan kunnen blijven tot de
// 500 ms safety-timeout. Daarom dwingt de 1 kHz-lus dit elke cyclus opnieuw af.
//
// De afdwinging is ONVOORWAARDELIJK: zodra de noodstop actief is, moet de motor
// uit. We kijken bewust NIET naar `motor.enabled`. Reden: `motor_enable(true)`
// zet eerst `enabled = true` en pas daarna STBY HIGH. Wordt Core 1 daartussen
// gepreempt, dan kan Core 0 de motor al uit hebben gezet terwijl Core 1 daarna
// alsnog STBY HIGH + een PWM-uitgave schrijft. Eindstand: `enabled == false`,
// STBY HIGH, PWM != 0. Een gate op `enabled` ziet dat niet meer en zou de motor
// laten draaien. Onvoorwaardelijk uitzetten is idempotent en draait die te late
// schrijf binnen ≈1 ms + loopjitter (één Core-0-cyclus) terug.
//
// Wissen blijft een aparte, bewuste stap (control_state_decide_drive): deze
// functie heft de noodstop nooit op.
enum class Core0MotorAction : uint8_t { None = 0, Disable = 1 };

// Core 0, elke 1 kHz-cyclus: bij een actieve noodstop onvoorwaardelijk de motor
// uitzetten. Idempotent: herhaald aanroepen is veilig en nodig (zie #62-race).
inline Core0MotorAction core0_estop_action(const ControlState& s) {
  return s.emergency_stop ? Core0MotorAction::Disable : Core0MotorAction::None;
}

// Publiceer de PID-uitgave. Core 0 doet dit na Compute()/apply_pid_output();
// de telemetrie op Core 1 leest hem uit dezelfde snapshot. Beide doubles gaan
// dus nooit los over de core-grens.
inline ControlState control_state_set_pid_output(ControlState s, double left,
                                                 double right) {
  s.pid_output_L = left;
  s.pid_output_R = right;
  return s;
}

// ==================== GETESTE KRITIEKE SECTIE (issue #33) ==================
// Kleine state-store die de lock en de kopie/read-modify-write aan elkaar
// vastmaakt. state.cpp instantieert hem met een portMUX-lock; de native tests
// gebruiken een nep-lock die bijhoudt of de kopie en de mutatie écht BINNEN de
// sectie gebeuren. Zo is "snapshot buiten de sectie" een testfout i.p.v. een
// review-opmerking. De store is niet reentrant: elke operatie opent precies één
// keer de lock, dus er is geen enter->enter-pad.
template <typename State, typename Lock>
class LockedState {
 public:
  State snapshot() {
    lock_.lock();
    State copy = state_;
    lock_.unlock();
    return copy;
  }

  template <typename Fn>
  void update(Fn fn) {
    lock_.lock();
    state_ = fn(state_);
    lock_.unlock();
  }

 private:
  State state_{};
  Lock lock_{};
};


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

// ==================== VEILIGE CONTROLEBERICHT-GATE (PR #51 / B1) ==========
// De AANWEZIGHEID van `tlm` of `since` maakt het bericht een controlebericht.
// Ook null/bool/string/object/array keren dus hier terug; een ongeldige waarde
// valt NOOIT door naar het rijpad. `tlm` en `since` worden BEIDE verwerkt
// (issue #52 punt 2): eerst de rate, daarna de replay-aanvraag. Zo blijft een
// client die `{"tlm":N,"since":M}` stuurt niet in awaiting_since hangen.
// `isUnbound()` onderscheidt een afwezige key van een expliciete JSON-null.
inline float tlm_rate_clamp(float hz, float fallback);
struct TelemetryControl {
  bool handled = false;
  bool rate_valid = false;
  float rate_hz = (float)TELEMETRY_RATE_HZ;
  bool since_present = false;
  bool since_valid = false;
  uint32_t since_seq = 0;
};

inline TelemetryControl telemetry_control_message(JsonVariantConst root,
                                                   float current_rate_hz) {
  TelemetryControl out;
  out.rate_hz = current_rate_hz;
  JsonObjectConst obj = root.as<JsonObjectConst>();

  JsonVariantConst tlm = obj["tlm"];
  if (!tlm.isUnbound()) {
    out.handled = true;
    // ArduinoJson sluit bool bij beide numerieke checks uit.
    if (tlm.is<int>() || tlm.is<float>()) {
      float hz = tlm.as<float>();
      if (hz == hz) {                       // NaN -> ongeldig, rate ongewijzigd
        out.rate_valid = true;
        out.rate_hz = tlm_rate_clamp(hz, current_rate_hz);
      }
    }
  }

  JsonVariantConst since = obj["since"];
  if (!since.isUnbound()) {
    out.handled = true;
    out.since_present = true;
    // Alleen een JSON-integer in het volledige uint32-bereik is geldig;
    // bool, float (ook 1.0), string, null en containers zijn dat niet.
    if (since.is<uint32_t>()) {
      out.since_valid = true;
      out.since_seq = since.as<uint32_t>();
    }
  }
  return out;
}

// ==================== RINGBUFFER-OMVANG (issue #54) ====================
// De oude ring bewaarde per frame de volledige JSON-string (200 x 524 B =
// 104.800 B = 102,3 KiB) en alloceerde die bij static init. Dat past niet in
// het ESP32-DRAM (dram0_0_seg 124.580 B; ~75 kB vrij bij boot) -> bad_alloc.
//
// Nu bewaart de ring alleen de compacte binaire waarden; JSON wordt pas op het
// send-moment opgebouwd. De opslag is een vaste array in .bss (geen heap, geen
// allocatie bij static init). De harde bovengrens staat in de static_asserts
// onderaan: <= 120 B/frame en <= 24 KiB voor de hele ring.
#define TLM_BUFFER_FRAMES   200     // ~2 s @100Hz; tijdvenster knipt bij 50Hz
#define TLM_BUFFER_WINDOW_MS 2000   // ~2 s telemetrie bewaren voor replay
// Tijdelijke stackbuffer voor het JSON maken; NIET de ringopslag. Bewust 512
// en niet 384: een worst-case frame met ALLE velden is ~400 B.
#define TLM_FRAME_JSON_BYTES 512    // inclusief afsluitende NUL
#define TLM_FRAME_BINARY_MAX_BYTES 120  // hard budget per binair ringframe
#define TLM_RING_BUDGET_BYTES (24 * 1024)  // hard budget voor de hele ring
#define TLM_REPLAY_CHUNK 8          // max. frames per client per pump-iteratie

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

// ==================== TELEMETRY RINGBUFFER (binair, #54) ====================
// Begrens sensordata tot het compacte ringformaat (#54). Puur en native
// getest, zodat comms.cpp en de tests dezelfde grenzen gebruiken (issue #52).
inline int16_t sat_i16(long long v) {
  if (v > 32767) return 32767;
  if (v < -32768) return -32768;
  return (int16_t)v;
}

// NaN heeft geen geldige int-representatie. Zonder expliciete check wordt
// llround(NaN) undefined/INT64_MIN en belandt er -32768 in de telemetrie
// (issue #52 A3). Kies 0 als neutrale, zichtbaar ongeldige waarde.
inline int16_t sat_i16_round(double v) {
  if (!(v == v)) return 0;                 // NaN
  if (v > 32767.0) return 32767;           // ook +inf
  if (v < -32768.0) return -32768;         // ook -inf
  return (int16_t)llround(v);
}

inline int32_t sat_i32(long long v) {
  if (v > 2147483647LL) return 2147483647LL;
  if (v < -2147483648LL) return (-2147483647LL - 1);
  return (int32_t)v;
}

// Alleen de waarden die in het JSON-frame terechtkomen. Geen strings, geen
// pointers: dit is één compact, vast formaat dat veilig in .bss past.
struct TelemetrySample {
  int16_t dist_front;       // cm
  int16_t dist_rear;        // cm
  int16_t bat_d10;          // V x 10
  int16_t roll_d10;         // graden x 10
  int16_t pitch_d10;        // graden x 10
  int16_t yaw_d10;          // graden x 10
  int16_t speed_L;          // mm/s (afgerond)
  int16_t speed_R;
  int16_t setpoint_L;       // mm/s (afgerond)
  int16_t setpoint_R;
  int16_t pwm_L;            // werkelijk toegepaste PWM
  int16_t pwm_R;
  int16_t out_L;            // PID-uitgave exclusief feed-forward
  int16_t out_R;
  int16_t line_x100;        // lijnpositie x 100
  int16_t sim_v_bat_x100;   // V x 100 (alleen relevant als sim)
  // int16 i.p.v. uint8: het oude JSON-frame schreef cmd.mode ongewijzigd weg.
  // Met uint8 werd M:-1 stil 0 en M:300 stil 255 (issue #52 A1). int16
  // behoudt het protocolbereik; buiten ±32767 satureren we bewust.
  int16_t mode;             // 0=manual, 1=auto, 2=estop-clear
  bool estop;
  bool sim;
  bool obst_front;
  bool obst_rear;
  bool obst_enabled;
  int32_t enc_L;            // encoder-teller
  int32_t enc_R;
};

// Alle ruwe invoer van send_telemetry() op één plek. Zo is de mapping naar het
// compacte ringformaat pure, native geteste logica i.p.v. een handmatige kopie
// in de test (issue #52 A4).
struct TelemetryInputs {
  int dist_front = -1;
  int dist_rear = -1;
  float bat_voltage = 0.0f;
  float roll = 0.0f;
  float pitch = 0.0f;
  float yaw = 0.0f;
  long enc_L = 0;
  long enc_R = 0;
  float speed_L = 0.0f;
  float speed_R = 0.0f;
  double setpoint_L = 0.0;
  double setpoint_R = 0.0;
  int pwm_L = 0;
  int pwm_R = 0;
  double out_L = 0.0;
  double out_R = 0.0;
  float line_pos = 0.0f;
  int mode = 0;
  bool estop = false;
  bool sim = false;
  float sim_v_bat = 0.0f;
  bool obst_front = false;
  bool obst_rear = false;
  bool obst_enabled = true;
};

// Sensorwaarden -> compact ringformaat, inclusief saturatie/afronding (#52 A3).
inline TelemetrySample make_telemetry_sample(const TelemetryInputs& in) {
  TelemetrySample s{};
  s.dist_front = sat_i16(in.dist_front);
  s.dist_rear = sat_i16(in.dist_rear);
  s.bat_d10 = sat_i16_round(in.bat_voltage * 10.0);
  s.roll_d10 = sat_i16_round(in.roll * 10.0);
  s.pitch_d10 = sat_i16_round(in.pitch * 10.0);
  s.yaw_d10 = sat_i16_round(in.yaw * 10.0);
  s.enc_L = sat_i32(in.enc_L);
  s.enc_R = sat_i32(in.enc_R);
  s.speed_L = sat_i16_round(in.speed_L);
  s.speed_R = sat_i16_round(in.speed_R);
  s.setpoint_L = sat_i16_round(in.setpoint_L);
  s.setpoint_R = sat_i16_round(in.setpoint_R);
  s.pwm_L = sat_i16(in.pwm_L);
  s.pwm_R = sat_i16(in.pwm_R);
  s.out_L = sat_i16_round(in.out_L);
  s.out_R = sat_i16_round(in.out_R);
  s.line_x100 = sat_i16_round(in.line_pos * 100.0);
  s.mode = sat_i16(in.mode);
  s.estop = in.estop;
  s.sim = in.sim;
  s.sim_v_bat_x100 = sat_i16_round(in.sim_v_bat * 100.0);
  s.obst_front = in.obst_front;
  s.obst_rear = in.obst_rear;
  s.obst_enabled = in.obst_enabled;
  return s;
}

struct TelemetryFrame {
  TelemetrySample sample;
  uint32_t seq = 0;         // monotone volgnummer (1,2,3,...)
  uint32_t t_ms = 0;        // frame-tijd in ms (millis() op de rover)
  uint16_t clients = 0;     // ws.count() op het frame-moment
};

// Bouw een binair frame. `seq` wordt pas door TelemetryRingBuffer::push()
// toegekend, zodat de ring de enige seq-bron blijft.
inline TelemetryFrame make_telemetry_frame(const TelemetrySample& sample,
                                           uint32_t t_ms, uint16_t clients) {
  TelemetryFrame f;
  f.sample = sample;
  f.seq = 0;
  f.t_ms = t_ms;
  f.clients = clients;
  return f;
}

// Bouw het JSON-frame op het SEND-moment (live of replay). De velden en hun
// betekenis zijn identiek aan het oude protocol; alleen de opslag is binair.
// Geeft 0 terug als de buffer te klein is (nooit een afgekapt frame).
inline size_t serialize_telemetry_frame(const TelemetryFrame& f, char* out,
                                        size_t cap) {
  if (!out || cap == 0) return 0;
  JsonDocument doc;
  doc["v"] = TELEMETRY_SCHEMA_VERSION;
  doc["seq"] = f.seq;
  doc["t"] = f.t_ms;
  doc["up"] = f.t_ms / 1000;             // uptime in s (#20)
  doc["cl"] = f.clients;
  doc["fw"] = FW_VERSION;
  doc["id"] = NODE_ID;
  doc["dF"] = f.sample.dist_front;
  doc["dR"] = f.sample.dist_rear;
  doc["bat"] = f.sample.bat_d10 / 10.0;
  doc["imu"]["r"] = f.sample.roll_d10 / 10.0;
  doc["imu"]["p"] = f.sample.pitch_d10 / 10.0;
  doc["imu"]["y"] = f.sample.yaw_d10 / 10.0;
  doc["enc"]["L"] = f.sample.enc_L;
  doc["enc"]["R"] = f.sample.enc_R;
  doc["spd"]["L"] = f.sample.speed_L;
  doc["spd"]["R"] = f.sample.speed_R;
  doc["spd"]["setL"] = f.sample.setpoint_L;
  doc["spd"]["setR"] = f.sample.setpoint_R;
  doc["spd"]["pwmL"] = f.sample.pwm_L;
  doc["spd"]["pwmR"] = f.sample.pwm_R;
  doc["spd"]["outL"] = f.sample.out_L;
  doc["spd"]["outR"] = f.sample.out_R;
  doc["line"] = f.sample.line_x100 / 100.0;
  doc["mode"] = f.sample.mode;
  doc["estop"] = f.sample.estop;
  doc["sim"] = f.sample.sim;
  // Alleen in simulatiemodus echo-en (firmware-pariteit #34).
  if (f.sample.sim) doc["sim_v_bat"] = f.sample.sim_v_bat_x100 / 100.0;
  doc["obst"]["F"] = f.sample.obst_front;
  doc["obst"]["R"] = f.sample.obst_rear;
  doc["obst"]["on"] = f.sample.obst_enabled;

  if (measureJson(doc) >= cap) return 0;
  return serializeJson(doc, out, cap);
}

class TelemetryRingBuffer {
 public:
  explicit TelemetryRingBuffer(size_t capacity = TLM_BUFFER_FRAMES,
                               uint32_t window_ms = TLM_BUFFER_WINDOW_MS)
      : capacity_(capacity == 0 ? 1 :
                  (capacity > TLM_BUFFER_FRAMES ? TLM_BUFFER_FRAMES : capacity)),
        window_ms_(window_ms) {}

  uint32_t next_seq() const { return last_seq_ + 1; }

  // Voeg een binair frame toe; kent de seq toe in `frame` en in de ring.
  uint32_t push(TelemetryFrame& frame) {
    while (count_ >= capacity_) pop_front();  // harde capacity, oudste eerst
    size_t tail = (head_ + count_) % TLM_BUFFER_FRAMES;
    frame.seq = ++last_seq_;
    frames_[tail] = frame;
    ++count_;
    evict_time(frame.t_ms);
    return frame.seq;
  }

  // Hooguit max_count frames met seq > since_seq, in volgorde. Er worden GEEN
  // frames gekopieerd: out krijgt alleen pointers naar de vaste ringopslag.
  // De aanroeper mag de pointers gebruiken tot de volgende push (de firmware
  // pusht en pompt op dezelfde Core-1-loop).
  size_t since(uint32_t since_seq, const TelemetryFrame** out,
               size_t max_count) const {
    if (!out || max_count == 0) return 0;
    size_t n = 0;
    for (size_t i = 0; i < count_ && n < max_count; ++i) {
      const TelemetryFrame& f = frames_[(head_ + i) % TLM_BUFFER_FRAMES];
      if (f.seq > since_seq) out[n++] = &f;
    }
    return n;
  }

  size_t size() const { return count_; }
  uint32_t last_seq() const { return last_seq_; }
  bool empty() const { return count_ == 0; }

 private:
  void pop_front() {
    if (count_ == 0) return;
    head_ = (head_ + 1) % TLM_BUFFER_FRAMES;
    --count_;
  }

  void evict_time(uint32_t newest_ms) {
    // Tijdvenster t.o.v. het nieuwste frame; (int32_t) handelt millis()-wrap af.
    while (count_ > 0 &&
           (int32_t)(newest_ms - frames_[head_].t_ms) > (int32_t)window_ms_) {
      pop_front();
    }
  }

  size_t capacity_;
  uint32_t window_ms_;
  uint32_t last_seq_ = 0;
  size_t head_ = 0;
  size_t count_ = 0;
  // Vaste opslag in .bss: geen heap/allcatie bij static init of per frame.
  TelemetryFrame frames_[TLM_BUFFER_FRAMES];
};

// Harde compile-time budgetten (issue #54). Deze gelden op ELKE target, dus
// ook op de ESP32; een native test herhaalt ze zodat een regressie opvalt.
static_assert(sizeof(TelemetryFrame) <= TLM_FRAME_BINARY_MAX_BYTES,
              "telemetrie-ringframe past niet in het binaire budget");
static_assert(TLM_BUFFER_FRAMES * sizeof(TelemetryFrame) <= TLM_RING_BUDGET_BYTES,
              "telemetrie-ring past niet in het DRAM-budget");

// ==================== REPLAY-STEP (#52 punt 5 / #56) ========================
// Pure, hardware-vrije kern van de firmware-replay-pump. De aanroeper levert
// een `send`-functie die vertelt of het frame écht in de WS-wachtrij van DEZE
// client staat. De cursor schuift alleen na een succes of een bewuste skip; bij
// een tijdelijke fout (queue vol) stopt de stap en hervat de volgende aanroep
// bij hetzelfde frame (geen dup).
//
// - maximaal `chunk_size` frames per aanroep (hard begrensd op TLM_REPLAY_CHUNK)
// - `done` pas als de ring niets meer na de cursor heeft. Bij een exact volle
//   chunk is `done` dus nog false: de volgende stap bevestigt het einde met een
//   lege `since()` (geen duplicaten, alleen één extra pump-iteratie).
// - `evicted` + missing_from/missing_to als de gevraagde seq al uit de ring is
// - een serialisatiefout is een `Skip`: cursor opschuiven, nooit eindeloos
//   opnieuw proberen (issue #56 A8).
struct ReplayStep {
  uint32_t cursor = 0;       // laatste succesvol verzonden/overgeslagen seq
  size_t sent = 0;           // aantal frames in DEZE stap verzonden
  size_t skipped = 0;        // aantal frames in DEZE stap overgeslagen
  bool done = false;         // ring heeft niets meer na cursor (lege since)
  bool stopped = false;      // send gaf Retry; cursor staat op het mislukte frame
  bool evicted = false;      // gevraagde seq is al uit de ring verdwenen
  uint32_t missing_from = 0;
  uint32_t missing_to = 0;
};

// Uitkomst van één replay-send-poging:
// - Sent : frame staat in de WS-wachtrij -> cursor ophogen
// - Retry: tijdelijk niet gelukt (queue vol/weg) -> cursor laten staan
// - Skip : frame kan niet geserialiseerd worden -> cursor ophogen zodat de
//          replay niet voor altijd in `replay_pending` blijft hangen (#56 A8)
enum class ReplaySendResult : uint8_t { Sent, Retry, Skip };

// De enige plek die serialisatie-uitkomst + enqueue vertaalt naar cursorbeleid.
// Native getest, zodat de firmware en de test dezelfde regel gebruiken.
inline ReplaySendResult replay_send_result(size_t serialized_len,
                                           bool enqueued) {
  if (serialized_len == 0) return ReplaySendResult::Skip;
  return enqueued ? ReplaySendResult::Sent : ReplaySendResult::Retry;
}

// Generieke rate-limit voor foutlogs (max. 1/min). Zonder begrenzing logt de
// 1 kHz-pump dezelfde regel elke iteratie (issue #56 A8). `now_ms - last_log_ms`
// is unsigned, dus een millis()-wrap na ~49,7 dagen geeft geen logstorm.
#define TLM_SERIALIZE_FAIL_LOG_MS 60000
#define TLM_LOG_RATE_LIMIT_MS 60000
inline bool log_rate_limit_should_log(uint32_t now_ms, uint32_t last_log_ms,
                                      uint32_t interval_ms) {
  if (last_log_ms == 0) return true;   // 0 = nog nooit gelogd: eerste keer loggen
  return (uint32_t)(now_ms - last_log_ms) >= interval_ms;
}

inline bool serialize_fail_should_log(uint32_t now_ms, uint32_t last_log_ms) {
  return log_rate_limit_should_log(now_ms, last_log_ms,
                                   TLM_SERIALIZE_FAIL_LOG_MS);
}

// ==================== WS-CLIENTLIMIET (#56) ================================
// De AsyncWebSocket-library begrenst het AANTAL clients niet: `_newClient()`
// voegt altijd een client toe (AsyncWebSocket.cpp). `DEFAULT_MAX_WS_CLIENTS`
// (ESP32: 8) is alleen de default voor `cleanupClients()`. Zonder eigen grens
// kan een 9e client verbinden, terwijl de replay-pump maar 8 pending clients
// aankan -> die client wordt stil niet bediend. Daarom weigeren we boven de
// limiet in WS_EVT_CONNECT.
//
// `current_count` is `ws.count()` TIJDENS WS_EVT_CONNECT; de library zet de
// nieuwe client al op WS_CONNECTED vóór de callback, dus de 9e client ziet
// count == 9. Native getest op exact deze grens (8 toegestaan, 9 geweigerd).
#define WS_CLIENT_LIMIT 8
inline bool should_accept_client(size_t current_count) {
  return current_count <= (size_t)WS_CLIENT_LIMIT;
}

inline bool ws_reject_should_log(uint32_t now_ms, uint32_t last_log_ms) {
  return log_rate_limit_should_log(now_ms, last_log_ms, TLM_LOG_RATE_LIMIT_MS);
}

// Status van een AsyncWebSocketClient, als pure waarden. control_logic.h mag
// de hardware-API niet includen; comms.cpp controleert met static_assert dat
// deze waarden exact gelijk zijn aan de `AwsClientStatus`-enum van de library
// (WS_DISCONNECTED=0, WS_CONNECTED=1, WS_DISCONNECTING=2).
enum class WsClientStatus : uint8_t {
  Disconnected = 0,
  Connected = 1,
  Disconnecting = 2,
};

// Beslist of een WS_EVT_DATA-pad verwerkt mag worden. Dit is een
// VEILIGHEIDSGUARD, geen optimalisatie: `client->close()` zet de status op
// WS_DISCONNECTING, maar de library roept `_handleEvent(..., WS_EVT_DATA, ...)`
// daarna ZONDER statuscheck nog aan zolang de TCP-verbinding open blijft. Zonder
// deze guard kan een geweigerde 9e client alsnog `T`/`S` zetten en rijden (#56).
// Alleen een daadwerkelijk verbonden client met data mag door; een lege DATA-
// callback verwerken we net als voorheen niet.
inline bool ws_data_should_process(WsClientStatus status, size_t len) {
  return len > 0 && status == WsClientStatus::Connected;
}

// Verzamel clients met een lopende replay in een VASTE buffer. De pump draait
// in de 1 kHz-loop; een std::vector voor deze ids is daar onnodige heap. LET
// OP: dit zegt NIETS over de WS-send; de library alloceert per `text()` nog
// steeds een shared buffer (#58). Geeft hooguit `cap` ids terug, in
// registry-volgorde. `overflow` wordt true zodra een pending client niet in de
// buffer past, zodat de aanroeper dat expliciet kan loggen i.p.v. stil over te
// slaan.
template <typename ClientRange>
inline size_t collect_pending_ids(const ClientRange& clients, uint32_t* out,
                                  size_t cap, bool* overflow) {
  if (overflow) *overflow = false;
  if (!out || cap == 0) return 0;
  size_t n = 0;
  for (const auto& client : clients) {
    if (!client.replay_pending) continue;
    if (n == cap) {
      if (overflow) *overflow = true;
      break;
    }
    out[n++] = client.id;
  }
  return n;
}

template <typename ClientRange>
inline size_t collect_pending_ids(const ClientRange& clients, uint32_t* out,
                                  size_t cap) {
  return collect_pending_ids(clients, out, cap, nullptr);
}

// Kern over een AL GEKOPIEERDE chunk frames. De replay-pump kopieert de frames
// onder `tlm_mtx` en roept deze functie daarna buiten de lock aan, zodat de
// JSON-serialisatie de Core-1-producent niet blokkeert (issue #52 A5).
template <typename SendFn>
inline ReplayStep replay_step_frames_result(const TelemetryFrame* frames,
                                            size_t n, uint32_t cursor,
                                            uint32_t last_seq,
                                            size_t chunk_size, SendFn send) {
  ReplayStep out;
  out.cursor = cursor;

  if (chunk_size == 0) {
    out.done = true;
    out.cursor = last_seq;
    return out;
  }
  if (chunk_size > TLM_REPLAY_CHUNK) chunk_size = TLM_REPLAY_CHUNK;
  if (n > chunk_size) n = chunk_size;
  if (n == 0) {
    out.done = true;
    out.cursor = last_seq;            // toekomstige since normaliseren
    return out;
  }

  if (cursor != UINT32_MAX && frames[0].seq > cursor + 1) {
    out.evicted = true;
    out.missing_from = cursor + 1;
    out.missing_to = frames[0].seq - 1;
  }

  for (size_t i = 0; i < n; ++i) {
    ReplaySendResult result = send(&frames[i]);
    if (result == ReplaySendResult::Retry) {
      out.stopped = true;             // cursor bewust NIET ophogen
      break;
    }
    out.cursor = frames[i].seq;       // na succes OF bewuste skip
    if (result == ReplaySendResult::Skip) {
      ++out.skipped;
    } else {
      ++out.sent;
    }
  }

  if (!out.stopped && n < chunk_size) {
    out.done = true;
    out.cursor = last_seq;
  }
  return out;
}

// Backwards-compatible bool-variant (bestaande tests/pump): true = Sent,
// false = Retry. Nieuwe code die een serialisatiefout wil overslaan gebruikt
// replay_step_frames_result() hierboven.
template <typename SendFn>
inline ReplayStep replay_step_frames(const TelemetryFrame* frames, size_t n,
                                     uint32_t cursor, uint32_t last_seq,
                                     size_t chunk_size, SendFn send) {
  return replay_step_frames_result(
      frames, n, cursor, last_seq, chunk_size,
      [&send](const TelemetryFrame* frame) {
        return send(frame) ? ReplaySendResult::Sent
                           : ReplaySendResult::Retry;
      });
}

template <typename SendFn>
inline ReplayStep replay_step(const TelemetryRingBuffer& buffer, uint32_t cursor,
                              size_t chunk_size, SendFn send) {
  if (chunk_size == 0) {
    ReplayStep out;
    out.done = true;
    out.cursor = buffer.last_seq();
    return out;
  }
  if (chunk_size > TLM_REPLAY_CHUNK) chunk_size = TLM_REPLAY_CHUNK;

  const TelemetryFrame* ptrs[TLM_REPLAY_CHUNK];
  size_t n = buffer.since(cursor, ptrs, chunk_size);
  // Kopieer de pointers naar een aaneengesloten chunk: de aanroeper (pump)
  // doet hetzelfde onder de lock en serialiseert daarna buiten de lock.
  TelemetryFrame copies[TLM_REPLAY_CHUNK];
  for (size_t i = 0; i < n; ++i) copies[i] = *ptrs[i];
  return replay_step_frames(copies, n, cursor, buffer.last_seq(), chunk_size, send);
}

// ==================== REPLAY-STALL-BELEID (#59) ============================
// Een client waarvan de WS-wachtrij nooit leegloopt, gaf voorheen elke
// pump-iteratie (1 kHz) opnieuw Retry: de replay kwam nooit klaar en de client
// bleef voor altijd `replay_pending`. Na een reeks opeenvolgende Retry's ZONDER
// vooruitgang geven we de replay expliciet op (skip) i.p.v. oneindig opnieuw te
// proberen. Live telemetrie hervat pas als de wachtrij weer ruimte heeft.
//
// De limiet is een AANTAL pump-passes (geen tijd): de pump draait op ~1 kHz
// (vTaskDelay(1) in de Core-1-loop), dus 2000 passes is MINIMAAL ~2 s. Onder
// belasting duurt een pass langer en kan het venster groter zijn; de teller is
// deterministisch en native testbaar, tijdgebaseerd zou een nep-klok vereisen.
// Bewuste afweging: ~2 s zonder één geaccepteerd frame kan ook een WiFi-roam of
// telefoon-doze zijn. We hebben dit als MINIMUM gedocumenteerd i.p.v. de limiet
// te verhogen; een langere limiet vertraagt het opgeven van een echt
// vastgelopen client. Zie docs/pinout_reference.md.
#define TLM_REPLAY_RETRY_LIMIT 2000

struct ReplayStallState {
  uint32_t consecutive_retries = 0;   // Retry-passes zonder vooruitgang
  bool abandoned = false;             // replay expliciet opgegeven (#59)
};

inline bool replay_retry_limit_reached(uint32_t consecutive_retries) {
  return consecutive_retries >= TLM_REPLAY_RETRY_LIMIT;
}

// Eén pump-pass verwerken:
//   stopped    = de send gaf Retry (geen frame in de wachtrij)
//   progressed = minstens één frame verzonden/overgeslagen OF replay is klaar
// Geeft true terug als DEZE pass de limiet overschrijdt (precies één keer).
// Echte vooruitgang reset de teller, ook als de pass daarna alsnog Retry gaf:
// een client die per pass frames blijft wegwerken is niet vastgelopen.
// `abandoned` blijft staan tot de client opnieuw `since` stuurt of opnieuw
// verbindt (replay_stall_reset()).
inline bool replay_stall_update(ReplayStallState& state, bool stopped,
                                bool progressed) {
  if (state.abandoned) return false;
  if (!stopped || progressed) {
    state.consecutive_retries = 0;
    return false;
  }
  ++state.consecutive_retries;
  if (!replay_retry_limit_reached(state.consecutive_retries)) return false;
  state.abandoned = true;
  state.consecutive_retries = 0;
  return true;
}

// Nieuwe kans na een reconnect, een nieuwe `since`, of een geslaagde live-send
// (de wachtrij leeft dan weer).
inline void replay_stall_reset(ReplayStallState& state) {
  state.consecutive_retries = 0;
  state.abandoned = false;
}

// Waarom de stall-status opnieuw mag beginnen. De events komen uit de drie
// plekken in comms.cpp die voorheen los `replay_stall_reset()` aanriepen:
// (re)connect, een `since`-bericht en een geslaagde live-send. Door dit hier
// puur te maken, is het resetbeleid native getest i.p.v. alleen door review.
enum class ReplayStallResetEvent : uint8_t {
  None = 0,    // geen nieuwe kans (moet de stall-status laten staan)
  Connect,     // (re)connect: verse cursor-snapshot, wacht op since
  Since,       // expliciete replay-aanvraag
  Progress,    // live-send gelukt: de wachtrij leeft weer
};

inline bool replay_stall_should_reset(ReplayStallResetEvent event) {
  return event == ReplayStallResetEvent::Connect ||
         event == ReplayStallResetEvent::Since ||
         event == ReplayStallResetEvent::Progress;
}

inline void replay_stall_apply_reset(ReplayStallState& state,
                                     ReplayStallResetEvent event) {
  if (replay_stall_should_reset(event)) replay_stall_reset(state);
}

// Pure state-overgang bij (re)connect. Geeft de cursor-snapshot terug die als
// hello.seq dient: een frame dat tussen connect en hello binnenkomt, mag die
// snapshot niet verhogen (#52 punt 3). Er volgt GEEN automatische replay; de
// client moet eerst `since` sturen. Reset de stall-status (#59).
inline uint32_t replay_note_connect(uint32_t& cursor, bool& awaiting_since,
                                    bool& replay_pending,
                                    ReplayStallState& stall,
                                    uint32_t last_seq) {
  cursor = last_seq;
  awaiting_since = true;
  replay_pending = false;
  replay_stall_apply_reset(stall, ReplayStallResetEvent::Connect);
  return cursor;
}

// Pure state-overgang bij een `since`-controlebericht. Een ongeldige since
// start live vanaf nu zonder historie; een geldige since geeft een eerder
// afgebroken replay (#59) weer een volledige Retry-limiet en zet pending aan.
inline void replay_note_since(uint32_t& cursor, bool& awaiting_since,
                              bool& replay_pending, ReplayStallState& stall,
                              bool valid, uint32_t since_seq,
                              uint32_t last_seq) {
  awaiting_since = false;
  replay_stall_apply_reset(stall, ReplayStallResetEvent::Since);
  if (valid) {
    cursor = since_seq;
    replay_pending = true;
  } else {
    cursor = last_seq;
    replay_pending = false;
  }
}

// Heeft deze replay-stap vooruitgang geboekt? De pump en de native test
// gebruiken dezelfde regel, zodat de stall-teller niet kan afwijken.
inline bool replay_step_made_progress(const ReplayStep& step) {
  return step.sent > 0 || step.skipped > 0 ||
         (step.done && !step.stopped);
}

// Uitkomst van één replay-pass op de pure clientstatus.
enum class ReplayPassOutcome : uint8_t {
  Continue = 0,   // replay loopt door
  Ignored,        // state is tijdens de send veranderd (nieuwe since/reconnect)
  Abandoned,      // Retry-limiet bereikt: replay_pending uit (#59)
  Finished,       // replay klaar: replay_pending uit
};

// Pas één replay-pass toe. `expected_cursor` is de cursor die de pump vóór de
// send onder de lock zag; wijkt die af, dan heeft een nieuwe `since`/reconnect
// de send ingehaald en mag deze pass niets meer aanpassen. Dit is de enige
// plek die `replay_pending` bij afbreken/afronden uitzet, zodat dat pad
// native getest is i.p.v. alleen in comms.cpp te staan.
inline ReplayPassOutcome replay_apply_pass(uint32_t& cursor,
                                           bool& replay_pending,
                                           ReplayStallState& stall,
                                           const ReplayStep& step,
                                           uint32_t expected_cursor,
                                           uint32_t last_seq) {
  if (!replay_pending || cursor != expected_cursor)
    return ReplayPassOutcome::Ignored;
  cursor = step.cursor;
  if (replay_stall_update(stall, step.stopped,
                          replay_step_made_progress(step))) {
    replay_pending = false;
    return ReplayPassOutcome::Abandoned;
  }
  if (!step.stopped && step.done && last_seq <= step.cursor) {
    replay_pending = false;
    return ReplayPassOutcome::Finished;
  }
  return ReplayPassOutcome::Continue;
}

// ==================== LIVE-SEND-BELEID (#59) ===============================
// `send_telemetry()` beslist per client of live telemetrie mag. Een afgebroken
// (stalled) replay mag NIET opnieuw pending worden door een volle wachtrij,
// anders begint de begrensde Retry-lus opnieuw. Live hervat pas als er weer
// ruimte is. Deze pure functie vervangt de losse `!stalled`-guards in
// comms.cpp en is native getest.
enum class LiveSendPlan : uint8_t {
  Skip = 0,      // niets doen (wacht op since of replay loopt al)
  QueueReplay,   // live kan niet: replay_pending aan (tenzij afgebroken)
  Send,          // client heeft ruimte: live frame enqueuen
};

inline LiveSendPlan telemetry_live_plan(bool awaiting_since, bool replay_pending,
                                        bool stalled, bool client_present,
                                        bool write_available) {
  if (awaiting_since || replay_pending) return LiveSendPlan::Skip;
  if (!client_present || !write_available)
    return stalled ? LiveSendPlan::Skip : LiveSendPlan::QueueReplay;
  return LiveSendPlan::Send;
}

enum class LiveSendResult : uint8_t {
  Skipped = 0,       // afgebroken replay: bewust niets doen
  Queued,            // live frame staat in de wachtrij
  QueuedForReplay,   // enqueue mislukt: via replay inhalen
};

// Verwerk de uitkomst van één live-send. Alleen een echte enqueue-success
// schuift de cursor op en reset de stall-status (de wachtrij leeft weer). Bij
// een mislukte send wordt de replay opnieuw pending, BEHALVE voor een
// afgebroken client (#59).
inline LiveSendResult telemetry_apply_live_result(uint32_t& cursor,
                                                  bool& replay_pending,
                                                  uint32_t& replay_frames,
                                                  ReplayStallState& stall,
                                                  uint32_t seq, bool enqueued) {
  if (enqueued) {
    cursor = seq;
    replay_stall_apply_reset(stall, ReplayStallResetEvent::Progress);
    return LiveSendResult::Queued;
  }
  if (stall.abandoned) return LiveSendResult::Skipped;
  replay_pending = true;
  replay_frames = 0;
  return LiveSendResult::QueuedForReplay;
}

#endif // CONTROL_LOGIC_H
