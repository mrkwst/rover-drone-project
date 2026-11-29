/**
 * ESP32 Rover Firmware - Main Entry Point
 * 
 * Architectuur:
 * - Core 0: Real-time loop (1kHz) - Motor PWM, PID, Encoders, Sensoren, Safety
 * - Core 1: WiFi AP + WebSocket Server - JSON communicatie met Pi
 * 
 * Hardware: Zie pinout.h
 * 
 * Protocol (JSON over WebSocket):
 * Pi -> ESP32 (10-50Hz): {"T":100,"S":0,"M":0}
 * ESP32 -> Pi (50-100Hz): {"t":12345,"dF":45,"dR":120,"bat":11.3,"imu":{"r":1,"p":-2},"enc":{"L":450,"R":448}}
 */

#include <Arduino.h>
#include "pinout.h"
#include "control_logic.h"   // pure, native-testbare regel-logica (issue #24)

// ==================== LIBRARIES ====================
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <MPU6050.h>
#include <PID_v1.h>
#include <Preferences.h>   // NVS - voor IMU-kalibratie (issue #12)
#include <esp_task_wdt.h>  // Task Watchdog Timer

// ==================== FORWARD DECLARATIONS ====================
void apply_pid_output();
void handle_ws_command(const char* json_str);
void ws_on_event(AsyncWebSocket *server, AsyncWebSocketClient *client, 
                 AwsEventType type, void *arg, uint8_t *data, size_t len);

// ==================== GLOBAL OBJECTS ====================
AsyncWebServer server(WS_PORT);
AsyncWebSocket ws("/ws");
MPU6050 mpu(MPU6050_DEFAULT_ADDRESS, &Wire1);  // Use Wire1 (GPIO 16/17)

// ==================== IMU-KALIBRATIE (issue #12) ====================
// De module heeft offsets: de accel-vectorlengte is 0,85 g (plat) vs 1,09 g
// (verticaal) i.p.v. altijd 1,00 g, en de gyro-Z heeft een constante offset
// van ~-8,7 graden/s. Zonder correctie loopt de yaw weg.
//
// Aanpak:
//  - Accel: 6 standen (elke as een keer + en een keer - omlaag). Uit dat paar
//    volgen ZOWEL de offset als de versterking per as:
//        scale = (plus - min) / 2      off = (plus + min) / 2
//    (bij een perfecte sensor: plus=+1, min=-1 -> scale=1, off=0)
//  - Gyro: gemiddelde tijdens stilstand -> offset
//  - Opgeslagen in NVS, dus ze overleven een reboot
Preferences imu_prefs;

float gyro_off[3]    = {0, 0, 0};   // graden/s
float accel_off[3]   = {0, 0, 0};   // g
float accel_scale[3] = {1, 1, 1};   // versterking (1.0 = ideaal)

volatile bool imu_debug = false;    // 'i' op de seriele poort: 1 Hz IMU-print

// Lijnsensor-debug (issue #18): 'l' aan, 'L' uit. Houdt min/max per kanaal bij
// zodat je het bereik op de ECHTE montagehoogte (3-5 mm) kunt bepalen.
volatile bool line_debug = false;
int line_min[4] = {4095, 4095, 4095, 4095};
int line_max[4] = {0, 0, 0, 0};

// ==================== MOTOR CONTROL ====================
struct MotorState {
  int pwm_L = 0;      // -MOTOR_MAX_DUTY..MOTOR_MAX_DUTY (716)
  int pwm_R = 0;
  bool enabled = false;
  uint32_t last_cmd_ms = 0;
} motor;

// Encoder counts (volatile for ISR)
volatile long enc_count_L = 0;
volatile long enc_count_R = 0;

// Speed calculation (pulses per loop interval)
float speed_L = 0.0;  // mm/s
float speed_R = 0.0;

// PID for speed control
// LET OP (gecorrigeerd 2026-11-29): PID_v1 IS dt-bewust, maar schaalt de gains
// zelf met zijn SampleTime (ki = Ki * SampleTimeInSec). De gains zijn dus PER
// SECONDE, niet per sample, en SetSampleTime(<=0) wordt genegeerd.
// Zie de uitleg bij de PID-GAINS en docs/pid_tuning.md.
// Startwaarden, nog niet op echte motoren getuned; wel in simulatie (#23).
double pid_setpoint_L = 0, pid_input_L = 0, pid_output_L = 0;
double pid_setpoint_R = 0, pid_input_R = 0, pid_output_R = 0;

// ==================== PID-GAINS (issue #15) ====================
// HIER AANPASSEN tijdens het tunen.
//
// ⚠️ PID_v1 schaalt deze gains ZELF met zijn SampleTime:
//        ki = Ki * (SampleTime/1000)        kd = Kd / (SampleTime/1000)
// Met SampleTime = PID_SAMPLE_MS (10 ms) betekent dat:
//        Ki = bijdrage aan de uitgave PER SECONDE per mm/s fout
//        Kd = demping per seconde
// Dus NIET "per sample" - die eerdere aanname was fout (zie docs/pid_tuning.md).
//
// Te hoge Ki = de motor schiet naar vol vermogen. Startwaarden: nog niet op
// echte motoren getuned, wel in de simulatiemodus gecontroleerd (issue #23).
#define PID_KP  1.0
#define PID_KI  0.6
#define PID_KD  0.01

PID pid_L(&pid_input_L, &pid_output_L, &pid_setpoint_L, PID_KP, PID_KI, PID_KD, DIRECT);
PID pid_R(&pid_input_R, &pid_output_R, &pid_setpoint_R, PID_KP, PID_KI, PID_KD, DIRECT);

// ==================== SENSORS ====================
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
} sensors;

// ==================== COMMUNICATION ====================
struct Command {
  int throttle = 0;    // -100..100
  int steer = 0;       // -100..100
  int mode = 0;        // 0=manual, 1=auto
  uint32_t timestamp = 0;
} cmd;

// Verbonden clients: ws.count() (issue #20). Geen losse bool meer - bij
// meerdere clients moet één die wegvalt de rover niet stilzetten.
uint32_t last_telemetry_ms = 0;
uint32_t last_ws_heartbeat_ms = 0;

// ==================== SAFETY ====================
bool emergency_stop = false;
uint32_t last_cmd_ms = 0;
const uint32_t CMD_TIMEOUT_MS = 500;  // Noodstop na 500ms geen commando

// Obstakel-vlaggen (issue #17). Gezet door safety_check() op Core 0, gelezen
// door de commando-afhandeling op Core 1 -> daarom volatile.
volatile bool obst_front = false;     // iets binnen US_STOP_CM voor de rover
volatile bool obst_rear  = false;     // idem achter
bool obst_stop_enabled = true;        // 'z' / {"obst":0} om uit te zetten (bank)

