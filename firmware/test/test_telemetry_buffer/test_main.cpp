/**
 * test_telemetry_buffer - Native tests voor telemetrie + replay (#30 / #52 / #54)
 * ============================================================================
 *
 * Pure logica, geen hardware: `pio test -e native`.
 *
 * Dekt schema/rate, de veiligheidskritische controlebericht-gate (`tlm` en
 * `since` vallen NOOIT door naar het rijpad), de compacte BINAIRE ringopslag
 * (issue #54: hard budget, geen JSON in de ring), seq/evictie en gechunkte
 * replay zonder duplicaten.
 */

#include <unity.h>
#include <ArduinoJson.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "control_logic.h"

void setUp(void) {}
void tearDown(void) {}

// Lees een controlebericht op exact dezelfde manier als comms.cpp. De lokale
// rijtoestand bootst de globals na; alleen bij NIET afgehandeld zou het rijpad
// volgen. Zo testen we expliciet dat last_cmd_ms/motor/cmd ongemoeid blijven.
struct DriveProbe {
  uint32_t last_cmd_ms = 1234;
  bool motor_enabled = false;
  int throttle = 0;
};

static TelemetryControl parse_control(const char* json, float& rate,
                                      DriveProbe& drive) {
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, json);
  TEST_ASSERT_FALSE_MESSAGE(err, "test-JSON moet geldig zijn");
  TelemetryControl c = telemetry_control_message(doc.as<JsonVariantConst>(), rate);
  if (c.handled) {
    if (c.rate_valid) rate = c.rate_hz;
    return c;                         // zelfde vroege return als comms.cpp
  }

  // Dit mag in de controlebericht-tests nooit bereikt worden.
  drive.last_cmd_ms = 9999;
  drive.motor_enabled = true;
  drive.throttle = 50;
  return c;
}

// Testframe met een herkenbare marker in een bestaand veld (dist_front).
static TelemetryFrame test_frame(uint32_t t_ms, int16_t marker,
                                 uint16_t clients = 0) {
  TelemetrySample s{};
  s.dist_front = marker;
  return make_telemetry_frame(s, t_ms, clients);
}

static uint32_t push_test_frame(TelemetryRingBuffer& buf, uint32_t t_ms,
                                int16_t marker) {
  TelemetryFrame f = test_frame(t_ms, marker);
  return buf.push(f);
}

static std::vector<const TelemetryFrame*> since_all(const TelemetryRingBuffer& buf,
                                                     uint32_t since_seq) {
  const TelemetryFrame* frames[TLM_BUFFER_FRAMES];
  size_t n = buf.since(since_seq, frames, TLM_BUFFER_FRAMES);
  return std::vector<const TelemetryFrame*>(frames, frames + n);
}

// ---------------------------------------------------- schema-versie (#30)
void test_schema_version_is_1(void) {
  TEST_ASSERT_EQUAL_INT(1, TELEMETRY_SCHEMA_VERSION);
}

// ---------------------------------------------------- rate `{"tlm":N}` (#30)
void test_tlm_rate_default_is_50(void) {
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_HZ, tlm_rate_clamp(TELEMETRY_RATE_HZ));
  TEST_ASSERT_EQUAL_UINT32(50, TELEMETRY_RATE_HZ);
}

void test_tlm_rate_clamps_range(void) {
  TEST_ASSERT_EQUAL_FLOAT(10.0f, tlm_rate_clamp(10.0f));
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_MIN_HZ, tlm_rate_clamp(0.0f));
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_MIN_HZ, tlm_rate_clamp(-5.0f));
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_MAX_HZ, tlm_rate_clamp(100000.0f));
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_MIN_HZ, tlm_rate_clamp(TELEMETRY_RATE_MIN_HZ));
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_MAX_HZ, tlm_rate_clamp(TELEMETRY_RATE_MAX_HZ));
}

void test_tlm_rate_nan_falls_back_to_default(void) {
  TEST_ASSERT_EQUAL_FLOAT((float)TELEMETRY_RATE_HZ, tlm_rate_clamp(NAN));
}

void test_tlm_period_ms(void) {
  TEST_ASSERT_EQUAL_UINT32(20, tlm_period_ms(50.0f));
  TEST_ASSERT_EQUAL_UINT32(100, tlm_period_ms(10.0f));
  TEST_ASSERT_EQUAL_UINT32(10, tlm_period_ms(100.0f));
  TEST_ASSERT_EQUAL_UINT32(1000, tlm_period_ms(1.0f));
  TEST_ASSERT_TRUE(tlm_period_ms(TELEMETRY_RATE_MAX_HZ) >= 1);
  TEST_ASSERT_EQUAL_UINT32(20, tlm_period_ms(NAN));
}

// ---------------------------------------------------- B1: controle wint altijd
void test_numeric_tlm_sets_rate_and_returns_before_drive(void) {
  float rate = 50.0f;
  DriveProbe drive;
  TelemetryControl c = parse_control("{\"tlm\":10}", rate, drive);
  TEST_ASSERT_TRUE(c.handled);
  TEST_ASSERT_TRUE(c.rate_valid);
  TEST_ASSERT_EQUAL_FLOAT(10.0f, rate);
  TEST_ASSERT_EQUAL_UINT32(1234, drive.last_cmd_ms);
  TEST_ASSERT_FALSE(drive.motor_enabled);
  TEST_ASSERT_EQUAL_INT(0, drive.throttle);
}

void test_non_numeric_tlm_is_ignored_and_never_drives(void) {
  const char* messages[] = {
    "{\"tlm\":\"10\"}", "{\"tlm\":true}", "{\"tlm\":null}",
    "{\"tlm\":{}}", "{\"tlm\":[]}"
  };
  for (const char* json : messages) {
    float rate = 50.0f;
    DriveProbe drive;
    TelemetryControl c = parse_control(json, rate, drive);
    TEST_ASSERT_TRUE(c.handled);
    TEST_ASSERT_FALSE(c.rate_valid);
    TEST_ASSERT_EQUAL_FLOAT(50.0f, rate);       // ongeldig -> ongewijzigd
    TEST_ASSERT_EQUAL_UINT32(1234, drive.last_cmd_ms);
    TEST_ASSERT_FALSE(drive.motor_enabled);
    TEST_ASSERT_EQUAL_INT(0, drive.throttle);
  }
}

void test_tlm_plus_drive_is_control_only(void) {
  float rate = 50.0f;
  DriveProbe drive;
  // Expliciete veiligheidsregel: {"tlm":10,"T":50} rijdt NIET.
  TelemetryControl c = parse_control("{\"tlm\":10,\"T\":50}", rate, drive);
  TEST_ASSERT_TRUE(c.handled);
  TEST_ASSERT_TRUE(c.rate_valid);
  TEST_ASSERT_EQUAL_FLOAT(10.0f, rate);
  TEST_ASSERT_EQUAL_UINT32(1234, drive.last_cmd_ms);
  TEST_ASSERT_FALSE(drive.motor_enabled);
  TEST_ASSERT_EQUAL_INT(0, drive.throttle);
}

// Issue #52 punt 2: tlm + since in één bericht. De tlm-branch retourneerde
// vroeger vóór de since-branch, waardoor de client in awaiting_since bleef.
void test_tlm_and_since_are_both_processed(void) {
  float rate = 50.0f;
  DriveProbe drive;
  TelemetryControl c = parse_control("{\"tlm\":20,\"since\":7}", rate, drive);
  TEST_ASSERT_TRUE(c.handled);
  TEST_ASSERT_TRUE(c.rate_valid);
  TEST_ASSERT_EQUAL_FLOAT(20.0f, rate);       // rate eerst
  TEST_ASSERT_TRUE(c.since_present);
  TEST_ASSERT_TRUE(c.since_valid);
  TEST_ASSERT_EQUAL_UINT32(7, c.since_seq);   // daarna since
  TEST_ASSERT_EQUAL_UINT32(1234, drive.last_cmd_ms);
  TEST_ASSERT_FALSE(drive.motor_enabled);
  TEST_ASSERT_EQUAL_INT(0, drive.throttle);
}

