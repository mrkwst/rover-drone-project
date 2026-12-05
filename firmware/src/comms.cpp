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
#include <cmath>

// Max. 1x/s loggen waarom een testcommando geweigerd is (#67): de client
// herhaalt ramp/step ~10x/s, dus zonder begrenzing overspoelt dat de console.
#define TEST_REFUSED_LOG_RATE_LIMIT_MS 1000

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
  uint32_t replay_skipped = 0;
  uint32_t last_ser_fail_log_ms = 0;   // rate-limit (#56 A8)
  ReplayStallState stall;              // #59: begrensde Retry-lus
  uint32_t last_stall_log_ms = 0;      // rate-limit (#59)
};
static std::vector<ClientReplayState> replay_clients;

// WS-clientbeleid (#56). De library begrenst het aantal clients NIET; wij
// weigeren de 9e in WS_EVT_CONNECT. Logs zijn rate-limited, anders kan een
// client die in een lus verbinding maakt de console overspoelen.
static_assert(DEFAULT_MAX_WS_CLIENTS == WS_CLIENT_LIMIT,
              "WS_CLIENT_LIMIT moet gelijk zijn aan DEFAULT_MAX_WS_CLIENTS");
// De pure guard gebruikt eigen statuswaarden (geen hardware-API in
// control_logic.h); borg dat ze exact op de library-enum aansluiten.
static_assert((int)WsClientStatus::Disconnected == (int)WS_DISCONNECTED,
              "WsClientStatus::Disconnected moet WS_DISCONNECTED zijn");
static_assert((int)WsClientStatus::Connected == (int)WS_CONNECTED,
              "WsClientStatus::Connected moet WS_CONNECTED zijn");
static_assert((int)WsClientStatus::Disconnecting == (int)WS_DISCONNECTING,
              "WsClientStatus::Disconnecting moet WS_DISCONNECTING zijn");