// ==================== ENCODER ISRs ====================
// Kwadratuur-decoding (x2): we tellen BEIDE flanken van kanaal A (CHANGE) en
// bepalen de RICHTING uit het niveau van kanaal B. Daardoor is de teller
// MET TEKEN: vooruit = +, achteruit = -.
//
// Zonder dit liep de teller altijd op, kon de PID niet achteruit regelen en
// klopte de gemeten snelheid bij draaien niet -> zie issue #14.
//
// Op elke A-flank geldt (voor de aanname "A==B is achteruit"):
//     A == B  ->  -1   (achteruit)
//     A != B  ->  +1   (vooruit)
//
// ❗ Meet de rover straks de verkeerde kant op: draai dan hier het teken om
//    (of verwissel A/B op het encoderprintje). Verifieer bij #10 door een wiel
//    met de hand vooruit te draaien -> spd moet POSITIEF zijn.
//
// millis()/micros() NIET in ISR gebruiken - alleen de teller bijwerken.
void IRAM_ATTR enc_isr_LA() {
  enc_count_L += (gpio_get_level((gpio_num_t)PIN_ENC_LA) ==
                  gpio_get_level((gpio_num_t)PIN_ENC_LB)) ? -1 : 1;
}
void IRAM_ATTR enc_isr_RA() {
  enc_count_R += (gpio_get_level((gpio_num_t)PIN_ENC_RA) ==
                  gpio_get_level((gpio_num_t)PIN_ENC_RB)) ? -1 : 1;
}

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
  pid_setpoint_L = clamp_obstacle_sp(sp.L, obst_front, obst_rear, obst_stop_enabled);
  pid_setpoint_R = clamp_obstacle_sp(sp.R, obst_front, obst_rear, obst_stop_enabled);

  // De PID rekent op 100 Hz in update_pid_speed() en zet daar de motoren;
  // hier alleen de setpoints aanpassen.
}

// ==================== TEST-MODI VOOR HET TUNEN (issue #15) ====================
// Twee manieren om de PID te bekijken zonder handmatig te sturen:
//
//   {"ramp":1}          -> setpoint loopt lineair op van 0 naar RAMP-doel
//   {"step":200}        -> setpoint springt direct naar 200 mm/s (beide wielen)
//   {"ramp":1,"step":150} -> ramp tot 150 mm/s
//
// De ground station herhaalt het commando (~10 Hz) zodat de veiligheids-timeout
// niet afgaat. Een nieuwe "ramp" start NIET opnieuw zolang er al een loopt.
bool     test_ramp_active   = false;
uint32_t test_ramp_start_ms = 0;
float    test_ramp_target   = 0.0f;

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
  pid_setpoint_L = sp;
  pid_setpoint_R = sp;
  last_cmd_ms = millis();   // de ramp houdt zichzelf in leven

  // Voortgang op de seriele poort (2 Hz) - zodat je het ook op de werkbank ziet
  static uint32_t last_print = 0;
  if (millis() - last_print > 500) {
    last_print = millis();
    Serial.printf("RAMP set=%.0f  links %.0f mm/s (pwm %d)  rechts %.0f mm/s (pwm %d)\n",
                  sp, speed_L, motor.pwm_L, speed_R, motor.pwm_R);
  }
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
  // Ruwe PID-uitgave (al begrensd op +/-MOTOR_MAX_DUTY via SetOutputLimits).
  int out_L = (int)pid_output_L;
  int out_R = (int)pid_output_R;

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

// ==================== ULTRASONIC (non-blocking) ====================
// De HC-SR04 werd met pulseIn gelezen. Dat blokkeerde Core 0 tot 2 x 30 ms per
// 10 ms-cyclus: de 1 kHz-loop stond stil en dat verhongerde eerder de WiFi-taak.
// Nu triggeren we en meten we de echo-puls met een interrupt op BEIDE flanken.
// De loop blijft dus gewoon doorlopen.
//
// De twee sensoren wisselen elkaar af (US_INTERVAL_MS) zodat ze elkaar niet
// horen. Elke sensor komt daardoor om de 80 ms aan de beurt.

volatile uint32_t us_rise_us[2];
volatile uint32_t us_width_us[2];
volatile bool     us_ready[2];

bool     us_measuring[2];
uint32_t us_started_us[2];
int      us_buf[2][3] = {{-1, -1, -1}, {-1, -1, -1}};
int      us_dist[2]   = {-1, -1};

const uint8_t US_TRIG[2] = {PIN_US_FRONT_TRIG, PIN_US_REAR_TRIG};
const uint8_t US_ECHO[2] = {PIN_US_FRONT_ECHO, PIN_US_REAR_ECHO};

void IRAM_ATTR us_isr(uint8_t i) {
  if (gpio_get_level((gpio_num_t)US_ECHO[i])) {
    us_rise_us[i] = micros();          // opgaande flank: begin van de echo
  } else {
    us_width_us[i] = micros() - us_rise_us[i];
    us_ready[i] = true;
  }
}

void IRAM_ATTR us_isr_front() { us_isr(0); }
void IRAM_ATTR us_isr_rear()  { us_isr(1); }

// Mediaan van 3: onderdrukt losse uitschieters van de HC-SR04.
// De sensor meet stabiel maar geeft af en toe een valse echo van 2-3cm of 20cm+.
// Een timeout (-1) telt gewoon mee: 2 van 3 timeouts komen er dus wél door.
int median3(int a, int b, int c) {
  if (a > b) { int t = a; a = b; b = t; }
  if (b > c) { int t = b; b = c; c = t; }
  if (a > b) { int t = a; a = b; b = t; }
  return b;
}

// 10us trig-puls. Enige blokkade die overblijft: 10 microseconden.
void us_start(uint8_t i) {
  us_ready[i] = false;
  digitalWrite(US_TRIG[i], HIGH);
  delayMicroseconds(10);
  digitalWrite(US_TRIG[i], LOW);
  us_started_us[i] = micros();
  us_measuring[i] = true;
}

void us_poll(uint8_t i) {
  if (!us_measuring[i]) return;

  noInterrupts();
  bool ready = us_ready[i];
  uint32_t w = us_width_us[i];
  if (ready) us_ready[i] = false;
  interrupts();

  int cm = -1;
  bool got = false;

  if (ready) {
    us_measuring[i] = false;
    got = true;
    if (w > 0 && w <= US_TIMEOUT_US) {
      cm = constrain((int)(w * 0.0343f / 2.0f), 2, US_MAX_DIST_CM);
    }
  } else if ((uint32_t)(micros() - us_started_us[i]) > US_TIMEOUT_US) {
    us_measuring[i] = false;   // geen echo: timeout
    got = true;
  }

  if (got) {
    us_buf[i][0] = us_buf[i][1];
    us_buf[i][1] = us_buf[i][2];
    us_buf[i][2] = cm;
    us_dist[i] = median3(us_buf[i][0], us_buf[i][1], us_buf[i][2]);
  }
}

// Elke 1 ms aanroepen vanuit de 1 kHz-loop
void us_service() {
  us_poll(0);
  us_poll(1);

  static uint32_t next_ms = 0;
  static uint8_t  turn = 0;
  uint32_t now = millis();
  if (now >= next_ms) {
    next_ms = now + US_INTERVAL_MS;
    if (!us_measuring[turn]) us_start(turn);
    turn ^= 1;
  }
}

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

// ==================== BATTERY ====================
// OP ADC1 (GPIO 33) - werkt normaal met WiFi, geen workaround nodig
float read_battery_voltage() {
  int adc = analogRead(PIN_BAT_VOLTAGE);
  float v_adc = adc * 3.3 / 4095.0;
  return v_adc * BAT_DIVIDER_RATIO;
}