void test_tlm_and_since_keep_valid_half_when_other_is_invalid(void) {
  float rate = 50.0f;
  DriveProbe drive;
  // Ongeldige tlm, geldige since: rate ongemoeid, replay wel plannen.
  TelemetryControl c = parse_control("{\"tlm\":\"x\",\"since\":9}", rate, drive);
  TEST_ASSERT_TRUE(c.handled);
  TEST_ASSERT_FALSE(c.rate_valid);
  TEST_ASSERT_EQUAL_FLOAT(50.0f, rate);
  TEST_ASSERT_TRUE(c.since_present);
  TEST_ASSERT_TRUE(c.since_valid);
  TEST_ASSERT_EQUAL_UINT32(9, c.since_seq);

  // Geldige tlm, ongeldige since: rate zetten, since blijft controle.
  c = parse_control("{\"tlm\":20,\"since\":\"x\"}", rate, drive);
  TEST_ASSERT_TRUE(c.handled);
  TEST_ASSERT_TRUE(c.rate_valid);
  TEST_ASSERT_EQUAL_FLOAT(20.0f, rate);
  TEST_ASSERT_TRUE(c.since_present);
  TEST_ASSERT_FALSE(c.since_valid);
  TEST_ASSERT_EQUAL_UINT32(1234, drive.last_cmd_ms);
  TEST_ASSERT_FALSE(drive.motor_enabled);
  TEST_ASSERT_EQUAL_INT(0, drive.throttle);
}

void test_invalid_since_is_control_and_never_drives(void) {
  const char* messages[] = {
    "{\"since\":\"x\"}", "{\"since\":true}", "{\"since\":null}",
    "{\"since\":{}}", "{\"since\":[]}", "{\"since\":-1}",
    "{\"since\":1.5}", "{\"since\":4294967296}"
  };
  for (const char* json : messages) {
    float rate = 50.0f;
    DriveProbe drive;
    TelemetryControl c = parse_control(json, rate, drive);
    TEST_ASSERT_TRUE(c.handled);
    TEST_ASSERT_TRUE(c.since_present);
    TEST_ASSERT_FALSE(c.since_valid);
    TEST_ASSERT_EQUAL_UINT32(1234, drive.last_cmd_ms);
    TEST_ASSERT_FALSE(drive.motor_enabled);
    TEST_ASSERT_EQUAL_INT(0, drive.throttle);
  }
}

void test_valid_since_is_control_including_zero(void) {
  float rate = 50.0f;
  DriveProbe drive;
  TelemetryControl c = parse_control("{\"since\":0}", rate, drive);
  TEST_ASSERT_TRUE(c.handled);
  TEST_ASSERT_TRUE(c.since_valid);
  TEST_ASSERT_EQUAL_UINT32(0, c.since_seq);

  c = parse_control("{\"since\":42,\"T\":50}", rate, drive);
  TEST_ASSERT_TRUE(c.handled);
  TEST_ASSERT_TRUE(c.since_valid);
  TEST_ASSERT_EQUAL_UINT32(42, c.since_seq);
  TEST_ASSERT_EQUAL_UINT32(1234, drive.last_cmd_ms);
  TEST_ASSERT_FALSE(drive.motor_enabled);
  TEST_ASSERT_EQUAL_INT(0, drive.throttle);
}

// ---------------------------------------------------- hard ringbudget (#54)
// Dezelfde static_asserts als control_logic.h, maar dan zichtbaar als test.
void test_binary_ring_fits_hard_dram_budget(void) {
  static_assert(sizeof(TelemetryFrame) <= TLM_FRAME_BINARY_MAX_BYTES,
                "ringframe te groot");
  static_assert(TLM_BUFFER_FRAMES * sizeof(TelemetryFrame) <= TLM_RING_BUDGET_BYTES,
                "ring te groot");
  TEST_ASSERT_TRUE(sizeof(TelemetryFrame) <= TLM_FRAME_BINARY_MAX_BYTES);
  TEST_ASSERT_TRUE(TLM_BUFFER_FRAMES * sizeof(TelemetryFrame) <= TLM_RING_BUDGET_BYTES);
  // De vaste array is de enige opslag; geen vector/heap in het object.
  TEST_ASSERT_TRUE(sizeof(TelemetryRingBuffer) <= TLM_RING_BUDGET_BYTES + 64);
}

// ---------------------------------------------------- vaste ringbuffer (#30/#54)
void test_buffer_empty(void) {
  TelemetryRingBuffer buf(4, 2000);
  TEST_ASSERT_EQUAL_UINT(0, buf.size());
  TEST_ASSERT_EQUAL_UINT32(0, buf.last_seq());
  TEST_ASSERT_TRUE(since_all(buf, 0).empty());
}

void test_buffer_assigns_monotonic_seq_and_keeps_order(void) {
  TelemetryRingBuffer buf(8, 2000);
  TEST_ASSERT_EQUAL_UINT32(1, buf.next_seq());
  uint32_t s1 = push_test_frame(buf, 100, 1);
  uint32_t s2 = push_test_frame(buf, 120, 2);
  uint32_t s3 = push_test_frame(buf, 140, 3);
  TEST_ASSERT_EQUAL_UINT32(1, s1);
  TEST_ASSERT_EQUAL_UINT32(2, s2);
  TEST_ASSERT_EQUAL_UINT32(3, s3);
  TEST_ASSERT_EQUAL_UINT32(3, buf.last_seq());
  std::vector<const TelemetryFrame*> all = since_all(buf, 0);
  TEST_ASSERT_EQUAL_UINT(3, all.size());
  TEST_ASSERT_EQUAL_INT16(1, all[0]->sample.dist_front);
  TEST_ASSERT_EQUAL_INT16(2, all[1]->sample.dist_front);
  TEST_ASSERT_EQUAL_INT16(3, all[2]->sample.dist_front);
}

void test_seq_is_serialized_in_telemetry_frame(void) {
  TelemetryRingBuffer buf(2, 2000);
  TelemetrySample sample{};
  sample.dist_front = 45;
  sample.bat_d10 = 78;
  sample.speed_L = 123;
  sample.mode = 1;
  sample.sim = true;
  sample.sim_v_bat_x100 = 740;
  TelemetryFrame frame = make_telemetry_frame(sample, 1000, 2);
  uint32_t seq = buf.push(frame);
  TEST_ASSERT_EQUAL_UINT32(1, seq);
  TEST_ASSERT_EQUAL_UINT32(1, frame.seq);       // push() vult ook het lokale frame

  std::vector<const TelemetryFrame*> all = since_all(buf, 0);
  char json[TLM_FRAME_JSON_BYTES];
  size_t len = serialize_telemetry_frame(*all[0], json, sizeof(json));
  TEST_ASSERT_TRUE(len > 0);
  JsonDocument stored;
  TEST_ASSERT_FALSE(deserializeJson(stored, json, len));
  TEST_ASSERT_EQUAL_UINT32(1, stored["seq"].as<uint32_t>());
  TEST_ASSERT_EQUAL_INT(45, stored["dF"].as<int>());
  TEST_ASSERT_EQUAL_FLOAT(7.8f, stored["bat"].as<float>());
  TEST_ASSERT_EQUAL_INT(123, stored["spd"]["L"].as<int>());
  TEST_ASSERT_EQUAL_INT(2, stored["cl"].as<int>());
  TEST_ASSERT_EQUAL_FLOAT(7.4f, stored["sim_v_bat"].as<float>());
}

// ---------------------------------------------------- saturatie/NaN (#52 A3/A4)
void test_sat_i16_round_nan_is_zero_not_min(void) {
  // llround(NaN) is ongedefinieerd; expliciet 0 i.p.v. -32768.
  TEST_ASSERT_EQUAL_INT16(0, sat_i16_round(NAN));
  TEST_ASSERT_EQUAL_INT16(0, sat_i16_round(-NAN));
  TEST_ASSERT_EQUAL_INT16(32767, sat_i16_round(INFINITY));
  TEST_ASSERT_EQUAL_INT16(-32768, sat_i16_round(-INFINITY));
  TEST_ASSERT_EQUAL_INT16(32767, sat_i16_round(1e12));
  TEST_ASSERT_EQUAL_INT16(-32768, sat_i16_round(-1e12));
  TEST_ASSERT_EQUAL_INT16(123, sat_i16_round(123.4));
  TEST_ASSERT_EQUAL_INT16(-123, sat_i16_round(-123.4));
}

void test_telemetry_sample_maps_mode_without_uint8_clamp(void) {
  // A1: het oude frame schreef cmd.mode ongewijzigd; -1 en 300 blijven behouden.
  TelemetryInputs in;
  in.mode = -1;
  TEST_ASSERT_EQUAL_INT16(-1, make_telemetry_sample(in).mode);
  in.mode = 300;
  TEST_ASSERT_EQUAL_INT16(300, make_telemetry_sample(in).mode);
  in.mode = -300;
  TEST_ASSERT_EQUAL_INT16(-300, make_telemetry_sample(in).mode);
}