static uint32_t last_ws_reject_log_ms = 0;
static uint32_t ws_rejected_total = 0;
static uint32_t last_pending_overflow_log_ms = 0;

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
  // Pure state-overgang (native getest, #59): cursor-snapshot, wachten op
  // since en stall-status resetten.
  uint32_t cursor = replay_note_connect(state->cursor, state->awaiting_since,
                                        state->replay_pending, state->stall,
                                        tlm_buffer.last_seq());
  state->replay_frames = 0;
  state->replay_skipped = 0;
  state->last_ser_fail_log_ms = 0;        // eerste fout na (re)connect loggen
  state->last_stall_log_ms = 0;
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
  state->replay_frames = 0;
  state->replay_skipped = 0;
  // Een nieuwe since is een expliciete nieuwe replay-aanvraag: geef een
  // eerder afgebroken client (#59) weer een volledige Retry-limiet. Pure
  // state-overgang (native getest).
  replay_note_since(state->cursor, state->awaiting_since,
                    state->replay_pending, state->stall, valid, since_seq,
                    tlm_buffer.last_seq());
  if (!valid) {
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
      // De library limiteert het aantal clients niet (DEFAULT_MAX_WS_CLIENTS
      // is alleen de cleanup-default). Zonder deze grens kan een 9e client
      // verbinden terwijl de replay-pump er maar 8 bedient; die client zou
      // dan stil geen telemetrie krijgen. Weiger hem expliciet (#56).
      // ws.count() telt de nieuwe client al mee: de 9e ziet count == 9.
      size_t client_count = ws.count();
      if (!should_accept_client(client_count)) {
        ++ws_rejected_total;
        uint32_t now = millis();
        if (ws_reject_should_log(now, last_ws_reject_log_ms)) {
          last_ws_reject_log_ms = now;
          Serial.printf("WS: client #%lu geweigerd: limiet van %u clients "
                        "bereikt (nu %u, totaal geweigerd %lu)\n",
                        client->id(), (unsigned)WS_CLIENT_LIMIT,
                        (unsigned)client_count,
                        (unsigned long)ws_rejected_total);
        }
        // Alleen het WS-closeframe. De TCP-hard-close
        // (`client->client()->close(true)`) doen we hier bewust NIET: die kan
        // via onDisconnect de AsyncClient-facade synchroon vrijgeven terwijl
        // _newClient()/_ack() nog in de connect-callback zitten. Het datapad
        // hieronder is de veiligheidsgrens, niet de snelheid van sluiten.
        client->close();
        break;
      }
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
      ControlState cs = control_snapshot();
      {
        JsonDocument hello;
        hello["hello"] = 1;
        hello["estop"] = cs.emergency_stop;
        hello["sim"]   = sim_enabled;
        hello["up"]    = millis() / 1000;
        hello["fw"]    = FW_VERSION;
        hello["id"]    = NODE_ID;
        hello["seq"]   = hello_seq;   // zelfde snapshot als de replay-cursor (#52)
        hello["boot"]  = boot_id;     // primaire reboot-detectie (#52 punt 4)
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
        control_set_emergency_stop(true);
        Serial.println("SAFETY: laatste client weg - motoren uit + noodstop");
      }
      break;
    case WS_EVT_DATA:
      // VEILIGHEIDSGUARD (#56): de library checkt `_status` niet vóór
      // WS_EVT_DATA. Na onze `close()` in WS_EVT_CONNECT is de status
      // WS_DISCONNECTING, maar de TCP-verbinding kan nog open zijn en er kan
      // dus alsnog DATA binnenkomen. Zonder deze guard zou een geweigerde 9e
      // client tóch T/S zetten. Alleen WS_CONNECTED mag het rijpad raken.
      if (!ws_data_should_process(
              static_cast<WsClientStatus>(client->status()), len)) {
        break;
      }
      data[len] = 0;  // Null-terminate
      handle_ws_command((char*)data, client->id());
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
  bool estop_clear = doc["E"] | false;

  // Commando-velden publiceren onder de portMUX (issue #33). Een hartslag is
  // alleen keepalive (#20) en laat mode/setpoints ongemoeid (#63).
  control_apply_drive_message(doc.as<JsonVariantConst>(), millis());

  // ---- Hartslag van de client (issue #20) ----
  // Houdt de verbinding levend (bv. door NAT/proxies), maar ververst BEWUST
  // NIET last_cmd_ms: anders zou een client de motoren kunnen laten doorlopen
  // zonder rijcommando's. De veiligheids-timeout van 500 ms blijft dus werken.
  if (is_heartbeat_message(doc.as<JsonVariantConst>())) {
    return;
  }

  // De motortimeout (last_cmd_ms) wordt hier BEWUST NIET ververst (#67).
  // Alleen een geaccepteerd rijcommando of testcommando telt; berichten die
  // uitsluitend obst/sim/sim_v_bat zetten mogen de motortimeout niet verlengen.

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
    // Issue #67: het testpad gaat via dezelfde e-stop-guard als een gewoon
    // rijcommando. Een actieve noodstop blokkeert; ramp/step wist hem NOOIT
    // stilzwijgend en start de motor niet. Eerst bewust M:2/E sturen.
    ControlState cs = control_snapshot();
    TestDriveDecision decision = control_state_decide_test_drive(cs);
    // {"step":0} is een expliciet stopverzoek en moet ook bij een actieve
    // e-stop de test stoppen.
    bool stop_test = has_step && step_ms == 0;
    if (!decision.allowed) {
      // Een geweigerd testcommando mag een lopende ramp/stap-test niet laten
      // doorlopen: stop hem en wis het setpoint, zodat er geen stale
      // setpoint blijft staan als de e-stop later bewust gewist wordt.
      test_ramp_active = false;
      control_apply_setpoint(0.0, 0.0);
      if (decision.blocked_by_estop && !stop_test) {
        static uint32_t last_test_refused_log_ms = 0;
        uint32_t now = millis();
        if (log_rate_limit_should_log(now, last_test_refused_log_ms,
                                      TEST_REFUSED_LOG_RATE_LIMIT_MS)) {
          last_test_refused_log_ms = now;
          Serial.println("TEST: geweigerd - noodstop actief; eerst M:2/E sturen");
        }
      }
      return;
    }
    // Alleen een GEACCEPTEERD testcommando ververst de motortimeout (#67).
    control_touch_last_cmd(millis());
    control_set_mode(1);               // PID-modus
    // De snapshot hierboven en motor_enable(true) zijn niet atomair. Dat
    // venster is begrensd: Core 0 dwingt een actieve e-stop elke ~1 ms
    // onvoorwaardelijk af (#62), dus een e-stop die ertussen valt zet de motor
    // binnen één Core-0-cyclus weer uit.
    motor_enable(true);
    if (want_ramp) {
      // Niet opnieuw starten als er al een ramp loopt (de client herhaalt het
      // commando om de veiligheids-timeout te ontwijken).
      if (!test_ramp_active) {
        start_test_ramp((step_ms > 0) ? (float)step_ms : MAX_SPEED_MM_S);
      }
    } else {
      test_ramp_active = false;
      control_apply_setpoint((double)step_ms, (double)step_ms);
      Serial.printf("TEST: stap naar %d mm/s\n", step_ms);
    }
    return;
  }

  // Alleen een bericht met een echt stuurveld is een rijcommando; obst/sim/
  // sim_v_bat-only berichten mogen de motortimeout niet verversen (#67).
  bool has_drive_field = doc["T"].is<int>() || doc["S"].is<int>() ||
                         doc["M"].is<int>() || doc["E"].is<int>() ||
                         doc["E"].is<bool>();
  if (has_drive_field) control_touch_last_cmd(millis());

  // Rijbeslissing (puur, native getest): noodstop wissen (M:2/E) start nooit
  // automatisch; een actieve noodstop blokkeert elke motoractie. De snapshot
  // wordt hier vers genomen, zo dicht mogelijk bij motor_enable() - een
  // noodstop die Core 0 intussen zette, telt zo mee.
  ControlState cs = control_snapshot();
  DriveDecision decision = control_state_decide_drive(cs, estop_clear);
  if (decision.clear_estop) {
    // Clear emergency stop
    control_set_emergency_stop(false);
    Serial.println("Emergency stop CLEARED via command");
    // Don't start motors automatically - wait for next drive command
  } else if (cs.mode == 0 || cs.mode == 1) {
    test_ramp_active = false;   // een gewoon rijcommando stopt een lopende test
    // Noodstop actief? Dan dit rijcommando NEGEREN - wissen moet bewust (M:2/E).
    // Anders STBY hoog zetten: zonder dat geeft de TB6612FNG geen PWM door en
    // beweegt er niets. Voorheen deden alleen de ramp/step-tests dat (#37).
    if (decision.action != DriveAction::None) {
      motor_enable(true);
      if (decision.action == DriveAction::OpenLoop) {
        motor_drive(cs.throttle, cs.steer);        // open-loop (manual)
      } else {
        motor_drive_pid(cs.throttle, cs.steer);    // PID-setpoints (auto)
      }
    }
  }
  
  // Debug echo
  Serial.printf("CMD: T=%d S=%d M=%d E=%d\n", cs.throttle, cs.steer, cs.mode, estop_clear);
}