// ==================== IMU-KALIBRATIE: functies ====================
void load_imu_cal() {
  imu_prefs.begin("imu", true);   // readonly
  gyro_off[0]    = imu_prefs.getFloat("gx", 0);
  gyro_off[1]    = imu_prefs.getFloat("gy", 0);
  gyro_off[2]    = imu_prefs.getFloat("gz", 0);
  accel_off[0]   = imu_prefs.getFloat("ax", 0);
  accel_off[1]   = imu_prefs.getFloat("ay", 0);
  accel_off[2]   = imu_prefs.getFloat("az", 0);
  accel_scale[0] = imu_prefs.getFloat("sx", 1);
  accel_scale[1] = imu_prefs.getFloat("sy", 1);
  accel_scale[2] = imu_prefs.getFloat("sz", 1);
  imu_prefs.end();
}

void save_imu_cal() {
  imu_prefs.begin("imu", false);  // read-write
  imu_prefs.putFloat("gx", gyro_off[0]);
  imu_prefs.putFloat("gy", gyro_off[1]);
  imu_prefs.putFloat("gz", gyro_off[2]);
  imu_prefs.putFloat("ax", accel_off[0]);
  imu_prefs.putFloat("ay", accel_off[1]);
  imu_prefs.putFloat("az", accel_off[2]);
  imu_prefs.putFloat("sx", accel_scale[0]);
  imu_prefs.putFloat("sy", accel_scale[1]);
  imu_prefs.putFloat("sz", accel_scale[2]);
  imu_prefs.end();
}

// Korte piepjes op de buzzer (kanaal 15, motor gebruikt 0 en 1)
void imu_beep(int n) {
  ledcAttachChannel(PIN_BUZZER, 2200, 8, 15);
  for (int i = 0; i < n; i++) {
    ledcWriteTone(15, 2200);
    delay(70);
    ledcWriteTone(15, 0);
    delay(90);
  }
}

// Deelresultaat van de kalibratie bewaren, zodat een volgende ronde alleen de
// ontbrekende standen hoeft. mask: bit (i*2) = +as i, bit (i*2+1) = -as i.
void save_cal_partial(int mask, const float *vp, const float *vm) {
  imu_prefs.begin("imu", false);
  imu_prefs.putInt("cmask", mask);
  imu_prefs.putFloat("vp0", vp[0]); imu_prefs.putFloat("vp1", vp[1]); imu_prefs.putFloat("vp2", vp[2]);
  imu_prefs.putFloat("vm0", vm[0]); imu_prefs.putFloat("vm1", vm[1]); imu_prefs.putFloat("vm2", vm[2]);
  imu_prefs.end();
}

void clear_cal_partial() {
  imu_prefs.begin("imu", false);
  imu_prefs.putInt("cmask", 0);
  imu_prefs.end();
}