void test_telemetry_sample_maps_saturates_and_tames_nan(void) {
  TelemetryInputs in;
  in.dist_front = 100000;
  in.dist_rear = -100000;
  in.bat_voltage = NAN;
  in.roll = INFINITY;
  in.speed_L = NAN;
  in.speed_R = 1e9f;
  in.setpoint_L = -1e9;
  in.pwm_L = 400000;
  in.out_R = NAN;
  in.line_pos = NAN;
  in.enc_L = 5000000000LL;
  in.enc_R = -5000000000LL;

  TelemetrySample s = make_telemetry_sample(in);
  TEST_ASSERT_EQUAL_INT16(32767, s.dist_front);
  TEST_ASSERT_EQUAL_INT16(-32768, s.dist_rear);
  TEST_ASSERT_EQUAL_INT16(0, s.bat_d10);          // NaN -> 0
  TEST_ASSERT_EQUAL_INT16(32767, s.roll_d10);     // inf -> saturatie
  TEST_ASSERT_EQUAL_INT16(0, s.speed_L);          // NaN -> 0
  TEST_ASSERT_EQUAL_INT16(32767, s.speed_R);
  TEST_ASSERT_EQUAL_INT16(-32768, s.setpoint_L);
  TEST_ASSERT_EQUAL_INT16(32767, s.pwm_L);
  TEST_ASSERT_EQUAL_INT16(0, s.out_R);            // NaN -> 0
  TEST_ASSERT_EQUAL_INT16(0, s.line_x100);        // NaN -> 0
  TEST_ASSERT_EQUAL_INT32(INT32_MAX, s.enc_L);
  TEST_ASSERT_EQUAL_INT32(INT32_MIN, s.enc_R);
}

// Worst-case frame via de ECHTE input-mapping + frame-opbouw + serializer
// (niet handmatig): zo kan send_telemetry() niet buiten de test om wijzigen.
void test_worst_case_telemetry_fits_frame_buffer(void) {
  TelemetryInputs in;
  in.dist_front = 400;
  in.dist_rear = 400;
  in.bat_voltage = 8.4f;
  in.roll = -180.0f;
  in.pitch = -180.0f;
  in.yaw = -180.0f;
  in.enc_L = INT32_MIN;
  in.enc_R = INT32_MIN;
  in.speed_L = -350.0f;
  in.speed_R = -350.0f;
  in.setpoint_L = -350.0;
  in.setpoint_R = -350.0;
  in.pwm_L = -716;
  in.pwm_R = -716;
  in.out_L = -716.0;
  in.out_R = -716.0;
  in.line_pos = -1.5f;
  in.mode = 2;
  in.estop = false;
  in.sim = true;
  in.sim_v_bat = 8.4f;
  in.obst_front = false;
  in.obst_rear = false;
  in.obst_enabled = true;

  TelemetryFrame f = make_telemetry_frame(
      make_telemetry_sample(in), 4294967295u, 65535);
  f.seq = 4294967295u;
  char out[TLM_FRAME_JSON_BYTES];
  size_t len = serialize_telemetry_frame(f, out, sizeof(out));
  TEST_ASSERT_TRUE(len > 0);                 // past in 512, nooit afgekapt
  TEST_ASSERT_TRUE(len < TLM_FRAME_JSON_BYTES);
  TEST_ASSERT_TRUE(len > 350);               // realistisch worst-case frame
  JsonDocument stored;
  TEST_ASSERT_FALSE(deserializeJson(stored, out, len));
  TEST_ASSERT_EQUAL_INT(INT32_MIN, stored["enc"]["L"].as<int>());
  TEST_ASSERT_EQUAL_FLOAT(-1.5f, stored["line"].as<float>());
}

void test_buffer_capacity_evicts_oldest(void) {
  TelemetryRingBuffer buf(3, 100000);
  push_test_frame(buf, 10, 1);
  push_test_frame(buf, 20, 2);
  push_test_frame(buf, 30, 3);
  push_test_frame(buf, 40, 4);
  TEST_ASSERT_EQUAL_UINT(3, buf.size());
  std::vector<const TelemetryFrame*> all = since_all(buf, 0);
  TEST_ASSERT_EQUAL_UINT32(2, all[0]->seq);
  TEST_ASSERT_EQUAL_INT16(2, all[0]->sample.dist_front);
  TEST_ASSERT_EQUAL_UINT32(4, buf.last_seq());
}

void test_buffer_time_window_evicts_old_frames(void) {
  TelemetryRingBuffer buf(100, 2000);
  for (uint32_t t = 0; t <= 1900; t += 20) push_test_frame(buf, t, 0);
  size_t before = buf.size();
  TEST_ASSERT_TRUE(before > 50);
  push_test_frame(buf, 3000, 99);
  std::vector<const TelemetryFrame*> all = since_all(buf, 0);
  TEST_ASSERT_TRUE(all.size() < before + 1);
  uint32_t newest = all.back()->t_ms;
  for (const TelemetryFrame* f : all) {
    TEST_ASSERT_TRUE((int32_t)(newest - f->t_ms) <= 2000);
  }
}

void test_buffer_keeps_last_two_seconds_at_50hz(void) {
  TelemetryRingBuffer buf(TLM_BUFFER_FRAMES, TLM_BUFFER_WINDOW_MS);
  for (uint32_t t = 0; t <= 3000; t += 20) push_test_frame(buf, t, 0);
  std::vector<const TelemetryFrame*> all = since_all(buf, 0);
  uint32_t newest = all.back()->t_ms;
  TEST_ASSERT_EQUAL_UINT32(3000, newest);
  TEST_ASSERT_TRUE(all.front()->t_ms >= newest - TLM_BUFFER_WINDOW_MS);
  TEST_ASSERT_TRUE(all.size() >= 100);
}

// ---------------------------------------------------- B2/B3: bounded replay
void test_since_returns_only_frames_after_seq(void) {
  TelemetryRingBuffer buf(8, 100000);
  push_test_frame(buf, 10, 1);
  push_test_frame(buf, 20, 2);
  push_test_frame(buf, 30, 3);
  push_test_frame(buf, 40, 4);
  std::vector<const TelemetryFrame*> missed = since_all(buf, 2);
  TEST_ASSERT_EQUAL_UINT(2, missed.size());
  TEST_ASSERT_EQUAL_UINT32(3, missed[0]->seq);
  TEST_ASSERT_EQUAL_UINT32(4, missed[1]->seq);
  TEST_ASSERT_TRUE(since_all(buf, 4).empty());
  TEST_ASSERT_TRUE(since_all(buf, 99).empty());
}

void test_since_is_bounded_and_chunk_cursor_has_no_duplicates(void) {
  TelemetryRingBuffer buf(16, 100000);
  for (uint32_t i = 0; i < 10; ++i) push_test_frame(buf, i * 20, 0);

  uint32_t cursor = 0;                   // laatst succesvol ge-enqueue-de seq
  std::vector<uint32_t> received;
  size_t chunks = 0;
  // Harde bovengrens: ook bij een gemuteerde `since()` mag deze test nooit
  // oneindig lopen (CI-timeout i.p.v. duidelijke fout).
  for (size_t guard = 0; guard <= 16; ++guard) {
    const TelemetryFrame* chunk[3];
    size_t n = buf.since(cursor, chunk, 3); // harde grens per iteratie
    if (n == 0) break;
    TEST_ASSERT_TRUE(n <= 3);
    ++chunks;
    for (size_t i = 0; i < n; ++i) {
      TEST_ASSERT_TRUE(chunk[i]->seq > cursor);
      received.push_back(chunk[i]->seq);
      cursor = chunk[i]->seq;            // pas na geslaagde enqueue
    }
  }
  TEST_ASSERT_EQUAL_UINT(4, chunks);      // 3 + 3 + 3 + 1
  TEST_ASSERT_EQUAL_UINT(10, received.size());
  for (uint32_t i = 0; i < received.size(); ++i) {
    TEST_ASSERT_EQUAL_UINT32(i + 1, received[i]);
  }
}

void test_failed_enqueue_does_not_advance_cursor_or_duplicate(void) {
  TelemetryRingBuffer buf(8, 100000);
  for (uint32_t i = 0; i < 5; ++i) push_test_frame(buf, i * 20, 0);
  const TelemetryFrame* chunk[TLM_REPLAY_CHUNK];
  uint32_t cursor = 0;
  std::vector<uint32_t> received;

  // Eerste poging: seq 1 lukt, seq 2 faalt. Cursor blijft daarom 1.
  size_t n = buf.since(cursor, chunk, TLM_REPLAY_CHUNK);
  TEST_ASSERT_EQUAL_UINT(5, n);
  received.push_back(chunk[0]->seq);
  cursor = chunk[0]->seq;                 // enqueue(seq 1) == true
  // enqueue(seq 2) == false -> geen cursor-update, pump stopt.

  // Volgende pump hervat bij seq 2; geen herhaling van seq 1 en geen gat.
  n = buf.since(cursor, chunk, TLM_REPLAY_CHUNK);
  TEST_ASSERT_EQUAL_UINT(4, n);
  TEST_ASSERT_EQUAL_UINT32(2, chunk[0]->seq);
  for (size_t i = 0; i < n; ++i) {
    received.push_back(chunk[i]->seq);
    cursor = chunk[i]->seq;
  }
  TEST_ASSERT_EQUAL_UINT(5, received.size());
  for (uint32_t i = 0; i < received.size(); ++i) {
    TEST_ASSERT_EQUAL_UINT32(i + 1, received[i]);
  }
}

