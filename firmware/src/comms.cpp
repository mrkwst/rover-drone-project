#include <Arduino.h>
#include "pinout.h"
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include "state.h"
#include "motor.h"
#include "control.h"
#include "comms.h"
#include "control_logic.h"
#include "version.h"
#include <mutex>
#include <memory>
#include <vector>

// ==================== TELEMETRIE-RATE + RINGBUFFER (issue #30) ====================
// Telemetrie-schema-versie `"v":1`, instelbare rate `{"tlm":N}` (Hz, default
// 50) en een vaste ringbuffer met de laatste ~2 s telemetrie. Elke client
// vraagt replay zelf aan met `{"since":N}`; alleen die client krijgt daarna
// frames met seq > N. De vaste ringopslag alloceert nooit per frame heap.
static float tlm_rate_hz = TELEMETRY_RATE_HZ;     // default 50 Hz
static TelemetryRingBuffer tlm_buffer;            // laatste ~2 s telemetrie
static std::mutex tlm_mtx;                        // Core1-loop <-> WS-event-callback

// Per-client cursor = laatste seq die succesvol in DEZE clients WS-wachtrij is
// gezet. Live verkeer wordt gehouden tot de client zijn hello.seq of een oudere
// seq met `since` heeft bevestigd. Zo kan live nooit vóór replay inhalen.
struct ClientReplayState {
  uint32_t id = 0;
  uint32_t cursor = 0;
  bool awaiting_since = true;
  bool replay_pending = false;
  uint32_t replay_frames = 0;
};
static std::vector<ClientReplayState> replay_clients;

static ClientReplayState* find_replay_client(uint32_t id) {
  for (ClientReplayState& state : replay_clients) {
    if (state.id == id) return &state;
  }
  return nullptr;
}

// Alleen in WS_EVT_CONNECT/DISCONNECT en de Core-1-loop aanroepen; tlm_mtx is
// bij alle toegangen tot replay_clients/tlm_buffer vereist.
// Geeft de cursor-snapshot terug die in DEZELFDE lock is genomen. De hello
// gebruikt die snapshot (issue #52 punt 3): een frame dat tussen connect en
// hello wordt gepusht, mag hello.seq niet verhogen, anders vraagt de client dat
// frame nooit op.
static uint32_t note_client_connected(uint32_t id) {
  std::lock_guard<std::mutex> lock(tlm_mtx);
  ClientReplayState* state = find_replay_client(id);
  if (!state) {
    replay_clients.push_back(ClientReplayState{});
    state = &replay_clients.back();
    state->id = id;
  }
  uint32_t cursor = tlm_buffer.last_seq();  // verse start = 'nu' (hello.seq)
  state->cursor = cursor;
  state->awaiting_since = true;           // GEEN automatische replay/live
  state->replay_pending = false;
  state->replay_frames = 0;
  return cursor;
}

static void note_client_disconnected(uint32_t id) {
  std::lock_guard<std::mutex> lock(tlm_mtx);
  for (auto it = replay_clients.begin(); it != replay_clients.end(); ++it) {
    if (it->id == id) {
      replay_clients.erase(it);           // per-client state opruimen
      return;
    }
  }
}

// Verwerk `since` uitsluitend als controlebericht; geen last_cmd_ms-refresh en
// geen motorcommando. Ongeldige since start live vanaf nu, zonder historie.
static void handle_since_control(uint32_t client_id, bool valid, uint32_t since_seq) {
  if (client_id == 0) return;              // seriële commando's hebben geen WS-client
  std::lock_guard<std::mutex> lock(tlm_mtx);
  ClientReplayState* state = find_replay_client(client_id);
  if (!state) return;
  state->awaiting_since = false;
  state->replay_frames = 0;
  if (valid) {
    state->cursor = since_seq;
    state->replay_pending = true;
  } else {
    state->cursor = tlm_buffer.last_seq();
    state->replay_pending = false;
    Serial.printf("REPLAY: client #%lu stuurde ongeldige since; genegeerd\n",
                  client_id);
  }
}

// Verzendperiode in ms voor de huidige (geklemde) rate; gebruikt door main.cpp.
uint32_t telemetry_period_ms() {
  return tlm_period_ms(tlm_rate_hz);
}