// Rate-limited log voor een frame dat niet in JSON past. Het frame wordt
// overgeslagen (cursor schuift op), dus zonder begrenzing zou de 1 kHz-pump
// dezelfde regel blijven herhalen (issue #56 A8). Max. 1/min per client.
static void log_replay_serialize_failure(uint32_t id,
                                         const TelemetryFrame& frame) {
  bool log_now = false;
  {
    std::lock_guard<std::mutex> lock(tlm_mtx);
    ClientReplayState* state = find_replay_client(id);
    if (!state) return;
    uint32_t now = millis();
    if (serialize_fail_should_log(now, state->last_ser_fail_log_ms)) {
      state->last_ser_fail_log_ms = now;
      log_now = true;
    }
  }
  if (log_now) {
    Serial.printf("TELEMETRIE: replay-JSON past niet (client #%lu, seq %lu); "
                  "frame overgeslagen\n",
                  (unsigned long)id, (unsigned long)frame.seq);
  }
}

// ==================== REPLAY-PUMP (Core 1, NOOIT async_tcp) ====================
void pump_telemetry_replay() {
  // Kopieer per pending client één chunk frames ONDER de lock en serialiseer/
  // send daarbuiten (issue #52 A5). De JSON-opbouw (en de WS-queue) mag de
  // live-producent op Core 1 niet vasthouden.
  //
  // Vaste array i.p.v. std::vector voor de pending-ids (#56): de pump draait in
  // de 1 kHz-loop en heeft voor deze lijst geen heap nodig. Dit zegt NIET dat
  // het hele pump-pad heap-vrij is: `client->text()` alloceert in de library
  // nog per frame een shared buffer (#58). De capaciteit is dezelfde als de
  // WS-clientlimiet; een onverwachte overflow wordt hieronder gelogd.
  uint32_t pending_ids[WS_CLIENT_LIMIT];
  size_t pending_count = 0;
  bool pending_overflow = false;
  {
    std::lock_guard<std::mutex> lock(tlm_mtx);
    pending_count = collect_pending_ids(replay_clients, pending_ids,
                                        WS_CLIENT_LIMIT, &pending_overflow);
  }
  if (pending_overflow) {
    uint32_t now = millis();
    if (log_rate_limit_should_log(now, last_pending_overflow_log_ms,
                                  TLM_LOG_RATE_LIMIT_MS)) {
      last_pending_overflow_log_ms = now;
      Serial.printf("TELEMETRIE: pending-buffer vol (max %u); minstens één "
                    "replay-client overgeslagen\n",
                    (unsigned)WS_CLIENT_LIMIT);
    }
  }

  for (size_t pending_idx = 0; pending_idx < pending_count; ++pending_idx) {
    uint32_t id = pending_ids[pending_idx];
    TelemetryFrame frames[TLM_REPLAY_CHUNK];
    size_t n = 0;
    uint32_t cursor = 0;
    uint32_t last_seq = 0;
    {
      std::lock_guard<std::mutex> lock(tlm_mtx);
      ClientReplayState* state = find_replay_client(id);
      if (!state || !state->replay_pending) continue;
      cursor = state->cursor;
      const TelemetryFrame* ptrs[TLM_REPLAY_CHUNK];
      n = tlm_buffer.since(cursor, ptrs, TLM_REPLAY_CHUNK);
      for (size_t i = 0; i < n; ++i) frames[i] = *ptrs[i];
      last_seq = tlm_buffer.last_seq();
    }

    // Gechunkte replay buiten de lock; de pure replay_step_frames_result()
    // doet chunking, cursorbeleid, stop-bij-tijdelijke-fout en skip-bij-
    // serialisatiefout (native getest, #52 punt 5 / #56 A8).
    //
    // LET OP (#52 punt 7): ws.client()/availableForWrite() traverseren
    // AsyncWebServer's _clients vanuit Core 1, terwijl de AsyncTCP-taak op
    // Core 0 _newClient kan muteren; de library lockt dat niet. Dit is
    // pre-existing gedrag. We cachen hier bewust GEEN client-pointer: die kan
    // na een disconnect dangling raken. Zie docs/pinout_reference.md.
    ReplayStep step = replay_step_frames_result(
        frames, n, cursor, last_seq, TLM_REPLAY_CHUNK,
        [id](const TelemetryFrame* frame) {
          AsyncWebSocketClient* client = ws.client(id);
          if (!client || !ws.availableForWrite(id)) {
            return ReplaySendResult::Retry;  // volle queue/weg: later verder
          }
          // JSON pas hier opbouwen (issue #54): de ring bewaart binair.
          char out[TLM_FRAME_JSON_BYTES];
          size_t out_len = serialize_telemetry_frame(*frame, out, sizeof(out));
          // client->text(...) == true is de ENIGE enqueue-success voor deze
          // client. Geen textAll/PARTIALLY_ENQUEUED/DISCARDED: die
          // aggregaatstatussen kunnen nooit een individuele cursor veilig
          // ophogen. LET OP (#58): deze overload alloceert in de library per
          // frame een AsyncWebSocketSharedBuffer (make_shared<vector>); het
          // pump-pad is dus niet volledig heap-vrij.
          bool enqueued = (out_len > 0) && client->text(out, out_len);
          ReplaySendResult result = replay_send_result(out_len, enqueued);
          if (result == ReplaySendResult::Skip) {
            // A8: frame overslaan (cursor schuift op), anders hangt deze
            // client voor altijd in replay. Log is rate-limited per client.
            log_replay_serialize_failure(id, *frame);
          }
          return result;
        });

    bool finished = false;
    bool abandoned = false;
    bool log_abandon = false;
    uint32_t abandoned_cursor = 0;
    uint32_t replay_frames = 0;
    uint32_t replay_skipped = 0;
    {
      std::lock_guard<std::mutex> lock(tlm_mtx);
      ClientReplayState* state = find_replay_client(id);
      if (!state) continue;
      // Pure pass-toepassing (native getest, #59): alleen toepassen op
      // dezelfde epoch/cursor, want een nieuwe `since` of een reconnect kan
      // tijdens de send (buiten de lock) zijn binnengekomen. De helper zet
      // `replay_pending` uit bij afbreken (Retry-limiet) en bij afronden.
      ReplayPassOutcome outcome = replay_apply_pass(
          state->cursor, state->replay_pending, state->stall, step, cursor,
          tlm_buffer.last_seq());
      if (outcome == ReplayPassOutcome::Ignored) continue;
      state->replay_frames += step.sent;
      state->replay_skipped += step.skipped;
      if (outcome == ReplayPassOutcome::Abandoned) {
        abandoned = true;
        abandoned_cursor = state->cursor;
        uint32_t now = millis();
        if (log_rate_limit_should_log(now, state->last_stall_log_ms,
                                      TLM_LOG_RATE_LIMIT_MS)) {
          state->last_stall_log_ms = now;
          log_abandon = true;
        }
      } else if (outcome == ReplayPassOutcome::Finished) {
        // Alleen afronden als er tijdens de send (buiten de lock) geen nieuw
        // frame is gepusht. Dat controleert replay_apply_pass() met de
        // last_seq onder dezelfde lock; anders bleef dat frame onverzonden
        // achter (live sloeg deze client over, pending blijft).
        finished = true;
        replay_frames = state->replay_frames;
        replay_skipped = state->replay_skipped;
      }
    }

    if (abandoned && log_abandon) {
      // Rate-limited (max. 1/min per client): een client die na een nieuwe
      // since opnieuw vastloopt, mag de console niet overspoelen.
      Serial.printf("REPLAY afgebroken: client #%lu, %u opeenvolgende Retry's "
                    "zonder vooruitgang; telemetrie overgeslagen (cursor seq %lu)\n",
                    (unsigned long)id, (unsigned)TLM_REPLAY_RETRY_LIMIT,
                    (unsigned long)abandoned_cursor);
    }

    if (step.evicted) {
      // De gevraagde seq is al ge-evict: dit is expliciet best effort, geen
      // valse garantie voor dips langer dan het ringbuffer-venster.
      Serial.printf("REPLAY: client #%lu mist seq %lu..%lu door evictie\n",
                    (unsigned long)id, (unsigned long)step.missing_from,
                    (unsigned long)step.missing_to);
    }
    if (finished) {
      Serial.printf("REPLAY klaar: client #%lu, %lu frames, %lu overgeslagen, "
                    "heap %u bytes\n",
                    (unsigned long)id, (unsigned long)replay_frames,
                    (unsigned long)replay_skipped,
                    (unsigned)ESP.getFreeHeap());
    }
  }
}