void test_reconnect_replay_scenario_one_second_dip(void) {
  TelemetryRingBuffer buf(TLM_BUFFER_FRAMES, TLM_BUFFER_WINDOW_MS);
  for (uint32_t t = 0; t <= 480; t += 20) push_test_frame(buf, t, 0); // 25
  uint32_t client_cursor = 25;
  for (uint32_t t = 500; t <= 1480; t += 20) push_test_frame(buf, t, 0); // dip

  std::vector<const TelemetryFrame*> missed = since_all(buf, client_cursor);
  TEST_ASSERT_EQUAL_UINT(50, missed.size());
  TEST_ASSERT_EQUAL_UINT32(26, missed.front()->seq);
  TEST_ASSERT_EQUAL_UINT32(500, missed.front()->t_ms);
  TEST_ASSERT_EQUAL_UINT32(75, missed.back()->seq);
  uint32_t prev = client_cursor;
  for (const TelemetryFrame* f : missed) {
    TEST_ASSERT_EQUAL_UINT32(prev + 1, f->seq); // geen gat/duplicaat
    prev = f->seq;
  }
}

// ---------------------------------------------------- replay_step (#52 punt 5)
// De firmware-pump is pure logica: stop-bij-falen, chunking en geen
// duplicaten zijn native getest in plaats van alleen via de sim.
void test_replay_step_chunks_without_duplicates(void) {
  TelemetryRingBuffer buf(16, 100000);
  for (uint32_t i = 0; i < 10; ++i) push_test_frame(buf, i * 20, 0);

  uint32_t cursor = 0;
  std::vector<uint32_t> received;
  std::vector<size_t> chunk_sizes;
  size_t iterations = 0;
  for (size_t guard = 0; guard <= 10; ++guard) {
    ReplayStep step = replay_step(buf, cursor, 3,
                                  [&](const TelemetryFrame* f) {
                                    received.push_back(f->seq);
                                    return true;
                                  });
    cursor = step.cursor;
    chunk_sizes.push_back(step.sent);
    ++iterations;
    if (step.done) break;
    TEST_ASSERT_FALSE(step.stopped);
    TEST_ASSERT_TRUE(iterations <= 10);
  }
  TEST_ASSERT_EQUAL_UINT(4, iterations);          // 3 + 3 + 3 + 1
  TEST_ASSERT_EQUAL_UINT(10, received.size());
  TEST_ASSERT_EQUAL_UINT(1, chunk_sizes.back());
  for (uint32_t i = 0; i < received.size(); ++i) {
    TEST_ASSERT_EQUAL_UINT32(i + 1, received[i]);
  }
  TEST_ASSERT_EQUAL_UINT32(10, cursor);
}

void test_replay_step_stops_at_failed_enqueue_and_resumes(void) {
  TelemetryRingBuffer buf(8, 100000);
  for (uint32_t i = 0; i < 5; ++i) push_test_frame(buf, i * 20, 0);

  std::vector<uint32_t> received;
  uint32_t cursor = 0;
  bool fail_once = true;
  ReplayStep first = replay_step(buf, cursor, TLM_REPLAY_CHUNK,
                                 [&](const TelemetryFrame* f) {
                                   if (f->seq == 2 && fail_once) {
                                     fail_once = false;
                                     return false;  // queue vol
                                   }
                                   received.push_back(f->seq);
                                   return true;
                                 });
  TEST_ASSERT_TRUE(first.stopped);
  TEST_ASSERT_FALSE(first.done);
  TEST_ASSERT_EQUAL_UINT(1, first.sent);
  TEST_ASSERT_EQUAL_UINT32(1, first.cursor);      // cursor niet opgehoogd
  TEST_ASSERT_EQUAL_UINT(1, received.size());

  ReplayStep second = replay_step(buf, first.cursor, TLM_REPLAY_CHUNK,
                                  [&](const TelemetryFrame* f) {
                                    received.push_back(f->seq);
                                    return true;
                                  });
  TEST_ASSERT_FALSE(second.stopped);
  TEST_ASSERT_TRUE(second.done);
  TEST_ASSERT_EQUAL_UINT(4, second.sent);
  TEST_ASSERT_EQUAL_UINT32(5, second.cursor);
  TEST_ASSERT_EQUAL_UINT(5, received.size());
  for (uint32_t i = 0; i < received.size(); ++i) {
    TEST_ASSERT_EQUAL_UINT32(i + 1, received[i]); // seq 1..5, geen dup
  }
}

void test_replay_step_empty_normalizes_future_since(void) {
  TelemetryRingBuffer buf(8, 100000);
  push_test_frame(buf, 20, 1);
  push_test_frame(buf, 40, 2);
  ReplayStep step = replay_step(buf, 99, TLM_REPLAY_CHUNK,
                                [](const TelemetryFrame*) { return true; });
  TEST_ASSERT_TRUE(step.done);
  TEST_ASSERT_FALSE(step.stopped);
  TEST_ASSERT_EQUAL_UINT(0, step.sent);
  TEST_ASSERT_EQUAL_UINT32(2, step.cursor);       // toekomstige since normaliseren
}

void test_replay_step_frames_handles_copied_chunk(void) {
  // A5: de pump kopieert de chunk onder de lock en serialiseert daarna buiten
  // de lock. Deze variant moet exact dezelfde chunk/cursor-semantiek hebben.
  TelemetryRingBuffer buf(8, 100000);
  for (uint32_t i = 0; i < 5; ++i) push_test_frame(buf, i * 20, 0);
  const TelemetryFrame* ptrs[TLM_REPLAY_CHUNK];
  size_t n = buf.since(0, ptrs, TLM_REPLAY_CHUNK);
  TEST_ASSERT_EQUAL_UINT(5, n);
  TelemetryFrame copies[TLM_REPLAY_CHUNK];
  for (size_t i = 0; i < n; ++i) copies[i] = *ptrs[i];

  std::vector<uint32_t> received;
  ReplayStep step = replay_step_frames(
      copies, n, 0, buf.last_seq(), TLM_REPLAY_CHUNK,
      [&](const TelemetryFrame* f) {
        received.push_back(f->seq);
        return true;
      });
  TEST_ASSERT_TRUE(step.done);
  TEST_ASSERT_FALSE(step.stopped);
  TEST_ASSERT_EQUAL_UINT32(5, step.cursor);
  TEST_ASSERT_EQUAL_UINT(5, received.size());
  TEST_ASSERT_EQUAL_UINT32(1, received.front());
  TEST_ASSERT_EQUAL_UINT32(5, received.back());
}

void test_replay_step_reports_eviction_gap(void) {
  TelemetryRingBuffer buf(3, 100000);
  for (uint32_t i = 0; i < 5; ++i) push_test_frame(buf, i * 20, 0); // seq 3,4,5
  ReplayStep step = replay_step(buf, 0, TLM_REPLAY_CHUNK,
                                [](const TelemetryFrame*) { return true; });
  TEST_ASSERT_TRUE(step.evicted);
  TEST_ASSERT_EQUAL_UINT32(1, step.missing_from);
  TEST_ASSERT_EQUAL_UINT32(2, step.missing_to);
  TEST_ASSERT_EQUAL_UINT(3, step.sent);
  TEST_ASSERT_TRUE(step.done);
  TEST_ASSERT_EQUAL_UINT32(5, step.cursor);
}

// ---------------------------------------------------- serialisatiefout (#56 A8)
// Een frame dat niet in JSON past mag de replay nooit voor altijd in
// `replay_pending` laten hangen: de pump slaat het over (cursor schuift op)
// i.p.v. elke 1 kHz-iteratie opnieuw hetzelfde frame te proberen.
void test_serialize_failure_maps_to_skip_not_retry(void) {
  TelemetryFrame f = test_frame(1000, 42);
  f.seq = 7;
  char tiny[8];
  size_t len = serialize_telemetry_frame(f, tiny, sizeof(tiny));
  TEST_ASSERT_EQUAL_UINT(0, len);            // past niet -> nooit afgekapt
  TEST_ASSERT_TRUE(replay_send_result(len, false) == ReplaySendResult::Skip);
  TEST_ASSERT_TRUE(replay_send_result(len, true) == ReplaySendResult::Skip);
  // Een geserialiseerd frame volgt nog steeds de gewone send/retry-regels.
  TEST_ASSERT_TRUE(replay_send_result(len + 1, true) == ReplaySendResult::Sent);
  TEST_ASSERT_TRUE(replay_send_result(len + 1, false) == ReplaySendResult::Retry);
}