// Zelf-detecterende kalibratie: de gebruiker laat het bord op elk van zijn 6
// vlakken rusten; het bord herkent de dominante as zelf. Wat al gelukt is wordt
// bewaard, zodat je niet steeds alle 6 opnieuw hoeft te doen.
bool run_imu_calibration() {
  // --- bestaande deelresultaten uit NVS laden ---
  bool  have_p[3] = {false, false, false};
  bool  have_m[3] = {false, false, false};
  float val_p[3]  = {0, 0, 0};
  float val_m[3]  = {0, 0, 0};
  imu_prefs.begin("imu", true);
  int mask = imu_prefs.getInt("cmask", 0);
  val_p[0] = imu_prefs.getFloat("vp0", 0); val_p[1] = imu_prefs.getFloat("vp1", 0); val_p[2] = imu_prefs.getFloat("vp2", 0);
  val_m[0] = imu_prefs.getFloat("vm0", 0); val_m[1] = imu_prefs.getFloat("vm1", 0); val_m[2] = imu_prefs.getFloat("vm2", 0);
  imu_prefs.end();
  for (int i = 0; i < 3; i++) {
    have_p[i] = (mask & (1 << (i * 2))) != 0;
    have_m[i] = (mask & (1 << (i * 2 + 1))) != 0;
  }
  int captured = 0;
  for (int i = 0; i < 3; i++) { if (have_p[i]) captured++; if (have_m[i]) captured++; }

  Serial.println();
  Serial.println("=== IMU-KALIBRATIE (issue #12) ===");
  if (captured > 0) {
    Serial.printf("Al %d/6 standen opgenomen in een vorige ronde - die hoef je NIET opnieuw.\n", captured);
        Serial.print("Nog nodig:");
    for (int i = 0; i < 3; i++) {
      if (!have_p[i]) Serial.printf(" +%c", "XYZ"[i]);
      if (!have_m[i]) Serial.printf(" -%c", "XYZ"[i]);
    }
    Serial.println();
  } else {
    Serial.println("Laat het bord op ELK VAN ZIJN 6 VLAKKEN rusten en hou elke stand ~2 s stil:");
    Serial.println("   1) plat, chip naar boven      2) plat, chip naar beneden (omdraaien)");
    Serial.println("   3) op zijn lange zijkant links   4) op zijn lange zijkant rechts");
    Serial.println("   5) op zijn korte zijkant (naar je toe)  6) op zijn korte zijkant (van je af)");
  }
  Serial.println("Elke stand wordt automatisch herkend - je hoeft niets te drukken.");
  Serial.println();

  double gyro_sum[3] = {0, 0, 0};
  long   gyro_n = 0;
  float avg[3] = {0, 0, 0};   // exponentieel voortschrijdend gemiddelde
  int   steady = 0;           // aantal opeenvolgende "rustige" samples

  uint32_t t0 = millis();
  while (captured < 6 && (millis() - t0) < 300000) {   // ruime limiet, geen haast
    int16_t ax, ay, az, gx, gy, gz;
    mpu.getMotion6(&ax, &ay, &az, &gx, &gy, &gz);
    float a[3] = {ax / 16384.0f, ay / 16384.0f, az / 16384.0f};

    // Stilstand-detectie met EMA: sample moet dicht bij het gemiddelde liggen.
    // (Ruwe vector-vergelijking faalde op sensornruis: d > 0,05 werd te vaak
    //  overschreden, waardoor de teller steeds opnieuw begon.)
    for (int i = 0; i < 3; i++) avg[i] = 0.9f * avg[i] + 0.1f * a[i];
    bool close = fabsf(a[0] - avg[0]) < 0.06f &&
                 fabsf(a[1] - avg[1]) < 0.06f &&
                 fabsf(a[2] - avg[2]) < 0.06f;
    steady = close ? steady + 1 : 0;

    // Dominante as bepalen
    int   k = 0;
    float m = fabsf(a[0]);
    for (int i = 1; i < 3; i++) {
      if (fabsf(a[i]) > m) { m = fabsf(a[i]); k = i; }
    }
    bool pos = (a[k] > 0);

    if (steady > 20 && m > 0.5f) {   // ~0,4 s stil bij 20 ms per sample
      // Gyro verzamelen zolang het bord stil ligt
      gyro_sum[0] += gx / 131.0; gyro_sum[1] += gy / 131.0; gyro_sum[2] += gz / 131.0;
      gyro_n++;

      if (pos && !have_p[k]) {
        have_p[k] = true; val_p[k] = a[k]; captured++;
        mask |= (1 << (k * 2));
        save_cal_partial(mask, val_p, val_m);
        Serial.printf("  opgenomen: +%c  (%+.2f g)  [%d/6]\n", "XYZ"[k], a[k], captured);
        imu_beep(1);
        steady = 0;   // pas weer tellen na een nieuwe rustperiode
      } else if (!pos && !have_m[k]) {
        have_m[k] = true; val_m[k] = a[k]; captured++;
        mask |= (1 << (k * 2 + 1));
        save_cal_partial(mask, val_p, val_m);
        Serial.printf("  opgenomen: -%c  (%+.2f g)  [%d/6]\n", "XYZ"[k], a[k], captured);
        imu_beep(1);
        steady = 0;
      }
    }

    // Elke 15 s laten zien wat er nog ontbreekt (geen tijdsdruk)
    static uint32_t last_msg = 0;
    if (millis() - last_msg > 15000) {
      last_msg = millis();
      Serial.printf("  ... nog nodig (%d/6):", captured);
      for (int i = 0; i < 3; i++) {
        if (!have_p[i]) Serial.printf(" +%c", "XYZ"[i]);
        if (!have_m[i]) Serial.printf(" -%c", "XYZ"[i]);
      }
      Serial.printf("   [%lus]\n", (millis() - t0) / 1000);
    }

    delay(20);   // 50 Hz bemonstering
  }

  // Bepaal of we kunnen afronden. Volledig (6/6) is ideaal. Is er precies EEN
  // richting van EEN as niet opgenomen (maar de tegenrichting wel), dan vullen
  // we die aan met een aanname: de schaal is het gemiddelde van de twee andere
  // assen (bij deze module allebei ~1,00). Dat is verantwoord en beter dan
  // eindeloos op één stand te blijven hangen.
  bool assumed = false;
  int  miss_axis = -1;

  if (captured < 6) {
    int miss_cnt = 0;
    for (int i = 0; i < 3; i++) {
      bool p = have_p[i], m = have_m[i];
      if (p != m) { miss_axis = i; miss_cnt++; }        // precies één richting mist
      else if (!p && !m) { miss_cnt += 2; }             // hele as mist
    }

    if (miss_cnt != 1) {
      Serial.printf("\nNOG NIET COMPLEET - %d/6 standen opgenomen.\n", captured);
      for (int i = 0; i < 3; i++) {
        if (!have_p[i]) Serial.printf("  mist: +%c\n", "XYZ"[i]);
        if (!have_m[i]) Serial.printf("  mist: -%c\n", "XYZ"[i]);
      }
      Serial.println("Deze standen zijn BEWAARD. Stuur opnieuw 'C' en doe alleen wat er nog mist.");
      imu_beep(3);
      return false;   // deelresultaat blijft in NVS staan
    }
    assumed = true;
  }

  // Offset + versterking per as (alle assen waar beide richtingen bekend zijn)
  bool sane = true;
  float scale_sum = 0; int scale_n = 0;
  for (int i = 0; i < 3; i++) {
    if (have_p[i] && have_m[i]) {
      accel_scale[i] = (val_p[i] - val_m[i]) / 2.0f;
      accel_off[i]   = (val_p[i] + val_m[i]) / 2.0f;
      scale_sum += accel_scale[i]; scale_n++;
    }
  }
  if (assumed) {
    float s = (scale_n > 0) ? (scale_sum / scale_n) : 1.0f;
    accel_scale[miss_axis] = s;
    accel_off[miss_axis]   = have_p[miss_axis] ? (val_p[miss_axis] - s)
                                               : (val_m[miss_axis] + s);
    Serial.printf("\nLET OP: richting %s%c is niet opgenomen.\n",
                  have_p[miss_axis] ? "-" : "+", "XYZ"[miss_axis]);
    Serial.printf("  Schaal %c aangenomen als gemiddelde van de andere assen: %.4f\n",
                  "XYZ"[miss_axis], s);
    Serial.println("  (opnieuw kalibreren MÉT die richting geeft een nauwkeuriger resultaat)");
  }
  for (int i = 0; i < 3; i++) {
    if (fabsf(accel_scale[i]) < 0.5f || fabsf(accel_scale[i]) > 1.5f) sane = false;
  }
  if (gyro_n > 0) {
    for (int i = 0; i < 3; i++) gyro_off[i] = gyro_sum[i] / gyro_n;
  }

  Serial.println();
  Serial.println("--- RESULTAAT ---");
  Serial.printf("accel offset [g]   : %+7.4f %+7.4f %+7.4f\n", accel_off[0], accel_off[1], accel_off[2]);
  Serial.printf("accel schaal       : %7.4f %7.4f %7.4f  (ideaal 1.000)%s\n", accel_scale[0], accel_scale[1], accel_scale[2],
                assumed ? "  <- deels aangenomen" : "");
  Serial.printf("gyro offset [d/s]  : %+7.2f %+7.2f %+7.2f  (ideaal 0.00)\n", gyro_off[0], gyro_off[1], gyro_off[2]);
  Serial.printf("gyro-samples       : %ld\n", gyro_n);

  if (!sane) {
    Serial.println("WAARSCHUWING: een schaal wijkt sterk af (>0,5) - controleer de standen.");
    imu_beep(3);
    return false;
  }

  save_imu_cal();
  if (assumed) {
    // Deelresultaat bewaren: een latere ronde met de ontbrekende richting
    // maakt de kalibratie exact (dan wordt alles opnieuw berekend).
    Serial.println("Opgeslagen in NVS (deels aangenomen). Deelresultaat bewaard voor een latere ronde.");
  } else {
    clear_cal_partial();   // volledig: deelresultaat opruimen
    Serial.println("Opgeslagen in NVS. Het bord herstart nu...");
  }
  imu_beep(2);
  return true;
}