// Zet de telemetrie-rate (Hz); ongeldig/NaN -> ongewijzigd, buiten bereik -> geklemd.
static void set_telemetry_rate_hz(float hz) {
  if (!(hz == hz)) return;                        // NaN -> negeren
  float clamped = tlm_rate_clamp(hz);
  if (clamped != tlm_rate_hz) {
    tlm_rate_hz = clamped;
    Serial.printf("TELEMETRIE-RATE: %.1f Hz\n", (double)tlm_rate_hz);
  }
}

// ==================== WEBSOCKET HANDLERS ====================
void ws_on_event(AsyncWebSocket *server, AsyncWebSocketClient *client, 
                 AwsEventType type, void *arg, uint8_t *data, size_t len) {
  switch (type) {
    case WS_EVT_CONNECT: {
      Serial.printf("WS Client #%lu connected from %s  (clients: %u)\n",
                    client->id(), client->remoteIP().toString().c_str(),
                    (unsigned)ws.count());
      // Begroeting naar DEZE client. De ground station ziet zo meteen of hij
      // eerst de noodstop moet wissen - we wissen hem bewust NIET automatisch
      // (veiligheid: wegrijden moet een bewuste handeling blijven).
      // Queue-vol is geen reden om de verbinding af te breken: text() geeft
      // dan false en de replay-pump probeert hetzelfde frame later opnieuw.
      client->setCloseClientOnQueueFull(false);
      uint32_t hello_seq = note_client_connected(client->id());
      {
        JsonDocument hello;
        hello["hello"] = 1;
        hello["estop"] = emergency_stop;
        hello["sim"]   = sim_enabled;
        hello["up"]    = millis() / 1000;
        hello["fw"]    = FW_VERSION;
        hello["id"]    = NODE_ID;
        hello["seq"]   = hello_seq;   // zelfde snapshot als de replay-cursor (#52)
        String out;
        serializeJson(hello, out);
        client->text(out);
      }
      // Bewust GEEN replay in deze async_tcp-callback. De client stuurt na de
      // hello {"since":N}; de Core-1-replay-pump doet het gechunkte versturen.
      break;
    }
    case WS_EVT_DISCONNECT:
      Serial.printf("WS Client #%lu disconnected  (clients: %u)\n",
                    client->id(), (unsigned)ws.count());
      note_client_disconnected(client->id());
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
        handle_ws_command((char*)data, client->id());
      }
      break;
    default:
      break;
  }
}