void test_replay_skips_serialize_failures_without_hanging(void) {
  // Alle frames falen serialisatie. Elke iteratie moet de cursor opschuiven en
  // uiteindelijk `done` geven; nooit een eeuwige `replay_pending`.
  TelemetryRingBuffer buf(16, 100000);
  for (uint32_t i = 0; i < 10; ++i) push_test_frame(buf, i * 20, 0);

  uint32_t cursor = 0;
  size_t iterations = 0;
  size_t skipped_total = 0;
  for (size_t guard = 0; guard <= 5; ++guard) {
    const TelemetryFrame* ptrs[TLM_REPLAY_CHUNK];
    size_t n = buf.since(cursor, ptrs, TLM_REPLAY_CHUNK);
    TelemetryFrame copies[TLM_REPLAY_CHUNK];
    for (size_t i = 0; i < n; ++i) copies[i] = *ptrs[i];
    ReplayStep step = replay_step_frames_result(
        copies, n, cursor, buf.last_seq(), TLM_REPLAY_CHUNK,
        [](const TelemetryFrame*) { return ReplaySendResult::Skip; });
    TEST_ASSERT_FALSE(step.stopped);
    TEST_ASSERT_TRUE(step.done || step.cursor > cursor);
    cursor = step.cursor;
    skipped_total += step.skipped;
    ++iterations;
    if (step.done) break;
    TEST_ASSERT_TRUE(iterations <= 5);
  }
  TEST_ASSERT_EQUAL_UINT32(buf.last_seq(), cursor);
  TEST_ASSERT_EQUAL_UINT(10, skipped_total);
  TEST_ASSERT_EQUAL_UINT(2, iterations);     // 8 + 2, beide chunks voltooien
}

void test_replay_skip_only_bad_frame_and_keeps_order(void) {
  TelemetryRingBuffer buf(16, 100000);
  for (uint32_t i = 0; i < 5; ++i) push_test_frame(buf, i * 20, 0);
  const TelemetryFrame* ptrs[TLM_REPLAY_CHUNK];
  size_t n = buf.since(0, ptrs, TLM_REPLAY_CHUNK);
  TelemetryFrame copies[TLM_REPLAY_CHUNK];
  for (size_t i = 0; i < n; ++i) copies[i] = *ptrs[i];

  std::vector<uint32_t> sent;
  ReplayStep step = replay_step_frames_result(
      copies, n, 0, buf.last_seq(), TLM_REPLAY_CHUNK,
      [&](const TelemetryFrame* f) {
        if (f->seq == 2 || f->seq == 4) return ReplaySendResult::Skip;
        sent.push_back(f->seq);
        return ReplaySendResult::Sent;
      });
  TEST_ASSERT_FALSE(step.stopped);
  TEST_ASSERT_TRUE(step.done);
  TEST_ASSERT_EQUAL_UINT(3, step.sent);
  TEST_ASSERT_EQUAL_UINT(2, step.skipped);
  TEST_ASSERT_EQUAL_UINT32(5, step.cursor);
  TEST_ASSERT_EQUAL_UINT(3, sent.size());
  TEST_ASSERT_EQUAL_UINT32(1, sent[0]);
  TEST_ASSERT_EQUAL_UINT32(3, sent[1]);
  TEST_ASSERT_EQUAL_UINT32(5, sent[2]);
}

void test_replay_result_retry_stops_without_advancing_cursor(void) {
  // Onderscheid Skip (cursor op, frame kwijt) en Retry (queue vol, later
  // opnieuw): een Retry mag NOOIT het frame als verzonden tellen.
  TelemetryRingBuffer buf(8, 100000);
  for (uint32_t i = 0; i < 5; ++i) push_test_frame(buf, i * 20, 0);
  const TelemetryFrame* ptrs[TLM_REPLAY_CHUNK];
  size_t n = buf.since(0, ptrs, TLM_REPLAY_CHUNK);
  TelemetryFrame copies[TLM_REPLAY_CHUNK];
  for (size_t i = 0; i < n; ++i) copies[i] = *ptrs[i];

  ReplayStep step = replay_step_frames_result(
      copies, n, 0, buf.last_seq(), TLM_REPLAY_CHUNK,
      [](const TelemetryFrame* f) {
        return f->seq == 2 ? ReplaySendResult::Retry
                           : ReplaySendResult::Sent;
      });
  TEST_ASSERT_TRUE(step.stopped);
  TEST_ASSERT_FALSE(step.done);
  TEST_ASSERT_EQUAL_UINT(1, step.sent);
  TEST_ASSERT_EQUAL_UINT(0, step.skipped);
  TEST_ASSERT_EQUAL_UINT32(1, step.cursor);
}

// ---------------------------------------------------- Retry-limiet (#59)
// Een client waarvan de WS-wachtrij nooit leegloopt, gaf voorheen elke
// 1 kHz-iteratie opnieuw Retry. De stall-tracker moet dat na een vaste reeks
// Retry's expliciet afbreken (skip), niet eindeloos blijven proberen.

// Echte ReplayStep met alleen Retry: geen frame verzet, cursor blijft staan.
static ReplayStep replay_pass_all_retry(void) {
  TelemetryFrame frames[3] = {};
  for (uint32_t i = 0; i < 3; ++i) frames[i].seq = i + 1;
  return replay_step_frames_result(
      frames, 3, 0, 5, 3, [](const TelemetryFrame*) {
        return ReplaySendResult::Retry;
      });
}

// Begrensde helper: nooit een onbegrensde while in een test. Bij de mutatie
// "limiet weg" stopt deze na limit+2 passes en faalt de assert, i.p.v. de
// suite te laten hangen (CI-timeout).
static bool drive_stall_to_abandon(ReplayStallState& stall) {
  for (uint32_t i = 0; i <= TLM_REPLAY_RETRY_LIMIT + 2; ++i) {
    if (replay_stall_update(stall, true, false)) return true;
  }
  return false;
}

void test_replay_retry_limit_is_explicit_not_infinite(void) {
  ReplayStallState stall;
  uint32_t passes = 0;
  bool abandoned = false;
  // Echte ReplayStep-uitkomsten: alleen Retry is GEEN voortgang.
  for (uint32_t i = 0; i <= TLM_REPLAY_RETRY_LIMIT + 2; ++i) {
    ReplayStep step = replay_pass_all_retry();
    TEST_ASSERT_FALSE_MESSAGE(replay_step_made_progress(step),
                              "alleen Retry mag geen voortgang zijn");
    if (replay_stall_update(stall, step.stopped,
                            replay_step_made_progress(step))) {
      abandoned = true;
      passes = i + 1;
      break;
    }
  }
  TEST_ASSERT_TRUE_MESSAGE(abandoned,
                           "Retry-pass zonder voortgang stopt nooit: eeuwige lus");
  TEST_ASSERT_EQUAL_UINT32(TLM_REPLAY_RETRY_LIMIT, passes);
  TEST_ASSERT_TRUE(stall.abandoned);
  // Precies één expliciete uitkomst; daarna geen extra abort-signaal.
  TEST_ASSERT_FALSE(replay_stall_update(stall, true, false));
}

void test_replay_stall_abandons_at_exact_limit(void) {
  ReplayStallState stall;
  for (uint32_t i = 1; i < TLM_REPLAY_RETRY_LIMIT; ++i) {
    TEST_ASSERT_FALSE(replay_stall_update(stall, true, false));
    TEST_ASSERT_EQUAL_UINT32(i, stall.consecutive_retries);
    TEST_ASSERT_FALSE(stall.abandoned);
  }
  TEST_ASSERT_FALSE(replay_retry_limit_reached(TLM_REPLAY_RETRY_LIMIT - 1));
  TEST_ASSERT_TRUE(replay_retry_limit_reached(TLM_REPLAY_RETRY_LIMIT));
  TEST_ASSERT_TRUE(replay_stall_update(stall, true, false));
  TEST_ASSERT_TRUE(stall.abandoned);
  TEST_ASSERT_EQUAL_UINT32(0, stall.consecutive_retries);
}