// ==================== MPU6050 ====================
void read_mpu6050() {
  int16_t ax, ay, az, gx, gy, gz;
  mpu.getMotion6(&ax, &ay, &az, &gx, &gy, &gz);
  
  // Converteer naar fysieke eenheden EN pas de kalibratie toe (issue #12).
  // Zonder correctie is de accel-vectorlengte 0,85-1,09 g i.p.v. 1,00 g en
  // loopt de yaw weg door de gyro-offset.
  sensors.accel_x = ((ax / 16384.0f) - accel_off[0]) / accel_scale[0];  // +-2g
  sensors.accel_y = ((ay / 16384.0f) - accel_off[1]) / accel_scale[1];
  sensors.accel_z = ((az / 16384.0f) - accel_off[2]) / accel_scale[2];
  sensors.gyro_x = (gx / 131.0f) - gyro_off[0];     // +-250 deg/s
  sensors.gyro_y = (gy / 131.0f) - gyro_off[1];
  sensors.gyro_z = (gz / 131.0f) - gyro_off[2];
  
  // Eenvoudige complementaire filter voor roll/pitch
  // (voor yaw heb je magnetometer nodig)
  float dt = 0.01;  // 100Hz loop
  float acc_roll = atan2(sensors.accel_y, sensors.accel_z) * 180.0 / PI;
  float acc_pitch = atan2(-sensors.accel_x, sqrt(sensors.accel_y*sensors.accel_y + sensors.accel_z*sensors.accel_z)) * 180.0 / PI;
  
  const float alpha = 0.98;
  sensors.roll = alpha * (sensors.roll + sensors.gyro_x * dt) + (1 - alpha) * acc_roll;
  sensors.pitch = alpha * (sensors.pitch + sensors.gyro_y * dt) + (1 - alpha) * acc_pitch;
  sensors.yaw += sensors.gyro_z * dt;  // met gyro-offset gecorrigeerd -> minder drift
  
  sensors.imu_last_ms = millis();

  // 'i' op de seriele poort -> 1 Hz IMU-waarden (verificatie kalibratie)
  static uint32_t last_dbg = 0;
  if (imu_debug && (millis() - last_dbg) > 1000) {
    last_dbg = millis();
    float len = sqrtf(sensors.accel_x*sensors.accel_x +
                      sensors.accel_y*sensors.accel_y +
                      sensors.accel_z*sensors.accel_z);
    Serial.printf("IMU r=%6.1f p=%6.1f y=%7.1f | acc %+5.2f %+5.2f %+5.2f (len %.2f g)"
                  " | gyro %+6.1f %+6.1f %+6.1f d/s\n",
                  sensors.roll, sensors.pitch, sensors.yaw,
                  sensors.accel_x, sensors.accel_y, sensors.accel_z, len,
                  sensors.gyro_x, sensors.gyro_y, sensors.gyro_z);
  }
}

// ==================== SIMULATIEMODUS (issue #23) ====================
// Doet de encoderpulsen na alsof de motoren draaien. Daarmee zijn de PID-lus,
// de telemetrie en het dashboard END-TO-END te testen zonder motoren.
//
// ⚠️ Alleen voor de werkbank. Staat NIET in NVS: een reboot zet hem uit.
// In de telemetrie verschijnt "sim":true zodat je het nooit vergeet.
bool sim_enabled = false;

float sim_v_L = 0, sim_v_R = 0;      // gesimuleerde snelheid (mm/s)
long  sim_delta_L = 0, sim_delta_R = 0;

#define SIM_MAX_MM_S  500.0f         // snelheid bij volle duty (~70% van 8,4 V)
#define SIM_TAU_L     0.40f          // tijdconstante links (s)
#define SIM_TAU_R     0.55f          // rechts trager - zoals echte motoren verschillen

