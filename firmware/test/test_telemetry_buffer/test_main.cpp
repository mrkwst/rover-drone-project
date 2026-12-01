/**
 * test_telemetry_buffer - Native tests voor telemetrie + replay (#30 / PR #51)
 * ============================================================================
 *
 * Pure logica, geen hardware: `pio test -e native`.
 *
 * Dekt schema/rate, de veiligheidskritische controlebericht-gate (`tlm` en
 * `since` vallen NOOIT door naar het rijpad), vaste ringbuffer-opslag,
 * seq/evictie en gechunkte replay zonder duplicaten.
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

// ---------------------------------------------------- vaste ringbuffer (#30)
void test_buffer_empty(void) {
  TelemetryRingBuffer buf(4, 2000);
  TEST_ASSERT_EQUAL_UINT(0, buf.size());
  TEST_ASSERT_EQUAL_UINT32(0, buf.last_seq());
  TEST_ASSERT_TRUE(since_all(buf, 0).empty());
}

void test_buffer_assigns_monotonic_seq_and_keeps_order(void) {
  TelemetryRingBuffer buf(8, 2000);
  TEST_ASSERT_EQUAL_UINT32(1, buf.next_seq());
  uint32_t s1 = buf.push(100, "a");
  uint32_t s2 = buf.push(120, "b");
  uint32_t s3 = buf.push(140, "c");
  TEST_ASSERT_EQUAL_UINT32(1, s1);
  TEST_ASSERT_EQUAL_UINT32(2, s2);
  TEST_ASSERT_EQUAL_UINT32(3, s3);
  TEST_ASSERT_EQUAL_UINT32(3, buf.last_seq());
  std::vector<const TelemetryFrame*> all = since_all(buf, 0);
  TEST_ASSERT_EQUAL_UINT(3, all.size());
  TEST_ASSERT_EQUAL_STRING("a", all[0]->json);
  TEST_ASSERT_EQUAL_STRING("b", all[1]->json);
  TEST_ASSERT_EQUAL_STRING("c", all[2]->json);
}

void test_seq_is_serialized_in_telemetry_frame(void) {
  TelemetryRingBuffer buf(2, 2000);
  JsonDocument doc;
  doc["v"] = TELEMETRY_SCHEMA_VERSION;
  doc["seq"] = buf.next_seq();             // comms.cpp doet dit vóór serialiseren
  char json[TLM_FRAME_JSON_BYTES];
  size_t len = serializeJson(doc, json, sizeof(json));
  uint32_t seq = buf.push(10, json, len);
  TEST_ASSERT_EQUAL_UINT32(1, seq);
  std::vector<const TelemetryFrame*> all = since_all(buf, 0);
  JsonDocument stored;
  TEST_ASSERT_FALSE(deserializeJson(stored, all[0]->json, all[0]->json_len));
  TEST_ASSERT_EQUAL_UINT32(1, stored["seq"].as<uint32_t>());
}

// #52 punt 6: 384 bytes is te klein voor een worst-case frame; 512 past.
void test_worst_case_telemetry_fits_frame_buffer(void) {
  JsonDocument doc;
  doc["v"] = TELEMETRY_SCHEMA_VERSION;
  doc["seq"] = 4294967295u;
  doc["t"] = 4294967295u;
  doc["up"] = 4294967295u;
  doc["cl"] = 4294967295u;
  doc["fw"] = "0.1.0";
  doc["id"] = 1;
  doc["dF"] = 400;
  doc["dR"] = 400;
  doc["bat"] = 8.4;
  doc["imu"]["r"] = -180.0;
  doc["imu"]["p"] = -180.0;
  doc["imu"]["y"] = -180.0;
  doc["enc"]["L"] = -2147483648;
  doc["enc"]["R"] = -2147483648;
  doc["spd"]["L"] = -350;
  doc["spd"]["R"] = -350;
  doc["spd"]["setL"] = -350;
  doc["spd"]["setR"] = -350;
  doc["spd"]["pwmL"] = -716;
  doc["spd"]["pwmR"] = -716;
  doc["spd"]["outL"] = -716;
  doc["spd"]["outR"] = -716;
  doc["line"] = -1.5;
  doc["mode"] = 2;
  doc["estop"] = false;
  doc["sim"] = false;
  doc["sim_v_bat"] = 8.4;
  doc["obst"]["F"] = false;
  doc["obst"]["R"] = false;
  doc["obst"]["on"] = true;

  size_t len = measureJson(doc);
  TEST_ASSERT_TRUE(len < TLM_FRAME_JSON_BYTES);
  TEST_ASSERT_TRUE(len > 384);              // daarom bleef de buffer op 512
}

void test_buffer_rejects_oversize_json_without_consuming_seq(void) {
  TelemetryRingBuffer buf(2, 2000);
  std::string oversized(TLM_FRAME_JSON_BYTES + 1, 'x');
  TEST_ASSERT_EQUAL_UINT32(0, buf.push(10, oversized));
  TEST_ASSERT_EQUAL_UINT32(0, buf.last_seq());
  TEST_ASSERT_TRUE(buf.empty());
}

void test_buffer_capacity_evicts_oldest(void) {
  TelemetryRingBuffer buf(3, 100000);
  buf.push(10, "1"); buf.push(20, "2"); buf.push(30, "3"); buf.push(40, "4");
  TEST_ASSERT_EQUAL_UINT(3, buf.size());
  std::vector<const TelemetryFrame*> all = since_all(buf, 0);
  TEST_ASSERT_EQUAL_UINT32(2, all[0]->seq);
  TEST_ASSERT_EQUAL_STRING("2", all[0]->json);
  TEST_ASSERT_EQUAL_UINT32(4, buf.last_seq());
}

void test_buffer_time_window_evicts_old_frames(void) {
  TelemetryRingBuffer buf(100, 2000);
  for (uint32_t t = 0; t <= 1900; t += 20) buf.push(t, "x");
  size_t before = buf.size();
  TEST_ASSERT_TRUE(before > 50);
  buf.push(3000, "new");
  std::vector<const TelemetryFrame*> all = since_all(buf, 0);
  TEST_ASSERT_TRUE(all.size() < before + 1);
  uint32_t newest = all.back()->t_ms;
  for (const TelemetryFrame* f : all) {
    TEST_ASSERT_TRUE((int32_t)(newest - f->t_ms) <= 2000);
  }
}

void test_buffer_keeps_last_two_seconds_at_50hz(void) {
  TelemetryRingBuffer buf(TLM_BUFFER_FRAMES, TLM_BUFFER_WINDOW_MS);
  for (uint32_t t = 0; t <= 3000; t += 20) buf.push(t, "f");
  std::vector<const TelemetryFrame*> all = since_all(buf, 0);
  uint32_t newest = all.back()->t_ms;
  TEST_ASSERT_EQUAL_UINT32(3000, newest);
  TEST_ASSERT_TRUE(all.front()->t_ms >= newest - TLM_BUFFER_WINDOW_MS);
  TEST_ASSERT_TRUE(all.size() >= 100);
}

// ---------------------------------------------------- B2/B3: bounded replay
void test_since_returns_only_frames_after_seq(void) {
  TelemetryRingBuffer buf(8, 100000);
  buf.push(10, "a"); buf.push(20, "b"); buf.push(30, "c"); buf.push(40, "d");
  std::vector<const TelemetryFrame*> missed = since_all(buf, 2);
  TEST_ASSERT_EQUAL_UINT(2, missed.size());
  TEST_ASSERT_EQUAL_UINT32(3, missed[0]->seq);
  TEST_ASSERT_EQUAL_UINT32(4, missed[1]->seq);
  TEST_ASSERT_TRUE(since_all(buf, 4).empty());
  TEST_ASSERT_TRUE(since_all(buf, 99).empty());
}

void test_since_is_bounded_and_chunk_cursor_has_no_duplicates(void) {
  TelemetryRingBuffer buf(16, 100000);
  for (uint32_t i = 0; i < 10; ++i) buf.push(i * 20, "f");

  uint32_t cursor = 0;                   // laatst succesvol ge-enqueue-de seq
  std::vector<uint32_t> received;
  size_t chunks = 0;
  for (;;) {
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
  for (uint32_t i = 0; i < 5; ++i) buf.push(i * 20, "f");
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
  for (uint32_t t = 0; t <= 480; t += 20) buf.push(t, "f"); // 25 verzonden
  uint32_t client_cursor = 25;
  for (uint32_t t = 500; t <= 1480; t += 20) buf.push(t, "f"); // 1 s dip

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
// De firmware-pump is nu pure logica: stop-bij-falen, chunking en geen
// duplicaten zijn native getest in plaats van alleen via de sim.
void test_replay_step_chunks_without_duplicates(void) {
  TelemetryRingBuffer buf(16, 100000);
  for (uint32_t i = 0; i < 10; ++i) buf.push(i * 20, "f");

  uint32_t cursor = 0;
  std::vector<uint32_t> received;
  std::vector<size_t> chunk_sizes;
  size_t iterations = 0;
  for (;;) {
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
  for (uint32_t i = 0; i < 5; ++i) buf.push(i * 20, "f");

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
  buf.push(20, "a");
  buf.push(40, "b");
  ReplayStep step = replay_step(buf, 99, TLM_REPLAY_CHUNK,
                                [](const TelemetryFrame*) { return true; });
  TEST_ASSERT_TRUE(step.done);
  TEST_ASSERT_FALSE(step.stopped);
  TEST_ASSERT_EQUAL_UINT(0, step.sent);
  TEST_ASSERT_EQUAL_UINT32(2, step.cursor);       // toekomstige since normaliseren
}

void test_replay_step_reports_eviction_gap(void) {
  TelemetryRingBuffer buf(3, 100000);
  for (uint32_t i = 0; i < 5; ++i) buf.push(i * 20, "f"); // seq 3,4,5
  ReplayStep step = replay_step(buf, 0, TLM_REPLAY_CHUNK,
                                [](const TelemetryFrame*) { return true; });
  TEST_ASSERT_TRUE(step.evicted);
  TEST_ASSERT_EQUAL_UINT32(1, step.missing_from);
  TEST_ASSERT_EQUAL_UINT32(2, step.missing_to);
  TEST_ASSERT_EQUAL_UINT(3, step.sent);
  TEST_ASSERT_TRUE(step.done);
  TEST_ASSERT_EQUAL_UINT32(5, step.cursor);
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
  RUN_TEST(test_buffer_empty);
  RUN_TEST(test_buffer_assigns_monotonic_seq_and_keeps_order);
  RUN_TEST(test_seq_is_serialized_in_telemetry_frame);
  RUN_TEST(test_worst_case_telemetry_fits_frame_buffer);
  RUN_TEST(test_buffer_rejects_oversize_json_without_consuming_seq);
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
  RUN_TEST(test_replay_step_reports_eviction_gap);
  return UNITY_END();
}