void test_replay_stall_progress_resets_retry_counter(void) {
  ReplayStallState stall;
  for (uint32_t i = 0; i < TLM_REPLAY_RETRY_LIMIT - 1; ++i) {
    replay_stall_update(stall, true, false);
  }
  // Een pass die deels vooruitgang boekte en daarna Retry gaf, is geen stall.
  TEST_ASSERT_FALSE(replay_stall_update(stall, true, true));
  TEST_ASSERT_EQUAL_UINT32(0, stall.consecutive_retries);
  TEST_ASSERT_FALSE(stall.abandoned);

  // Een pass zonder Retry (klaar) reset de teller ook.
  TEST_ASSERT_FALSE(replay_stall_update(stall, true, false));
  TEST_ASSERT_EQUAL_UINT32(1, stall.consecutive_retries);
  TEST_ASSERT_FALSE(replay_stall_update(stall, false, false));
  TEST_ASSERT_EQUAL_UINT32(0, stall.consecutive_retries);
}

// Echte ReplayStep: eerste frame Skip (serialisatiefout), daarna Retry.
// De cursor schuift één op, dus dit is vooruitgang ondanks de Retry.
void test_replay_stall_skip_then_retry_is_progress(void) {
  TelemetryFrame frames[3] = {};
  for (uint32_t i = 0; i < 3; ++i) frames[i].seq = i + 1;
  ReplayStep step = replay_step_frames_result(
      frames, 3, 0, 5, 3, [](const TelemetryFrame* f) {
        return f->seq == 1 ? ReplaySendResult::Skip
                           : ReplaySendResult::Retry;
      });
  TEST_ASSERT_TRUE(step.stopped);
  TEST_ASSERT_EQUAL_UINT(0, step.sent);
  TEST_ASSERT_EQUAL_UINT(1, step.skipped);
  TEST_ASSERT_EQUAL_UINT32(1, step.cursor);
  TEST_ASSERT_TRUE_MESSAGE(
      replay_step_made_progress(step),
      "Skip vóór Retry is voortgang: de cursor is opgeschoven");

  // Tot net onder de limiet opbouwen; deze pass moet de teller resetten.
  ReplayStallState stall;
  for (uint32_t i = 0; i < TLM_REPLAY_RETRY_LIMIT - 1; ++i) {
    replay_stall_update(stall, true, false);
  }
  TEST_ASSERT_EQUAL_UINT32(TLM_REPLAY_RETRY_LIMIT - 1,
                           stall.consecutive_retries);
  TEST_ASSERT_FALSE(replay_stall_update(stall, step.stopped,
                                        replay_step_made_progress(step)));
  TEST_ASSERT_FALSE(stall.abandoned);
  TEST_ASSERT_EQUAL_UINT32(0, stall.consecutive_retries);
}

// Echte ReplayStep: eerste frame Sent, daarna Retry -> ook vooruitgang.
void test_replay_stall_sent_then_retry_is_progress(void) {
  TelemetryFrame frames[3] = {};
  for (uint32_t i = 0; i < 3; ++i) frames[i].seq = i + 1;
  ReplayStep step = replay_step_frames_result(
      frames, 3, 0, 5, 3, [](const TelemetryFrame* f) {
        return f->seq == 1 ? ReplaySendResult::Sent
                           : ReplaySendResult::Retry;
      });
  TEST_ASSERT_TRUE(step.stopped);
  TEST_ASSERT_EQUAL_UINT(1, step.sent);
  TEST_ASSERT_EQUAL_UINT(0, step.skipped);
  TEST_ASSERT_EQUAL_UINT32(1, step.cursor);
  TEST_ASSERT_TRUE_MESSAGE(
      replay_step_made_progress(step),
      "Sent vóór Retry is voortgang: de cursor is opgeschoven");

  ReplayStallState stall;
  for (uint32_t i = 0; i < TLM_REPLAY_RETRY_LIMIT - 1; ++i) {
    replay_stall_update(stall, true, false);
  }
  TEST_ASSERT_FALSE(replay_stall_update(stall, step.stopped,
                                        replay_step_made_progress(step)));
  TEST_ASSERT_FALSE(stall.abandoned);
  TEST_ASSERT_EQUAL_UINT32(0, stall.consecutive_retries);
}

void test_replay_stall_reset_allows_new_replay_attempt(void) {
  ReplayStallState stall;
  TEST_ASSERT_TRUE_MESSAGE(drive_stall_to_abandon(stall),
                           "afbreken moet binnen de begrensde lus gebeuren");
  // Reconnect of een nieuwe `since` geeft een verse kans.
  replay_stall_reset(stall);
  TEST_ASSERT_FALSE(stall.abandoned);
  TEST_ASSERT_EQUAL_UINT32(0, stall.consecutive_retries);
  TEST_ASSERT_FALSE(replay_stall_update(stall, true, false));
  TEST_ASSERT_EQUAL_UINT32(1, stall.consecutive_retries);
  TEST_ASSERT_FALSE(stall.abandoned);
}

void test_stall_tracker_keeps_healthy_replay_unchanged(void) {
  // Replay-semantiek voor een gezonde client blijft identiek: alle frames in
  // volgorde, cursor naar last_seq en de stall-tracker grijpt nooit in.
  TelemetryRingBuffer buf(16, 100000);
  for (uint32_t i = 0; i < 10; ++i) push_test_frame(buf, i * 20, 0);

  ReplayStallState stall;
  uint32_t cursor = 0;
  size_t iterations = 0;
  std::vector<uint32_t> received;
  for (size_t guard = 0; guard <= 5; ++guard) {
    const TelemetryFrame* ptrs[TLM_REPLAY_CHUNK];
    size_t n = buf.since(cursor, ptrs, TLM_REPLAY_CHUNK);
    TelemetryFrame copies[TLM_REPLAY_CHUNK];
    for (size_t i = 0; i < n; ++i) copies[i] = *ptrs[i];

    ReplayStep step = replay_step_frames(
        copies, n, cursor, buf.last_seq(), TLM_REPLAY_CHUNK,
        [&](const TelemetryFrame* f) {
          received.push_back(f->seq);
          return true;
        });
    TEST_ASSERT_FALSE(replay_stall_update(
        stall, step.stopped, replay_step_made_progress(step)));
    cursor = step.cursor;
    ++iterations;
    if (step.done) break;
    TEST_ASSERT_TRUE(iterations <= 5);
  }
  TEST_ASSERT_EQUAL_UINT32(10, cursor);
  TEST_ASSERT_EQUAL_UINT(10, received.size());
  for (uint32_t i = 0; i < received.size(); ++i) {
    TEST_ASSERT_EQUAL_UINT32(i + 1, received[i]);
  }
  TEST_ASSERT_FALSE(stall.abandoned);
}

// Past de abort-uitkomst van replay_apply_pass() `replay_pending` echt uit?
// Dit is het pad dat in comms.cpp de begrensde lus beëindigt (#59).
void test_replay_apply_pass_abandons_and_clears_pending(void) {
  uint32_t cursor = 0;
  bool pending = true;
  ReplayStallState stall;
  for (uint32_t i = 0; i < TLM_REPLAY_RETRY_LIMIT - 1; ++i) {
    ReplayStep step = replay_pass_all_retry();
    TEST_ASSERT_EQUAL(ReplayPassOutcome::Continue,
                      replay_apply_pass(cursor, pending, stall, step, cursor,
                                        5));
  }
  ReplayStep last = replay_pass_all_retry();
  TEST_ASSERT_EQUAL(ReplayPassOutcome::Abandoned,
                    replay_apply_pass(cursor, pending, stall, last, cursor, 5));
  TEST_ASSERT_FALSE(pending);
  TEST_ASSERT_TRUE(stall.abandoned);
}

void test_replay_apply_pass_ignores_state_changed_during_send(void) {
  uint32_t cursor = 3;
  bool pending = true;
  ReplayStallState stall;
  ReplayStep step = replay_pass_all_retry();
  // Nieuwe since tijdens de send: cursor wijkt af -> pass negeren.
  TEST_ASSERT_EQUAL(ReplayPassOutcome::Ignored,
                    replay_apply_pass(cursor, pending, stall, step, 7, 5));
  TEST_ASSERT_EQUAL_UINT32(3, cursor);
  TEST_ASSERT_TRUE(pending);
  TEST_ASSERT_EQUAL_UINT32(0, stall.consecutive_retries);

  // Replay is inmiddels afgebroken/afgerond: ook negeren.
  pending = false;
  TEST_ASSERT_EQUAL(ReplayPassOutcome::Ignored,
                    replay_apply_pass(cursor, pending, stall, step, 3, 5));
  TEST_ASSERT_EQUAL_UINT32(3, cursor);
}