void handle_ws_command(const char* json_str, uint32_t client_id) {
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
  
  // ---- Telemetrie-controle (issue #30 / PR #51 B1+B3, #52 punt 2) ----
  // De AANWEZIGHEID van tlm/since wint ALTIJD van het rijpad. `tlm` en `since`
  // worden BEIDE verwerkt (eerst rate, dan replay), dus
  // {"tlm":10,"since":N} levert zowel de nieuwe rate als de replay. Ongeldige
  // waarden worden genegeerd. Alle varianten returnen vóór cmd-reset,
  // last_cmd_ms en motor_enable/motor_drive. Dus {"tlm":10,"T":50} rijdt NIET.
  TelemetryControl control = telemetry_control_message(doc.as<JsonVariantConst>(),
                                                        tlm_rate_hz);
  if (control.handled) {
    if (control.rate_valid) set_telemetry_rate_hz(control.rate_hz);
    if (control.since_present) {
      handle_since_control(client_id, control.since_valid, control.since_seq);
    }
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

// ==================== REPLAY-PUMP (Core 1, NOOIT async_tcp) ====================
void pump_telemetry_replay() {
  std::lock_guard<std::mutex> lock(tlm_mtx);
  for (ClientReplayState& state : replay_clients) {
    if (!state.replay_pending) continue;

    // De pure replay_step (control_logic.h) doet chunking, cursorbeleid en
    // stop-bij-falen; diezelfde functie is native getest (#52 punt 5). De
    // pointers blijven geldig omdat push() op dezezelfde Core-1-loop loopt en
    // de mutex de WS-callbacks buiten houdt.
    //
    // LET OP (#52 punt 7): ws.client()/availableForWrite() traverseren
    // AsyncWebServer's _clients vanuit Core 1, terwijl de AsyncTCP-taak op
    // Core 0 _newClient kan muteren; de library lockt dat niet. Dit is
    // pre-existing gedrag. We cachen hier bewust GEEN client-pointer: die kan
    // na een disconnect dangling raken. Zie docs/pinout_reference.md.
    ReplayStep step = replay_step(
        tlm_buffer, state.cursor, TLM_REPLAY_CHUNK,
        [&state](const TelemetryFrame* frame) {
          AsyncWebSocketClient* client = ws.client(state.id);
          if (!client || !ws.availableForWrite(state.id)) {
            return false;                // volle WS-queue/weg: later verder
          }
          // client->text(...) == true is de ENIGE enqueue-success voor deze
          // client. Geen textAll/PARTIALLY_ENQUEUED/DISCARDED: die
          // aggregaatstatussen kunnen nooit een individuele cursor veilig
          // ophogen.
          return client->text(frame->json, frame->json_len);
        });

    state.cursor = step.cursor;
    state.replay_frames += step.sent;

    if (step.evicted) {
      // De gevraagde seq is al ge-evict: dit is expliciet best effort, geen
      // valse garantie voor dips langer dan het ringbuffer-venster.
      Serial.printf("REPLAY: client #%lu mist seq %lu..%lu door evictie\n",
                    state.id, step.missing_from, step.missing_to);
    }

    if (step.stopped) continue;          // live blijft voor deze client gepauzeerd
    if (step.done) {
      // Alles dat nu in de ring zit is verstuurd (of er was niets meer).
      state.replay_pending = false;
      Serial.printf("REPLAY klaar: client #%lu, %lu frames, heap %u bytes\n",
                    state.id, state.replay_frames,
                    (unsigned)ESP.getFreeHeap());
    }
  }
}

// ==================== TELEMETRY ====================
void send_telemetry() {
  // Frames worden ook zonder verbonden client gegenereerd en in de vaste
  // ringbuffer bewaard; alleen VERSTUREN slaan we over als er niemand luistert.
  JsonDocument doc;
  doc["v"] = TELEMETRY_SCHEMA_VERSION;  // telemetrie-schema-versie ("v":1, #30)
  {
    std::lock_guard<std::mutex> lock(tlm_mtx);
    doc["seq"] = tlm_buffer.next_seq(); // monotone uint32 in ELK frame (#30)
  }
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

  // Geen Arduino String en geen std::string per frame: vaste stackbuffer +
  // vaste ringopslag. measureJson voorkomt een afgekapte telemetrie-payload.
  char out[TLM_FRAME_JSON_BYTES];
  if (measureJson(doc) >= sizeof(out)) {
    Serial.println("TELEMETRIE: JSON past niet in vaste framebuffer");
    return;
  }
  size_t out_len = serializeJson(doc, out, sizeof(out));

  std::lock_guard<std::mutex> lock(tlm_mtx);
  uint32_t seq = tlm_buffer.push(millis(), out, out_len);
  if (seq == 0) return;

  // Eén AsyncWebSocket-buffer per LIVE frame, gedeeld door alle clients die
  // live mogen ontvangen (geen JSON/shared_ptr-kopie per client). Replay is
  // per definitie voor één client en gechunkd; daar kopieert de WS-library één
  // bounded payload naar haar eigen wachtrij.
  AsyncWebSocketSharedBuffer live_buffer;
  for (ClientReplayState& state : replay_clients) {
    // Replay eerst; ook vóór de eerste since geen live die historie kan inhalen.
    if (state.awaiting_since || state.replay_pending) continue;
    AsyncWebSocketClient* client = ws.client(state.id);
    if (!client) {
      state.replay_pending = true;
      continue;
    }
    if (!ws.availableForWrite(state.id)) {
      state.replay_pending = true;       // hervat vanaf oude cursor via ring
      state.replay_frames = 0;
      continue;
    }
    if (!live_buffer) {
      live_buffer = std::make_shared<std::vector<uint8_t>>(out_len);
      memcpy(live_buffer->data(), out, out_len);
    }
    if (client->text(live_buffer)) {
      state.cursor = seq;                // alleen echte enqueue-success
    } else {
      state.replay_pending = true;       // DISCARDED voor deze client: geen succes
      state.replay_frames = 0;
    }
  }
}

