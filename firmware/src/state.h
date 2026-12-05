/**
 * state.h - Gedeelde toestand van de rover (issue #32)
 * ====================================================
 *
 * Alle globals die meerdere modules delen (motoren, sensoren, commando's, PID,
 * veiligheid, test-modi, simulatie) staan hier als `extern`. De definities
 * staan in state.cpp.
 *
 * Doel: de opsplitsing van main.cpp in modules mag het GEDRAG niet veranderen.
 * Daarom gebruiken de modules exact dezelfde data als voorheen - alleen nu via
 * een expliciete, gedeelde header.
 */
#ifndef STATE_H
#define STATE_H

#include <Arduino.h>
#include <PID_v1.h>
#include <Preferences.h>
#include <MPU6050.h>
#include <ESPAsyncWebServer.h>
#include "control_logic.h"   // ControlState + pure overgangen (issue #33)

// ==================== DATA-MODELLEN ====================
struct MotorState {
  int pwm_L = 0;      // -MOTOR_MAX_DUTY..MOTOR_MAX_DUTY (716)
  int pwm_R = 0;
  bool enabled = false;
  uint32_t last_cmd_ms = 0;
};

struct SensorData {
  // Ultrasonic
  int dist_front = -1;    // cm
  int dist_rear = -1;     // cm
  uint32_t us_last_ms = 0;

  // MPU6050
  float roll = 0, pitch = 0, yaw = 0;
  float accel_x = 0, accel_y = 0, accel_z = 0;
  float gyro_x = 0, gyro_y = 0, gyro_z = 0;
  uint32_t imu_last_ms = 0;

  // Line sensors (raw ADC 0-4095)
  int line_raw[4] = {0, 0, 0, 0};
  float line_pos = 0.0;   // -1.0 (links) .. +1.0 (rechts)
  uint32_t line_last_ms = 0;

  // Battery
  float bat_voltage = 0.0;
  uint32_t bat_last_ms = 0;

  // Encoders
  long enc_L = 0, enc_R = 0;
};

// ==================== INSTANTIES ====================
extern MotorState motor;
extern SensorData sensors;

// Webserver + WebSocket + IMU
extern AsyncWebServer server;
extern AsyncWebSocket ws;
extern MPU6050 mpu;

// Encoder-tellers (volatile: ISR)
extern volatile long enc_count_L;
extern volatile long enc_count_R;

// Gemeten snelheid (mm/s)
extern float speed_L;
extern float speed_R;

// PID-toestand
// pid_setpoint_L/R zijn de WERKKOPIE van Core 0: PID_v1 houdt pointers naar
// deze doubles en leest ze in Compute(). Alleen Core 0 schrijft/leest ze
// (update_pid_speed) na een snapshot van de gedeelde state (issue #33).
// Publiceren gebeurt via control_apply_setpoint(); andere cores lezen het
// setpoint uit control_snapshot().
// pid_output_L/R zijn om dezelfde reden Core-0-werkkopieën; na elke PID-stap
// publiceert control_set_pid_output() ze in dezelfde snapshot (telemetrie).
// De work-copy-doubles zelf staan in pid_work.h, dat bewust NIET door
// comms.cpp wordt geïncludeerd: Core 1 kan ze dus niet per ongeluk los lezen.
extern PID pid_L;
extern PID pid_R;

// IMU-kalibratie (issue #12)
extern Preferences imu_prefs;
extern float gyro_off[3];
extern float accel_off[3];
extern float accel_scale[3];
extern volatile bool imu_debug;

// Lijnsensor-debug (issue #18)
extern volatile bool line_debug;
extern int line_min[4];
extern int line_max[4];

// Communicatie-timing
extern uint32_t last_telemetry_ms;
extern uint32_t last_ws_heartbeat_ms;
// Willekeurige boot-id (issue #52 punt 4): groundstation herkent een reboot
// primair hieraan; hello.up/hello.seq blijven de fallback voor oude firmware.
extern uint32_t boot_id;

// ==================== CROSS-CORE COMMANDO-STATE (issue #33) =================
// Enige toegang tot het rijcommando, de setpoints, de PID-uitgave, de noodstop
// en de safety-timeout. state.cpp bewaart één ControlState in een LockedState
// achter een portMUX; elke lezer krijgt een samenhangende kopie en elke
// schrijver een volledige read-modify-write. Nooit meer een losse 8-byte
// double tussen de cores.
ControlState control_snapshot();
void control_apply_drive_message(JsonVariantConst root, uint32_t now_ms);
void control_apply_command_fields(int throttle, int steer, int mode,
                                  uint32_t timestamp);
void control_touch_last_cmd(uint32_t now_ms);
void control_apply_setpoint(double left, double right);
void control_set_pid_output(double left, double right);
void control_set_emergency_stop(bool on);
void control_set_mode(int mode);

// Veiligheid (obstakel-vlaggen zijn 1-byte bools; die zijn wel atomair)
extern volatile bool obst_front;
extern volatile bool obst_rear;
extern bool obst_stop_enabled;

// Test-modi (issue #15)
extern bool test_ramp_active;
extern uint32_t test_ramp_start_ms;
extern float test_ramp_target;

// Simulatiemodus (issue #23)
extern bool sim_enabled;
extern float sim_v_L, sim_v_R;
extern long sim_delta_L, sim_delta_R;
// Gesimuleerde accuspanning (V) voor de spannings-bewuste sim + feed-forward
// (issue #34). Default BAT_NOMINAL; zetbaar met {"sim_v_bat":X}.
extern float sim_v_bat;

#endif // STATE_H