void test_replay_apply_pass_finishes_and_clears_pending(void) {
  uint32_t cursor = 0;
  bool pending = true;
  ReplayStallState stall;
  TelemetryFrame frames[2] = {};
  frames[0].seq = 1;
  frames[1].seq = 2;
  ReplayStep step = replay_step_frames_result(
      frames, 2, 0, 2, TLM_REPLAY_CHUNK,
      [](const TelemetryFrame*) { return ReplaySendResult::Sent; });
  TEST_ASSERT_TRUE(step.done);
  TEST_ASSERT_EQUAL(ReplayPassOutcome::Finished,
                    replay_apply_pass(cursor, pending, stall, step, cursor, 2));
  TEST_ASSERT_FALSE(pending);
  TEST_ASSERT_EQUAL_UINT32(2, cursor);
  TEST_ASSERT_FALSE(stall.abandoned);
}

// Reset-/afbreekpaden (#59): voorheen alleen in comms.cpp, nu puur en native.
void test_replay_stall_reset_events(void) {
  TEST_ASSERT_FALSE(replay_stall_should_reset(ReplayStallResetEvent::None));
  TEST_ASSERT_TRUE(replay_stall_should_reset(ReplayStallResetEvent::Connect));
  TEST_ASSERT_TRUE(replay_stall_should_reset(ReplayStallResetEvent::Since));
  TEST_ASSERT_TRUE(replay_stall_should_reset(ReplayStallResetEvent::Progress));

  // None mag een afgebroken status niet stil herstellen.
  ReplayStallState stall;
  stall.abandoned = true;
  stall.consecutive_retries = 4;
  replay_stall_apply_reset(stall, ReplayStallResetEvent::None);
  TEST_ASSERT_TRUE(stall.abandoned);
  TEST_ASSERT_EQUAL_UINT32(4, stall.consecutive_retries);
}

void test_replay_note_connect_resets_abandoned_state(void) {
  uint32_t cursor = 42;
  bool awaiting_since = false;
  bool pending = true;
  ReplayStallState stall;
  stall.abandoned = true;
  stall.consecutive_retries = 9;

  uint32_t hello_seq = replay_note_connect(cursor, awaiting_since, pending,
                                           stall, 99);
  TEST_ASSERT_EQUAL_UINT32(99, hello_seq);
  TEST_ASSERT_EQUAL_UINT32(99, cursor);
  TEST_ASSERT_TRUE(awaiting_since);   // geen automatische replay/live
  TEST_ASSERT_FALSE(pending);
  TEST_ASSERT_FALSE(stall.abandoned);
  TEST_ASSERT_EQUAL_UINT32(0, stall.consecutive_retries);
}

void test_replay_note_since_resets_abandoned_state(void) {
  uint32_t cursor = 42;
  bool awaiting_since = true;
  bool pending = false;
  ReplayStallState stall;
  stall.abandoned = true;
  stall.consecutive_retries = 9;

  // Geldige since: nieuwe replay-aanvraag met een volledige limiet.
  replay_note_since(cursor, awaiting_since, pending, stall, true, 10, 99);
  TEST_ASSERT_FALSE(awaiting_since);
  TEST_ASSERT_TRUE(pending);
  TEST_ASSERT_EQUAL_UINT32(10, cursor);
  TEST_ASSERT_FALSE(stall.abandoned);
  TEST_ASSERT_EQUAL_UINT32(0, stall.consecutive_retries);

  // Ongeldige since: live vanaf nu, geen historie en geen stall.
  stall.abandoned = true;
  stall.consecutive_retries = 9;
  replay_note_since(cursor, awaiting_since, pending, stall, false, 500, 99);
  TEST_ASSERT_FALSE(awaiting_since);
  TEST_ASSERT_FALSE(pending);
  TEST_ASSERT_EQUAL_UINT32(99, cursor);
  TEST_ASSERT_FALSE(stall.abandoned);
  TEST_ASSERT_EQUAL_UINT32(0, stall.consecutive_retries);
}

// Live-send-guards (#59): een afgebroken client mag niet opnieuw pending
// worden door een volle wachtrij.
void test_live_send_plan_guards_stalled_client(void) {
  TEST_ASSERT_EQUAL(LiveSendPlan::Skip,
                    telemetry_live_plan(false, false, true, true, false));
  TEST_ASSERT_EQUAL(LiveSendPlan::Skip,
                    telemetry_live_plan(false, false, true, false, false));
  TEST_ASSERT_EQUAL(LiveSendPlan::QueueReplay,
                    telemetry_live_plan(false, false, false, true, false));
  TEST_ASSERT_EQUAL(LiveSendPlan::QueueReplay,
                    telemetry_live_plan(false, false, false, false, false));
  TEST_ASSERT_EQUAL(LiveSendPlan::Send,
                    telemetry_live_plan(false, false, false, true, true));
  // Replay/since gaan altijd voor live.
  TEST_ASSERT_EQUAL(LiveSendPlan::Skip,
                    telemetry_live_plan(true, false, false, true, true));
  TEST_ASSERT_EQUAL(LiveSendPlan::Skip,
                    telemetry_live_plan(false, true, false, true, true));
}

void test_live_send_result_guards_stalled_and_resets_on_success(void) {
  uint32_t cursor = 5;
  bool pending = false;
  uint32_t replay_frames = 3;
  ReplayStallState stall;
  stall.abandoned = true;

  // Afgebroken + mislukte live-send: pending blijft uit (geen nieuwe lus).
  TEST_ASSERT_EQUAL(LiveSendResult::Skipped,
                    telemetry_apply_live_result(cursor, pending, replay_frames,
                                                stall, 99, false));
  TEST_ASSERT_FALSE(pending);
  TEST_ASSERT_EQUAL_UINT32(5, cursor);
  TEST_ASSERT_EQUAL_UINT32(3, replay_frames);

  // Geslaagde live-send: cursor opschuiven en de stall-status resetten.
  TEST_ASSERT_EQUAL(LiveSendResult::Queued,
                    telemetry_apply_live_result(cursor, pending, replay_frames,
                                                stall, 99, true));
  TEST_ASSERT_EQUAL_UINT32(99, cursor);
  TEST_ASSERT_FALSE(pending);
  TEST_ASSERT_FALSE(stall.abandoned);

  // Niet-afgebroken + mislukte send: via replay inhalen.
  ReplayStallState healthy;
  pending = false;
  replay_frames = 7;
  TEST_ASSERT_EQUAL(LiveSendResult::QueuedForReplay,
                    telemetry_apply_live_result(cursor, pending, replay_frames,
                                                healthy, 100, false));
  TEST_ASSERT_TRUE(pending);
  TEST_ASSERT_EQUAL_UINT32(0, replay_frames);
}

// ---------------------------------------------------- vaste pumpbuffer (#56)
struct FakeReplayClient {
  uint32_t id = 0;
  bool replay_pending = false;
};

void test_collect_pending_ids_uses_fixed_buffer(void) {
  // De pump draait in de 1 kHz-loop en mag daarom geen std::vector/heap
  // gebruiken. Deze helper vult een vaste buffer en is hard begrensd.
  FakeReplayClient clients[] = {
      {11, false}, {22, true}, {33, true}, {44, false}, {55, true}};
  uint32_t ids[2] = {0, 0};
  size_t n = collect_pending_ids(clients, ids, 2);
  TEST_ASSERT_EQUAL_UINT(2, n);
  TEST_ASSERT_EQUAL_UINT32(22, ids[0]);
  TEST_ASSERT_EQUAL_UINT32(33, ids[1]);

  TEST_ASSERT_EQUAL_UINT(0, collect_pending_ids(clients, ids, 0));
  TEST_ASSERT_EQUAL_UINT(0, collect_pending_ids(clients, nullptr, 2));
}

void test_serialize_fail_log_is_rate_limited(void) {
  TEST_ASSERT_TRUE(serialize_fail_should_log(1000, 0));
  TEST_ASSERT_FALSE(serialize_fail_should_log(
      1000 + TLM_SERIALIZE_FAIL_LOG_MS - 1, 1000));
  TEST_ASSERT_TRUE(serialize_fail_should_log(
      1000 + TLM_SERIALIZE_FAIL_LOG_MS, 1000));
  // millis()-wrap: unsigned aftrek, geen plotselinge logstorm.
  TEST_ASSERT_FALSE(serialize_fail_should_log(59998, 0xFFFFFFFFu));
  TEST_ASSERT_TRUE(serialize_fail_should_log(59999, 0xFFFFFFFFu));
}

