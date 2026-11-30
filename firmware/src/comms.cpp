#include <Arduino.h>
#include "pinout.h"
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include "state.h"
#include "motor.h"
#include "control.h"
#include "comms.h"
#include "version.h"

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
        hello["fw"]    = FW_VERSION;
        hello["id"]    = NODE_ID;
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

  // Adressering (zwerm-voorbereiding): {"id":N} richt zich tot node N.
  // 0 of weglaten = broadcast, dus het huidige gedrag blijft werken.
  if (doc["id"].is<int>()) {
    int target = doc["id"].as<int>();
    if (target != 0 && target != NODE_ID) return;   // niet voor deze node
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

  // ---- Gesimuleerde accuspanning (issue #34) ----
  // {"sim_v_bat":X}. Spannings-bewuste sim + feed-forward; X in V, > 0.
  // Daarmee kun je een dalende accu nadoen vóór de accu er fysiek is:
  // de feed-forward houdt de gesimuleerde snelheid gelijk.
  if (doc["sim_v_bat"].is<float>() || doc["sim_v_bat"].is<int>()) {
    float v = doc["sim_v_bat"].as<float>();
    if (v > 0.0f) {
      sim_v_bat = v;
      Serial.printf("SIMULATIE: v_bat=%.2f V\n", sim_v_bat);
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
  } else if (cmd.mode == 0 || cmd.mode == 1) {
    test_ramp_active = false;   // een gewoon rijcommando stopt een lopende test
    // Noodstop actief? Dan dit rijcommando NEGEREN - wissen moet bewust (M:2/E).
    // Anders STBY hoog zetten: zonder dat geeft de TB6612FNG geen PWM door en
    // beweegt er niets. Voorheen deden alleen de ramp/step-tests dat (#37).
    if (!emergency_stop) {
      motor_enable(true);
      if (cmd.mode == 0) {
        motor_drive(cmd.throttle, cmd.steer);        // open-loop (manual)
      } else {
        motor_drive_pid(cmd.throttle, cmd.steer);    // PID-setpoints (auto)
      }
    }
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
  doc["fw"] = FW_VERSION;           // firmwareversie (issue #36)
  doc["id"] = NODE_ID;              // node-id (zwerm-voorbereiding)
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
  // issue #34: in simulatiemodus echo-en van de gesimuleerde accuspanning,
  // zodat het effect op feed-forward + motormodel afleesbaar is.
  if (sim_enabled) {
    doc["sim_v_bat"] = round(sim_v_bat * 100.0) / 100.0;
  }
  doc["obst"]["F"] = obst_front; // issue #17: obstakel voor/achter
  doc["obst"]["R"] = obst_rear;
  doc["obst"]["on"] = obst_stop_enabled;
  
  String out;
  serializeJson(doc, out);
  ws.textAll(out);
}