// Model: de snelheid volgt de PID-uitgave met een eerste-orde respons (traagheid).
// We nemen pid_output en NIET motor.pwm: op de bank is er geen accu, dus de
// accu-noodstop zet de motoren uit - maar de regelaar hoort wel te rekenen.
void update_sim_motor(float dt) {
  float tgt_L = ((float)pid_output_L / MOTOR_MAX_DUTY) * SIM_MAX_MM_S;
  float tgt_R = ((float)pid_output_R / MOTOR_MAX_DUTY) * SIM_MAX_MM_S;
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

  long delta_L, delta_R;
  if (sim_enabled) {
    // Gesimuleerde encoder (issue #23): geen hardware nodig
    update_sim_motor(dt);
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

  pid_L.Compute();
  pid_R.Compute();

  // PID output direct toepassen op motoren (alleen in auto mode)
  if (cmd.mode == 1) {
    apply_pid_output();
  }

  // Simulatiemodus: 2 Hz statusregel zodat je op de bank kunt meekijken (#23).
  // Let op: motor.pwm is op de bank 0 (accu-noodstop); daarom printen we de
  // PID-uitgave, dat is wat de regelaar wil doen.
  if (sim_enabled) {
    static uint32_t last_sim = 0;
    if (millis() - last_sim > 500) {
      last_sim = millis();
      Serial.printf("SIM set=%4.0f/%4.0f  meet=%4.0f/%4.0f  uit=%4.0f/%4.0f\n",
                    pid_setpoint_L, pid_setpoint_R, speed_L, speed_R,
                    pid_output_L, pid_output_R);
    }
  }
}

// ==================== SAFETY CHECKS ====================
void safety_check() {
  // 1. Commando timeout (alleen in auto mode of als motors enabled)
  if (motor.enabled && (millis() - last_cmd_ms > CMD_TIMEOUT_MS)) {
    Serial.println("SAFETY: Command timeout - EMERGENCY STOP");
    motor_enable(false);
    emergency_stop = true;
  }
  
  // 2. Batterij laag
  // Edge-triggered: safety_check loopt op 1 kHz - alleen loggen bij de overgang,
  // anders overspoelt het de seriële poort.
  if (sensors.bat_voltage < BAT_CRITICAL) {
    if (!emergency_stop) {
      Serial.printf("SAFETY: Battery critical %.2fV - EMERGENCY STOP\n", sensors.bat_voltage);
    }
    motor_enable(false);
    emergency_stop = true;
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

// ==================== WEBSOCKET HANDLERS ====================
void ws_on_event(AsyncWebSocket *server, AsyncWebSocketClient *client, 
                 AwsEventType type, void *arg, uint8_t *data, size_t len) {
  switch (type) {
    case WS_EVT_CONNECT:
      Serial.printf("WS Client #%lu connected from %s  (clients: %u)\n",
                    client->id(), client->remoteIP().toString().c_str(),
                    (unsigned)ws.count());
      // Begroeting naar DEZE client. De ground station ziet zo meteen of hij
      // eerst de noodstop moet wissen - we wissen hem bewust NIET automatisch
      // (veiligheid: wegrijden moet een bewuste handeling blijven).
      {
        JsonDocument hello;
        hello["hello"] = 1;
        hello["estop"] = emergency_stop;
        hello["sim"]   = sim_enabled;
        hello["up"]    = millis() / 1000;
        String out;
        serializeJson(hello, out);
        client->text(out);
      }
      break;
    case WS_EVT_DISCONNECT:
      Serial.printf("WS Client #%lu disconnected  (clients: %u)\n",
                    client->id(), (unsigned)ws.count());
      // Veiligheid: stop de motoren als de LAATSTE client weg is. Bij meerdere
      // clients mag het weggaan van één niet de hele rover stilzetten (#20).
      if (ws.count() == 0) {
        motor_enable(false);
        emergency_stop = true;
        Serial.println("SAFETY: laatste client weg - motoren uit + noodstop");
      }
      break;
    case WS_EVT_DATA:
      if (len > 0) {
        data[len] = 0;  // Null-terminate
        handle_ws_command((char*)data);
      }
      break;
    default:
      break;
  }
}

void handle_ws_command(const char* json_str) {
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, json_str);
  if (err) {
    Serial.printf("WS JSON parse error: %s\n", err.c_str());
    return;
  }
  
  // Protocol: {"T":throttle,"S":steer,"M":mode,"E":estop_clear}
  // M: 0=manual, 1=auto (PID), 2=clear emergency stop
  cmd.throttle = doc["T"] | 0;
  cmd.steer = doc["S"] | 0;
  cmd.mode = doc["M"] | 0;
  bool estop_clear = doc["E"] | false;
  cmd.timestamp = doc["t"] | millis();
  
  // ---- Hartslag van de client (issue #20) ----
  // Houdt de verbinding levend (bv. door NAT/proxies), maar ververst BEWUST
  // NIET last_cmd_ms: anders zou een client de motoren kunnen laten doorlopen
  // zonder rijcommando's. De veiligheids-timeout van 500 ms blijft dus werken.
  if (doc["hb"].is<int>() || doc["hb"].is<bool>()) {
    return;
  }

  last_cmd_ms = millis();

  // ---- Obstakel-rem aan/uit (issue #17) ----
  // {"obst":0} om hem uit te zetten (nodig op de bank: er staat altijd iets
  // binnen 10 cm, dus vooruit rijden zou anders geblokkeerd worden).
  if (doc["obst"].is<int>() || doc["obst"].is<bool>()) {
    bool on = doc["obst"].is<bool>() ? doc["obst"].as<bool>() : (doc["obst"].as<int>() != 0);
    if (on != obst_stop_enabled) {
      obst_stop_enabled = on;
      Serial.printf("OBSTAKEL-REM: %s\n", obst_stop_enabled ? "AAN" : "uit");
    }
  }

  // ---- Simulatiemodus (issue #23) ----
  // {"sim":1} / {"sim":0}. Doet de encoders na; geen motoren nodig.
  if (doc["sim"].is<int>() || doc["sim"].is<bool>()) {
    bool on = doc["sim"].is<bool>() ? doc["sim"].as<bool>() : (doc["sim"].as<int>() != 0);
    if (on != sim_enabled) {
      sim_enabled = on;
      sim_v_L = sim_v_R = 0;
      Serial.printf("SIMULATIE: %s\n", sim_enabled ? "AAN (encoders zijn nep!)" : "uit");
    }
  }

  // ---- Test-modi voor het tunen (issue #15) ----
  // {"ramp":1} of {"step":200}. Zie docs/pid_tuning.md.
  // Let op: ArduinoJson converteert 1 NIET automatisch naar bool. Daarom
  // expliciet op type checken - anders werkt {"ramp":1} niet.
  bool want_ramp = doc["ramp"].is<bool>() ? doc["ramp"].as<bool>()
                 : doc["ramp"].is<int>()  ? (doc["ramp"].as<int>() != 0)
                 : false;
  bool has_step  = doc["step"].is<int>();   // containsKey() is deprecated
  int  step_ms   = doc["step"] | 0;

  if (want_ramp || has_step) {
    emergency_stop = false;
    motor_enable(true);
    cmd.mode = 1;                      // PID-modus
    if (want_ramp) {
      // Niet opnieuw starten als er al een ramp loopt (de client herhaalt het
      // commando om de veiligheids-timeout te ontwijken).
      if (!test_ramp_active) {
        start_test_ramp((step_ms > 0) ? (float)step_ms : MAX_SPEED_MM_S);
      }
    } else {
      test_ramp_active = false;
      pid_setpoint_L = constrain((float)step_ms, -MAX_SPEED_MM_S, MAX_SPEED_MM_S);
      pid_setpoint_R = pid_setpoint_L;
      Serial.printf("TEST: stap naar %d mm/s\n", step_ms);
    }
    return;
  }

  if (cmd.mode == 2 || estop_clear) {
    // Clear emergency stop
    emergency_stop = false;
    Serial.println("Emergency stop CLEARED via command");
    // Don't start motors automatically - wait for next drive command
  } else if (cmd.mode == 0) {
    // Manual mode: direct motor control (open-loop)
    test_ramp_active = false;   // een gewoon rijcommando stopt een lopende test
    motor_drive(cmd.throttle, cmd.steer);
  } else if (cmd.mode == 1) {
    // Auto mode: PID speed control
    test_ramp_active = false;
    motor_drive_pid(cmd.throttle, cmd.steer);
  }
  
  // Debug echo
  Serial.printf("CMD: T=%d S=%d M=%d E=%d\n", cmd.throttle, cmd.steer, cmd.mode, estop_clear);
}

// ==================== TELEMETRY ====================
void send_telemetry() {
  if (ws.count() == 0) return;      // niemand verbonden -> niet serialiseren
  
  JsonDocument doc;
  doc["t"] = millis();
  doc["up"] = millis() / 1000;      // uptime in s (#20)
  doc["cl"] = ws.count();           // aantal verbonden clients (#20)
  doc["dF"] = sensors.dist_front;
  doc["dR"] = sensors.dist_rear;
  doc["bat"] = round(sensors.bat_voltage * 10) / 10.0;
  doc["imu"]["r"] = round(sensors.roll * 10) / 10.0;
  doc["imu"]["p"] = round(sensors.pitch * 10) / 10.0;
  doc["imu"]["y"] = round(sensors.yaw * 10) / 10.0;
  doc["enc"]["L"] = enc_count_L;
  doc["enc"]["R"] = enc_count_R;
  doc["spd"]["L"] = round(speed_L);
  doc["spd"]["R"] = round(speed_R);
  // Voor het tunen (#15): setpoint en werkelijke PWM naast de gemeten snelheid
  doc["spd"]["setL"] = round(pid_setpoint_L);
  doc["spd"]["setR"] = round(pid_setpoint_R);
  // pwmL/R = werkelijk toegepaste PWM (op de bank 0 door de accu-noodstop).
  // outL/R = wat de PID WIL doen - dat is het nuttige signaal tijdens het tunen.
  doc["spd"]["pwmL"] = motor.pwm_L;
  doc["spd"]["pwmR"] = motor.pwm_R;
  doc["spd"]["outL"] = round(pid_output_L);
  doc["spd"]["outR"] = round(pid_output_R);
  doc["line"] = round(sensors.line_pos * 100) / 100.0;
  doc["mode"] = cmd.mode;
  doc["estop"] = emergency_stop;
  doc["sim"] = sim_enabled;      // issue #23: nooit vergeten dat dit nep is
  doc["obst"]["F"] = obst_front; // issue #17: obstakel voor/achter
  doc["obst"]["R"] = obst_rear;
  doc["obst"]["on"] = obst_stop_enabled;
  
  String out;
  serializeJson(doc, out);
  ws.textAll(out);
}

// ==================== CORE 0 TASK: REAL-TIME LOOP ====================
void core0_task(void *pvParameters) {
  Serial.println("Core 0: Real-time loop started (1kHz)");
  
  // Task Watchdog voor deze taak.
  // De Arduino-core initialiseert de TWDT al. esp_task_wdt_init() zou dan een
  // fout loggen, dus eerst proberen te herconfigureren en alleen initialiseren
  // als dat niet kan (TWDT nog niet actief).
  esp_task_wdt_config_t wdt_config = {
    .timeout_ms = 3000,
    .idle_core_mask = 0,
    .trigger_panic = true
  };
  if (esp_task_wdt_reconfigure(&wdt_config) == ESP_ERR_INVALID_STATE) {
    esp_task_wdt_init(&wdt_config);
  }
  esp_task_wdt_add(NULL);  // Add current task to watchdog
  
  const TickType_t interval = pdMS_TO_TICKS(1);  // 1ms = 1kHz
  TickType_t last_wake = xTaskGetTickCount();
  
  for (;;) {
    // Feed watchdog every loop
    esp_task_wdt_reset();

    // Ultrasoon: non-blocking state machine (elke 1ms)
    us_service();
    
    // 1. Sensor polling (100Hz)
    static uint32_t sensor_counter = 0;
    if (++sensor_counter >= 10) {  // elke 10ms = 100Hz
      sensor_counter = 0;
      // Mediaan van 3 onderdrukt losse valse echo's (zie median3)
      // Ultrasoon wordt non-blocking bijgehouden door us_service() (1 kHz);
      // hier alleen het laatste gefilterde resultaat overnemen.
      sensors.dist_front = us_dist[0];
      sensors.dist_rear  = us_dist[1];

      read_line_sensors();
      read_mpu6050();
      
      // Battery at 100Hz (ADC1, no workaround needed)
      sensors.bat_voltage = read_battery_voltage();
    }
    
    // 2. Test-ramp bijwerken (issue #15) - zet de setpoints vóór de PID rekent
    update_test_ramp();

    // 3. PID speed control (100Hz - update_pid_speed klokt zichzelf op 10ms)
    update_pid_speed();
    
    // 4. Safety check (1kHz)
    safety_check();
    
    // 5. Emergency stop pin check (1kHz)
    if (digitalRead(PIN_EMERGENCY_STOP) == LOW) {  // Active LOW with pull-up
      if (!emergency_stop) {
        Serial.println("SAFETY: Emergency stop button pressed!");
        motor_enable(false);
        emergency_stop = true;
      }
    }
    
    // 6. Encoder snapshot voor telemetrie
    sensors.enc_L = enc_count_L;
    sensors.enc_R = enc_count_R;
    
    // Precise 1kHz timing
    vTaskDelayUntil(&last_wake, interval);
  }
}

// ==================== CORE 1: MAIN LOOP (WIFI/WS) ====================
void setup() {
  // Serial voor debug
  Serial.begin(115200);
  delay(100);
  Serial.println("\n\n=== ESP32 ROVER STARTING ===");
  
  // ==================== PIN INIT ====================
  // Motor driver
  pinMode(PIN_MOTOR_STBY, OUTPUT);
  pinMode(PIN_MOTOR_AIN1, OUTPUT);
  pinMode(PIN_MOTOR_AIN2, OUTPUT);
  pinMode(PIN_MOTOR_BIN1, OUTPUT);
  pinMode(PIN_MOTOR_BIN2, OUTPUT);
  
  // PWM setup (LEDC new API)
  ledcAttachChannel(PIN_MOTOR_PWMA, MOTOR_PWM_FREQ, MOTOR_PWM_RES, 0);
  ledcAttachChannel(PIN_MOTOR_PWMB, MOTOR_PWM_FREQ, MOTOR_PWM_RES, 1);
  
  motor_enable(false);
  
  // Encoders (interrupts - alleen kanaal A voor snelheid)
  pinMode(PIN_ENC_LA, INPUT_PULLUP);
  pinMode(PIN_ENC_LB, INPUT_PULLUP);  // Kanaal B = RICHTING (verplicht, #14)
  pinMode(PIN_ENC_RA, INPUT_PULLUP);
  pinMode(PIN_ENC_RB, INPUT_PULLUP);  // Kanaal B = RICHTING (verplicht, #14)
  // CHANGE = beide flanken -> 2x resolutie (ENCODER_EDGES = 2)
  attachInterrupt(PIN_ENC_LA, enc_isr_LA, CHANGE);
  attachInterrupt(PIN_ENC_RA, enc_isr_RA, CHANGE);
  // Kanaal B interrupts niet aangesloten voor snelheid (voorkomt double-count)
  
  // Ultrasonic
  pinMode(PIN_US_FRONT_TRIG, OUTPUT);
  pinMode(PIN_US_FRONT_ECHO, INPUT);
  pinMode(PIN_US_REAR_TRIG, OUTPUT);
  pinMode(PIN_US_REAR_ECHO, INPUT);
  digitalWrite(PIN_US_FRONT_TRIG, LOW);
  digitalWrite(PIN_US_REAR_TRIG, LOW);
  // Non-blocking: meet de echo-puls op beide flanken i.p.v. met pulseIn
  attachInterrupt(digitalPinToInterrupt(PIN_US_FRONT_ECHO), us_isr_front, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_US_REAR_ECHO),  us_isr_rear,  CHANGE);
  
  // Line sensors (ADC)
  analogReadResolution(12);  // 0-4095
  analogSetAttenuation(LINE_ADC_ATTEN);
  pinMode(PIN_LINE_L2, INPUT);
  pinMode(PIN_LINE_L1, INPUT);
  pinMode(PIN_LINE_R1, INPUT);
  pinMode(PIN_LINE_R2, INPUT);
  
  // Battery ADC (ADC1 - GPIO33)
  pinMode(PIN_BAT_VOLTAGE, INPUT);
  analogSetAttenuation(ADC_11db);
  
  // Buzzer
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  
  // Emergency stop (active LOW with pull-up)
  // Noodstop op GPIO0 (BOOT-knop). NIET op GPIO3/RX0 - dat sloopt de UART-RX.
  pinMode(PIN_EMERGENCY_STOP, INPUT_PULLUP);
  
  // I2C voor MPU6050 (op alternatieve pinnen - Wire1)
  Wire1.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  
  // Geen status-LED: GPIO2 is in gebruik als US_REAR_TRIG (zie pinout.h)
  
  // ==================== MPU6050 INIT ====================
  mpu.initialize();
  if (!mpu.testConnection()) {
    Serial.println("MPU6050 connection FAILED!");
  } else {
    Serial.println("MPU6050 connected OK");
    mpu.setFullScaleAccelRange(MPU6050_ACCEL_FS_2);
    mpu.setFullScaleGyroRange(MPU6050_GYRO_FS_250);
    mpu.setDLPFMode(MPU6050_DLPF_BW_20);  // 20Hz low-pass

    // Kalibratie uit NVS laden en tonen
    load_imu_cal();
    Serial.printf("IMU-cal: gyro(%+.2f %+.2f %+.2f) d/s  accel(%+.3f %+.3f %+.3f) g  scale(%.3f %.3f %.3f)\n",
                  gyro_off[0], gyro_off[1], gyro_off[2],
                  accel_off[0], accel_off[1], accel_off[2],
                  accel_scale[0], accel_scale[1], accel_scale[2]);

    // Nieuwe kalibratie starten: stuur binnen 3 s een 'C' over de seriele poort.
    // (Kan niet tijdens normaal bedrijf - de Core-0-lus leest de I2C dan ook.)
    Serial.println("Stuur 'C' binnen 3 s om te kalibreren, of wacht...");
    uint32_t t_wait = millis();
    bool do_cal = false;
    while ((millis() - t_wait) < 3000) {
      int c = Serial.available() ? Serial.read() : -1;
      if (c == 'C' || c == 'c') { do_cal = true; break; }
      if (c == 'R' || c == 'r') {          // 'R' = deelresultaat wissen, opnieuw beginnen
        clear_cal_partial();
        Serial.println("Deelresultaten gewist - begin bij stand 1.");
        do_cal = true; break;
      }
      delay(10);
    }
    if (do_cal) {
      bool ok = run_imu_calibration();
      if (ok) {
        delay(500);
        ESP.restart();   // herstart zodat de nieuwe waarden uit NVS worden geladen
      } else {
        Serial.println("Deelresultaat BEWAARD. Bij de volgende ronde hoef je alleen te doen wat nog mist.");
      }
    }

    Serial.println("Door naar normale werking.");
  }
  
  // PID setup
  //
  // ⚠️ BELANGRIJK (ontdekt via de simulatie, 2026-11-29):
  // PID_v1 heeft een eigen SampleTime met default 100 ms, en
  // SetSampleTime() NEGEERT alles <= 0 ("if (NewSampleTime > 0)").
  // Onze eerdere SetSampleTime(0) deed dus niets: de regelaar rekende op
  // 10 Hz i.p.v. 100 Hz, en omdat de constructor de gains schaalt met
  // SampleTime (ki = Ki * SampleTimeInSec) was Ki stiekem 10x te klein.
  //
  // Daarom nu dezelfde cadans als onze aanroepen: PID_SAMPLE_MS (10 ms).
  // Gevolg voor de gains: Ki en Kd zijn PER SECONDE, niet per sample.
  pid_L.SetMode(AUTOMATIC);
  pid_L.SetOutputLimits(-MOTOR_MAX_DUTY, MOTOR_MAX_DUTY);
  pid_L.SetSampleTime(PID_SAMPLE_MS);

  pid_R.SetMode(AUTOMATIC);
  pid_R.SetOutputLimits(-MOTOR_MAX_DUTY, MOTOR_MAX_DUTY);
  pid_R.SetSampleTime(PID_SAMPLE_MS);
  
  // ==================== WIFI AP ====================
  WiFi.mode(WIFI_AP);
  delay(100);
  bool ap_ok = WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASSWORD, WIFI_AP_CHANNEL);
  if (ap_ok) {
    Serial.printf("AP Started: %s (IP: %s, kanaal: %d, MAC: %s)\n",
                  WIFI_AP_SSID,
                  WiFi.softAPIP().toString().c_str(),
                  (int)WiFi.channel(),
                  WiFi.softAPmacAddress().c_str());
  } else {
    Serial.println("!! AP START MISLUKT - softAP() gaf false !!");
  }
  
  // ==================== WEBSOCKET SERVER ====================
  ws.onEvent(ws_on_event);
  server.addHandler(&ws);
  
  // Health check endpoint
  server.on("/health", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "text/plain", "OK");
  });
  
  server.begin();
  Serial.println("HTTP + WS Server started");
  
  // ==================== START CORE 0 TASK ====================
  xTaskCreatePinnedToCore(
    core0_task,      // Task functie
    "Core0_RT",      // Naam
    8192,            // Stack size (bytes)
    NULL,            // Parameters
    5,               // Prioriteit: ONDER die van de WiFi-taak (23). Stond op 24
                     // en verdrong daardoor de WiFi-stack -> AP onzichtbaar.
    NULL,            // Task handle
    TASK_CORE_0      // Core 0
  );
  
  Serial.println("Setup complete. Entering main loop (Core 1).");
}

