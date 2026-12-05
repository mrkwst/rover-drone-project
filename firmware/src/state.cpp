/**
 * state.cpp - Definities van de gedeelde globals (issue #32)
 * ==========================================================
 * De declaraties staan in state.h. Hier alleen de instanties, in dezelfde
 * volgorde/waarden als voorheen in main.cpp.
 */
#include <Wire.h>
#include <type_traits>
#include "pinout.h"
#include "pid_work.h"
#include "state.h"

// ==================== OBJECTEN ====================
AsyncWebServer server(WS_PORT);
AsyncWebSocket ws("/ws");
MPU6050 mpu(MPU6050_DEFAULT_ADDRESS, &Wire1);  // Use Wire1 (GPIO 16/17)

// ==================== IMU-KALIBRATIE (issue #12) ====================
Preferences imu_prefs;
float gyro_off[3]    = {0, 0, 0};   // graden/s
float accel_off[3]   = {0, 0, 0};   // g
float accel_scale[3] = {1, 1, 1};   // versterking (1.0 = ideaal)
volatile bool imu_debug = false;    // 'i' op de seriele poort: 1 Hz IMU-print

// ==================== LIJNSENSOR-DEBUG (issue #18) ====================
volatile bool line_debug = false;
int line_min[4] = {4095, 4095, 4095, 4095};
int line_max[4] = {0, 0, 0, 0};

// ==================== MOTOR + ENCODERS ====================
MotorState motor;
volatile long enc_count_L = 0;
volatile long enc_count_R = 0;

// ==================== SNELHEID + PID ====================
float speed_L = 0.0;  // mm/s
float speed_R = 0.0;

double pid_setpoint_L = 0, pid_input_L = 0, pid_output_L = 0;
double pid_setpoint_R = 0, pid_input_R = 0, pid_output_R = 0;

// PID-GAINS (issue #15) - HIER AANPASSEN tijdens het tunen.
// ⚠️ PID_v1 schaalt deze gains ZELF met zijn SampleTime:
//        ki = Ki * (SampleTime/1000)        kd = Kd / (SampleTime/1000)
// Met SampleTime = PID_SAMPLE_MS (10 ms) betekent dat:
//        Ki = bijdrage aan de uitgave PER SECONDE per mm/s fout
//        Kd = demping per seconde
// Dus NIET "per sample" - die eerdere aanname was fout (zie docs/pid_tuning.md).
// Te hoge Ki = de motor schiet naar vol vermogen. Startwaarden: nog niet op
// echte motoren getuned, wel in de simulatiemodus gecontroleerd (issue #23).
#define PID_KP  1.0
#define PID_KI  0.6
#define PID_KD  0.01

PID pid_L(&pid_input_L, &pid_output_L, &pid_setpoint_L, PID_KP, PID_KI, PID_KD, DIRECT);
PID pid_R(&pid_input_R, &pid_output_R, &pid_setpoint_R, PID_KP, PID_KI, PID_KD, DIRECT);

// ==================== SENSOREN + COMMANDO ====================
SensorData sensors;

uint32_t last_telemetry_ms = 0;
uint32_t last_ws_heartbeat_ms = 0;
// In setup() gevuld met esp_random(); 0 is een geldige waarde.
uint32_t boot_id = 0;

// ==================== CROSS-CORE COMMANDO-STATE (issue #33) =================
// Eén ControlState achter een portMUX-spinlock. Alle toegangen kopiëren de
// hele struct binnen de kritieke sectie: een lezer ziet nooit een half
// setpoint en een schrijver nooit een verloren update van de andere core.
// De sectie is kort (een memcpy) en bevat geen Serial/logica.
//
// De lock zelf zit in PortMuxLock; LockedState (control_logic.h) maakt de
// combinatie "lock + kopie/mutatie" native testbaar met een nep-lock.
class PortMuxLock {
 public:
  void lock() { portENTER_CRITICAL(&mux_); }
  void unlock() { portEXIT_CRITICAL(&mux_); }

 private:
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
};

// De snapshot is een gewone struct-kopie; dat mag alleen als het type triviaal
// kopieerbaar blijft (geen pointers/virtuals). -Wall vangt dit niet, dus borgen
// we het expliciet (acceptatiecriterium #33).
static_assert(std::is_trivially_copyable<ControlState>::value,
              "ControlState moet trivially copyable zijn: de portMUX-snapshot "
              "is een struct-kopie");

static LockedState<ControlState, PortMuxLock> control_store;

ControlState control_snapshot() { return control_store.snapshot(); }

void control_apply_drive_message(JsonVariantConst root, uint32_t now_ms) {
  control_store.update([&](const ControlState& s) {
    return control_state_apply_drive_message(s, root, now_ms);
  });
}

void control_apply_command_fields(int throttle, int steer, int mode,
                                  uint32_t timestamp) {
  control_store.update([&](const ControlState& s) {
    return control_state_apply_command_fields(s, throttle, steer, mode,
                                              timestamp);
  });
}

void control_touch_last_cmd(uint32_t now_ms) {
  control_store.update([&](const ControlState& s) {
    return control_state_touch_last_cmd(s, now_ms);
  });
}

void control_apply_setpoint(double left, double right) {
  control_store.update([&](const ControlState& s) {
    return control_state_apply_setpoint(s, left, right, MAX_SPEED_MM_S);
  });
}

void control_set_pid_output(double left, double right) {
  control_store.update([&](const ControlState& s) {
    return control_state_set_pid_output(s, left, right);
  });
}

void control_set_emergency_stop(bool on) {
  control_store.update(
      [&](const ControlState& s) { return control_state_set_estop(s, on); });
}

void control_set_mode(int mode) {
  control_store.update([&](const ControlState& s) {
    ControlState next = s;
    next.mode = mode;
    return next;
  });
}

// ==================== VEILIGHEID ====================
// Obstakel-vlaggen (issue #17). Gezet door safety_check() op Core 0, gelezen
// door de commando-afhandeling op Core 1 -> daarom volatile.
volatile bool obst_front = false;
volatile bool obst_rear  = false;
bool obst_stop_enabled = true;   // 'z' / {"obst":0} om uit te zetten (bank)

// ==================== TEST-MODI VOOR HET TUNEN (issue #15) ====================
bool     test_ramp_active   = false;
uint32_t test_ramp_start_ms = 0;
float    test_ramp_target   = 0.0f;

// ==================== SIMULATIEMODUS (issue #23) ====================
// ⚠️ Alleen voor de werkbank. Staat NIET in NVS: een reboot zet hem uit.
bool sim_enabled = false;
float sim_v_L = 0, sim_v_R = 0;      // gesimuleerde snelheid (mm/s)
long  sim_delta_L = 0, sim_delta_R = 0;
float sim_v_bat = BAT_NOMINAL;       // gesimuleerde accuspanning (V, issue #34)