void test_ws_client_limit_boundary(void) {
  // De library begrenst het aantal WS-clients niet; de 9e moet geweigerd
  // worden (ws.count() telt de nieuwe client al mee tijdens CONNECT).
  TEST_ASSERT_EQUAL_UINT(8, (unsigned)WS_CLIENT_LIMIT);
  for (size_t count = 0; count <= WS_CLIENT_LIMIT; ++count) {
    TEST_ASSERT_TRUE(should_accept_client(count));
  }
  TEST_ASSERT_FALSE(should_accept_client(WS_CLIENT_LIMIT + 1));
  TEST_ASSERT_FALSE(should_accept_client(WS_CLIENT_LIMIT + 2));
}

void test_ws_data_guard_blocks_non_connected_clients(void) {
  // De library roept WS_EVT_DATA ook aan als de client al WS_DISCONNECTING is
  // (na onze close() van de 9e client). Alleen een echt verbonden client mag
  // het rijpad raken; anders kan een geweigerde client alsnog T/S zetten.
  TEST_ASSERT_FALSE(ws_data_should_process(WsClientStatus::Disconnecting, 16));
  TEST_ASSERT_FALSE(ws_data_should_process(WsClientStatus::Disconnected, 16));
  TEST_ASSERT_TRUE(ws_data_should_process(WsClientStatus::Connected, 16));
  // Leeg DATA-event blijft ongewijzigd: niets om te verwerken.
  TEST_ASSERT_FALSE(ws_data_should_process(WsClientStatus::Connected, 0));
}

void test_ws_reject_log_is_rate_limited(void) {
  TEST_ASSERT_TRUE(ws_reject_should_log(1000, 0));
  TEST_ASSERT_FALSE(ws_reject_should_log(
      1000 + TLM_LOG_RATE_LIMIT_MS - 1, 1000));
  TEST_ASSERT_TRUE(ws_reject_should_log(
      1000 + TLM_LOG_RATE_LIMIT_MS, 1000));
  // M2-mutatie: millis()-wrap in de log-rate-limit (zelfde beleid als #56 A8).
  TEST_ASSERT_FALSE(ws_reject_should_log(59998, 0xFFFFFFFFu));
  TEST_ASSERT_TRUE(ws_reject_should_log(59999, 0xFFFFFFFFu));
  // Wrap-probe halverwege de uint32-ruimte: `now >= last + interval` geeft
  // hier FALSE, terwijl unsigned aftrek TRUE geeft. Zonder deze regel overleeft
  // de wrap-onveilige mutatie de test.
  TEST_ASSERT_TRUE(ws_reject_should_log(10, 0x80000000u));
  TEST_ASSERT_FALSE(ws_reject_should_log(0x80000000u + 1000u, 0x80000000u));
}

void test_collect_pending_ids_reports_overflow(void) {
  // Een pending client die niet in de vaste buffer past, mag nooit stil
  // verdwijnen: de helper meldt de overflow zodat de pump expliciet logt.
  FakeReplayClient at_limit[] = {
      {1, true}, {2, true}, {3, true}, {4, true}, {5, true},
      {6, true}, {7, true}, {8, true}};
  uint32_t ids[WS_CLIENT_LIMIT] = {0};
  bool overflow = true;
  size_t n = collect_pending_ids(at_limit, ids, WS_CLIENT_LIMIT, &overflow);
  TEST_ASSERT_EQUAL_UINT(WS_CLIENT_LIMIT, n);
  TEST_ASSERT_FALSE(overflow);

  FakeReplayClient over_limit[] = {
      {1, true}, {2, true}, {3, true}, {4, true}, {5, true},
      {6, true}, {7, true}, {8, true}, {9, true}};
  overflow = false;
  n = collect_pending_ids(over_limit, ids, WS_CLIENT_LIMIT, &overflow);
  TEST_ASSERT_EQUAL_UINT(WS_CLIENT_LIMIT, n);
  TEST_ASSERT_TRUE(overflow);

  // Niet-pending clients tellen niet mee voor de overflow.
  FakeReplayClient mixed[] = {{1, true}, {2, false}, {3, true}};
  overflow = true;
  n = collect_pending_ids(mixed, ids, 2, &overflow);
  TEST_ASSERT_EQUAL_UINT(2, n);
  TEST_ASSERT_FALSE(overflow);
  TEST_ASSERT_EQUAL_UINT32(1, ids[0]);
  TEST_ASSERT_EQUAL_UINT32(3, ids[1]);
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_schema_version_is_1);
  RUN_TEST(test_tlm_rate_default_is_50);
  RUN_TEST(test_tlm_rate_clamps_range);
  RUN_TEST(test_tlm_rate_nan_falls_back_to_default);
  RUN_TEST(test_tlm_period_ms);
  RUN_TEST(test_numeric_tlm_sets_rate_and_returns_before_drive);
  RUN_TEST(test_non_numeric_tlm_is_ignored_and_never_drives);
  RUN_TEST(test_tlm_plus_drive_is_control_only);
  RUN_TEST(test_tlm_and_since_are_both_processed);
  RUN_TEST(test_tlm_and_since_keep_valid_half_when_other_is_invalid);
  RUN_TEST(test_invalid_since_is_control_and_never_drives);
  RUN_TEST(test_valid_since_is_control_including_zero);
  RUN_TEST(test_binary_ring_fits_hard_dram_budget);
  RUN_TEST(test_buffer_empty);
  RUN_TEST(test_buffer_assigns_monotonic_seq_and_keeps_order);
  RUN_TEST(test_seq_is_serialized_in_telemetry_frame);
  RUN_TEST(test_sat_i16_round_nan_is_zero_not_min);
  RUN_TEST(test_telemetry_sample_maps_mode_without_uint8_clamp);
  RUN_TEST(test_telemetry_sample_maps_saturates_and_tames_nan);
  RUN_TEST(test_worst_case_telemetry_fits_frame_buffer);
  RUN_TEST(test_buffer_capacity_evicts_oldest);
  RUN_TEST(test_buffer_time_window_evicts_old_frames);
  RUN_TEST(test_buffer_keeps_last_two_seconds_at_50hz);
  RUN_TEST(test_since_returns_only_frames_after_seq);
  RUN_TEST(test_since_is_bounded_and_chunk_cursor_has_no_duplicates);
  RUN_TEST(test_failed_enqueue_does_not_advance_cursor_or_duplicate);
  RUN_TEST(test_reconnect_replay_scenario_one_second_dip);
  RUN_TEST(test_replay_step_chunks_without_duplicates);
  RUN_TEST(test_replay_step_stops_at_failed_enqueue_and_resumes);
  RUN_TEST(test_replay_step_empty_normalizes_future_since);
  RUN_TEST(test_replay_step_frames_handles_copied_chunk);
  RUN_TEST(test_replay_step_reports_eviction_gap);
  RUN_TEST(test_serialize_failure_maps_to_skip_not_retry);
  RUN_TEST(test_replay_skips_serialize_failures_without_hanging);
  RUN_TEST(test_replay_skip_only_bad_frame_and_keeps_order);
  RUN_TEST(test_replay_result_retry_stops_without_advancing_cursor);
  RUN_TEST(test_replay_retry_limit_is_explicit_not_infinite);
  RUN_TEST(test_replay_stall_abandons_at_exact_limit);
  RUN_TEST(test_replay_stall_progress_resets_retry_counter);
  RUN_TEST(test_replay_stall_skip_then_retry_is_progress);
  RUN_TEST(test_replay_stall_sent_then_retry_is_progress);
  RUN_TEST(test_replay_stall_reset_allows_new_replay_attempt);
  RUN_TEST(test_stall_tracker_keeps_healthy_replay_unchanged);
  RUN_TEST(test_replay_apply_pass_abandons_and_clears_pending);
  RUN_TEST(test_replay_apply_pass_ignores_state_changed_during_send);
  RUN_TEST(test_replay_apply_pass_finishes_and_clears_pending);
  RUN_TEST(test_replay_stall_reset_events);
  RUN_TEST(test_replay_note_connect_resets_abandoned_state);
  RUN_TEST(test_replay_note_since_resets_abandoned_state);
  RUN_TEST(test_live_send_plan_guards_stalled_client);
  RUN_TEST(test_live_send_result_guards_stalled_and_resets_on_success);
  RUN_TEST(test_collect_pending_ids_uses_fixed_buffer);
  RUN_TEST(test_serialize_fail_log_is_rate_limited);
  RUN_TEST(test_ws_client_limit_boundary);
  RUN_TEST(test_ws_data_guard_blocks_non_connected_clients);
  RUN_TEST(test_ws_reject_log_is_rate_limited);
  RUN_TEST(test_collect_pending_ids_reports_overflow);
  return UNITY_END();
}