void loop() {
  // Core 1: WiFi, WebSocket, Telemetrie, OTA

  // Seriele commando's: 'i' = IMU-debug AAN, 'o' = UIT
  // (geen toggle: dan is de uitkomst niet afhankelijk van hoeveel keer ik 'i' stuur)
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'i' || c == 'I') {
      imu_debug = true;
      Serial.println("IMU-debug: AAN");
    } else if (c == 'o' || c == 'O') {
      imu_debug = false;
      Serial.println("IMU-debug: UIT");
    } else if (c == 'p' || c == 'P') {
      // Zelfde pad als het WS-commando {"ramp":1} - handig op de werkbank
      // (WiFi/AP is niet altijd bereikbaar). Zie docs/pid_tuning.md.
      Serial.println("Serieel: PID-ramp test START");
      handle_ws_command("{\"ramp\":1}");
    } else if (c == 's' || c == 'S') {
      Serial.println("Serieel: PID-stap naar 200 mm/s");
      handle_ws_command("{\"step\":200}");
    } else if (c == 'q' || c == 'Q') {
      Serial.println("Serieel: test STOP");
      handle_ws_command("{\"step\":0}");
    } else if (c == 'x') {
      // Idempotent (geen toggle): kleine letter = AAN, hoofdletter = uit.
      // Reden: losse seriele tekens gaan soms verloren, en met een toggle zou
      // een gemiste of dubbele toets de verkeerde toestand geven.
      sim_enabled = true; sim_v_L = sim_v_R = 0;
      Serial.println("SIMULATIE: AAN  <-- encoders zijn NEP, motoren niet aansluiten!");
    } else if (c == 'X') {
      sim_enabled = false;
      Serial.println("SIMULATIE: uit");
    } else if (c == 'w' || c == 'W') {
      Serial.println("Serieel: vooruit (T=60, PID)");
      handle_ws_command("{\"T\":60,\"S\":0,\"M\":1}");
    } else if (c == 'b' || c == 'B') {
      Serial.println("Serieel: achteruit (T=-60, PID)");
      handle_ws_command("{\"T\":-60,\"S\":0,\"M\":1}");
    } else if (c == 'l') {
      line_debug = true;                           // issue #18 (idempotent)
      for (int i = 0; i < 4; i++) { line_min[i] = 4095; line_max[i] = 0; }
      Serial.println("LIJNSENSOR-DEBUG: AAN (min/max op 0 gezet)");
    } else if (c == 'L') {
      line_debug = false;
      Serial.println("LIJNSENSOR-DEBUG: uit");
    } else if (c == 'z') {
      obst_stop_enabled = true;                    // issue #17 (idempotent)
      Serial.println("OBSTAKEL-REM: AAN");
    } else if (c == 'Z') {
      obst_stop_enabled = false;
      Serial.println("OBSTAKEL-REM: uit  (nodig op de bank: er staat altijd iets binnen 10 cm)");
    } else if (c != '\n' && c != '\r') {
      Serial.printf("onbekend: 0x%02X  ('i'/'o'=IMU, 'p'=ramp, 's'=stap, 'q'=stop, "
                    "'w'/'b'=vooruit/achteruit, 'x'/'X'=sim aan/uit, 'z'/'Z'=obstakel-rem)\n",
                    (unsigned)c);
    }
  }

  // Telemetrie sturen (50Hz = elke 20ms)
  if (millis() - last_telemetry_ms >= 20) {
    last_telemetry_ms = millis();
    send_telemetry();
  }
  
  // WebSocket cleanup (periodiek)
  static uint32_t ws_cleanup_ms = 0;
  if (millis() - ws_cleanup_ms > 30000) {
    ws_cleanup_ms = millis();
    ws.cleanupClients();
  }
  
  // (Geen heartbeat-LED meer: GPIO2 is US_REAR_TRIG)
  
  // Yield voor WiFi stack
  vTaskDelay(pdMS_TO_TICKS(1));
}