// ==================== TELEMETRY ====================
void send_telemetry() {
  // Frames worden ook zonder verbonden client gegenereerd en binair in de
  // vaste ringbuffer bewaard; alleen VERSTUREN slaan we over als niemand
  // luistert. JSON wordt pas op het send-moment opgebouwd (issue #54).
  TelemetryInputs in;
  in.dist_front = sensors.dist_front;
  in.dist_rear = sensors.dist_rear;
  in.bat_voltage = sensors.bat_voltage;
  in.roll = sensors.roll;
  in.pitch = sensors.pitch;
  in.yaw = sensors.yaw;
  in.enc_L = enc_count_L;
  in.enc_R = enc_count_R;
  in.speed_L = speed_L;
  in.speed_R = speed_R;
  // Eén samenhangende snapshot voor setpoints/mode/estop (issue #33): de
  // telemetrie kan nooit een half setpoint of een gemengde mode/estop tonen.
  ControlState cs = control_snapshot();
  // Voor het tunen (#15): setpoint en werkelijke PWM naast de snelheid.
  in.setpoint_L = cs.setpoint_L;
  in.setpoint_R = cs.setpoint_R;
  // pwmL/R = werkelijk toegepaste PWM.
  // outL/R = wat de PID WIL doen - het nuttige signaal tijdens het tunen.
  // Ook de PID-uitgave komt uit de snapshot: Core 0 publiceert hem onder
  // dezelfde portMUX (#33), nooit een losse double over de core-grens.
  in.pwm_L = motor.pwm_L;
  in.pwm_R = motor.pwm_R;
  in.out_L = cs.pid_output_L;
  in.out_R = cs.pid_output_R;
  in.line_pos = sensors.line_pos;
  in.mode = cs.mode;
  in.estop = cs.emergency_stop;
  in.sim = sim_enabled;          // issue #23: nooit vergeten dat dit nep is
  // issue #34: in simulatiemodus echo-en van de gesimuleerde accuspanning.
  in.sim_v_bat = sim_v_bat;
  in.obst_front = obst_front;    // issue #17: obstakel voor/achter
  in.obst_rear = obst_rear;
  in.obst_enabled = obst_stop_enabled;

  // Pure mapping (incl. saturatie/NaN) in control_logic.h, native getest.
  TelemetrySample sample = make_telemetry_sample(in);

  TelemetryFrame frame = make_telemetry_frame(
      sample, millis(), (uint16_t)ws.count());   // aantal clients (#20)

  uint32_t seq;
  {
    std::lock_guard<std::mutex> lock(tlm_mtx);
    seq = tlm_buffer.push(frame);   // kent de monotone seq toe (#30)
  }
  if (seq == 0) return;

  // JSON op send-moment; de ring bewaart alleen het binaire frame.
  char out[TLM_FRAME_JSON_BYTES];
  size_t out_len = serialize_telemetry_frame(frame, out, sizeof(out));
  if (out_len == 0) {
    Serial.println("TELEMETRIE: JSON past niet in vaste framebuffer");
    return;
  }

  std::lock_guard<std::mutex> lock(tlm_mtx);
  // Eén AsyncWebSocket-buffer per LIVE frame, gedeeld door alle clients die
  // live mogen ontvangen (geen JSON/shared_ptr-kopie per client). Replay is
  // per definitie voor één client en gechunkd; daar kopieert de WS-library één
  // bounded payload naar haar eigen wachtrij.
  AsyncWebSocketSharedBuffer live_buffer;
  for (ClientReplayState& state : replay_clients) {
    // Replay eerst; ook vóór de eerste since geen live die historie kan inhalen.
    // #59: een afgebroken replay mag NIET opnieuw pending worden door een
    // volle wachtrij; anders begint de begrensde Retry-lus opnieuw. Live
    // hervat pas als er weer ruimte is (dan is de stall voorbij). De pure
    // planner (native getest) bevat de `!stalled`-guards.
    AsyncWebSocketClient* client = ws.client(state.id);
    bool write_available =
        client && ws.availableForWrite(state.id);
    LiveSendPlan plan = telemetry_live_plan(
        state.awaiting_since, state.replay_pending, state.stall.abandoned,
        client != nullptr, write_available);
    if (plan == LiveSendPlan::Skip) continue;
    if (plan == LiveSendPlan::QueueReplay) {
      state.replay_pending = true;       // hervat vanaf oude cursor via ring
      if (client) state.replay_frames = 0;  // zelfde boekhouding als voorheen
      continue;
    }
    if (!live_buffer) {
      live_buffer = std::make_shared<std::vector<uint8_t>>(out_len);
      memcpy(live_buffer->data(), out, out_len);
    }
    bool enqueued = client->text(live_buffer);
    // Alleen een echte enqueue-success schuift de cursor op en reset de
    // stall-status; een afgebroken client wordt niet opnieuw pending.
    telemetry_apply_live_result(state.cursor, state.replay_pending,
                                state.replay_frames, state.stall, seq,
                                enqueued);
  }
}

