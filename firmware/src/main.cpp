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
 * Pi -> ESP32 telemetrie-rate: {"tlm":N} (Hz, default 50, #30)
 * Pi -> ESP32 replay na hello: {"since":N} (alleen deze client, #30)
 * ESP32 -> Pi (50Hz, instelbaar): {"v":1,"seq":123,"t":12345,"dF":45,
 *     "dR":120,"bat":11.3,"imu":{"r":1,"p":-2},"enc":{"L":450,"R":448}}
 * Ringbuffer ~2s; replay is best effort en loopt gechunkd op Core 1.
 */

#include <Arduino.h>
#include "pinout.h"
#include "control_logic.h"

// ==================== LIBRARIES ====================
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <Wire.h>
#include <esp_task_wdt.h>  // Task Watchdog Timer

// ==================== EIGEN MODULES (issue #32) ====================
// De functies zijn opgesplitst per verantwoordelijkheid; de gedeelde toestand
// staat in state.h. main.cpp bevat alleen setup() + loop() + core0_task().
#include "state.h"
#include "encoder.h"
#include "motor.h"
#include "sonar.h"
#include "line.h"
#include "battery.h"
#include "imu.h"
#include "control.h"
#include "safety.h"
#include "comms.h"
#include "version.h"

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
  // Rate-limit voor de gedwongen-stop-log: één regel per e-stop-activatie.
  bool estop_stop_logged = false;
  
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
    // Issue #33: de noodstop is gedeeld met Core 1 -> lezen via een snapshot en
    // zetten via dezelfde portMUX als de commando's. Issue #62: dezelfde
    // snapshot wordt hieronder hergebruikt voor de afdwinging.
    ControlState cs = control_snapshot();
    if (digitalRead(PIN_EMERGENCY_STOP) == LOW) {  // Active LOW with pull-up
      if (!cs.emergency_stop) {
        Serial.println("SAFETY: Emergency stop button pressed!");
        control_set_emergency_stop(true);
        cs = control_state_set_estop(cs, true);
      }
    }

    // 6. Encoder snapshot voor telemetrie
    sensors.enc_L = enc_count_L;
    sensors.enc_R = enc_count_R;

    // 7. Noodstop niveau-getriggerd afdwingen (issue #62), als LAATSTE stap van
    // de cyclus: de laatste schrijfactie is dan de disable. Onvoorwaardelijk
    // (niet gegated op motor.enabled) en idempotent. Ontwerpdoel: een te late
    // schrijf van Core 1 is binnen ≈1 ms + loopjitter (één Core-0-cyclus)
    // teruggedraaid; dit is niet op hardware gemeten. Wissen blijft de bestaande
    // bewuste stap (M:2/E). Log één keer per e-stop-activatie, niet elke
    // milliseconde.
    //
    // Bewuste trade-off: `cs` is de snapshot van stap 5 (vóór de digitalRead).
    // Wist Core 1 de e-stop (M:2) ná die snapshot maar vóór deze disable, dan
    // kan Core 0 één cyclus onterecht motor_enable(false) doen. Gevolg: het
    // rijcommando moet opnieuw gestuurd worden; dat is veilig (motor uit).
    if (core0_estop_action(cs) == Core0MotorAction::Disable) {
      if (!estop_stop_logged) {
        Serial.println("SAFETY: Emergency stop active - motor disabled");
        estop_stop_logged = true;
      }
      motor_enable(false);
    } else {
      estop_stop_logged = false;
    }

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
  Serial.printf("Firmware versie: %s\n", FW_VERSION);
  // Issue #54: de ring is een vaste .bss-array, dus er is GEEN heapallocatie
  // (en dus ook geen bad_alloc) meer bij static init. Log de vrije heap vóór
  // WiFi/WS en de werkelijke ringkosten.
  Serial.printf("HEAP boot (voor WiFi/WS): %u bytes vrij; ring %u B in .bss "
                "(geen heap), %u frames x %u B\n",
                (unsigned)ESP.getFreeHeap(),
                (unsigned)sizeof(TelemetryRingBuffer),
                (unsigned)TLM_BUFFER_FRAMES,
                (unsigned)sizeof(TelemetryFrame));
  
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

  // Willekeurige boot-id (issue #52 punt 4): het groundstation herkent een
  // reboot hieraan; up/seq blijven de fallback voor oudere firmware.
  // Pas NA WiFi.softAP(): dan is de hardware-RNG met RF-ruis gevoed. micros()
  // erbij voorkomt dat een deterministische vroege RNG twee boots dezelfde id
  // geeft (review B2).
  boot_id = esp_random() ^ (uint32_t)micros();
  Serial.printf("BOOT-ID: 0x%08lX (esp_random ^ micros, na softAP)\n",
                (unsigned long)boot_id);
  
  // ==================== WEBSOCKET SERVER ====================
  ws.onEvent(ws_on_event);
  server.addHandler(&ws);
  
  // Health check endpoint
  server.on("/health", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "text/plain", "OK");
  });
  
  server.begin();
  Serial.println("HTTP + WS Server started");
  // Issue #52 punt 6: rapporteer de vrije heap NA WiFi/WS-init, zodat de
  // werkelijke kosten van AP+server+ring op hardware meetbaar zijn. De replay
  // logt daarnaast na elke afgeronde replay (comms.cpp).
  Serial.printf("HEAP na WiFi/WS-init: %u bytes vrij; ring %u B in .bss "
                "(%u frames x %u B), frame-JSON tijdelijk %u B; boot-id 0x%08lX\n",
                (unsigned)ESP.getFreeHeap(),
                (unsigned)sizeof(TelemetryRingBuffer),
                (unsigned)TLM_BUFFER_FRAMES,
                (unsigned)sizeof(TelemetryFrame),
                (unsigned)TLM_FRAME_JSON_BYTES,
                (unsigned long)boot_id);
  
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

  // Replay-pump op Core 1 (nooit in de async_tcp-callback): max. 8 frames per
  // client per iteratie, vóór live telemetrie zodat replay niet kan worden
  // ingehaald. De veiligheids-/motorloop op Core 0 blijft onafhankelijk.
  pump_telemetry_replay();

  // Telemetrie sturen; rate instelbaar met {"tlm":N} (Hz, default 50, #30)
  if (millis() - last_telemetry_ms >= telemetry_period_ms()) {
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
