/**
 * test_telemetry_buffer - Native tests voor telemetrie-schema + ringbuffer (#30)
 * =============================================================================
 *
 * Pure logica, geen hardware: `pio test -e native`.
 *
 * Dekt:
 *  - TELEMETRY_SCHEMA_VERSION ("v":1 in de telemetrie),
 *  - instelbare telemetrie-rate `{"tlm":N}` (Hz), default 50, bereik begrensd,
 *  - ringbuffer met de laatste ~2 s telemetrie + replay van gemiste frames.
 */

#include <unity.h>
#include <cmath>
#include <string>
#include <vector>
#include "control_logic.h"

void setUp(void) {}
void tearDown(void) {}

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
  // `{"tlm":10}` -> 10 Hz; extreme waarden worden begrensd.
  TEST_ASSERT_EQUAL_FLOAT(10.0f, tlm_rate_clamp(10.0f));
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_MIN_HZ, tlm_rate_clamp(0.0f));
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_MIN_HZ, tlm_rate_clamp(-5.0f));
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_MAX_HZ, tlm_rate_clamp(100000.0f));
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_MIN_HZ, tlm_rate_clamp(TELEMETRY_RATE_MIN_HZ));
  TEST_ASSERT_EQUAL_FLOAT(TELEMETRY_RATE_MAX_HZ, tlm_rate_clamp(TELEMETRY_RATE_MAX_HZ));
}

void test_tlm_rate_nan_falls_back_to_default(void) {
  float nan = NAN;
  TEST_ASSERT_EQUAL_FLOAT((float)TELEMETRY_RATE_HZ, tlm_rate_clamp(nan));
}

void test_tlm_period_ms(void) {
  TEST_ASSERT_EQUAL_UINT32(20, tlm_period_ms(50.0f));    // default 50 Hz
  TEST_ASSERT_EQUAL_UINT32(100, tlm_period_ms(10.0f));   // `{"tlm":10}`
  TEST_ASSERT_EQUAL_UINT32(10, tlm_period_ms(100.0f));
  TEST_ASSERT_EQUAL_UINT32(1000, tlm_period_ms(1.0f));
  // nooit 0 ms periode
  TEST_ASSERT_TRUE(tlm_period_ms(TELEMETRY_RATE_MAX_HZ) >= 1);
  // ongeldige rate valt terug op default
  TEST_ASSERT_EQUAL_UINT32(20, tlm_period_ms(NAN));
}

// ---------------------------------------------------- ringbuffer (#30)
void test_buffer_empty(void) {
  TelemetryRingBuffer buf(4, 2000);
  TEST_ASSERT_EQUAL_UINT(0, buf.size());
  TEST_ASSERT_EQUAL_UINT32(0, buf.last_seq());
  TEST_ASSERT_TRUE(buf.since(0).empty());
}

void test_buffer_assigns_monotonic_seq_and_keeps_order(void) {
  TelemetryRingBuffer buf(8, 2000);
  uint32_t s1 = buf.push(100, "a");
  uint32_t s2 = buf.push(120, "b");
  uint32_t s3 = buf.push(140, "c");
  TEST_ASSERT_EQUAL_UINT32(1, s1);
  TEST_ASSERT_EQUAL_UINT32(2, s2);
  TEST_ASSERT_EQUAL_UINT32(3, s3);
  TEST_ASSERT_EQUAL_UINT32(3, buf.last_seq());
  std::vector<TelemetryFrame> all = buf.since(0);
  TEST_ASSERT_EQUAL_UINT(3, all.size());
  TEST_ASSERT_EQUAL_STRING("a", all[0].json.c_str());
  TEST_ASSERT_EQUAL_STRING("b", all[1].json.c_str());
  TEST_ASSERT_EQUAL_STRING("c", all[2].json.c_str());
}

void test_buffer_capacity_evicts_oldest(void) {
  TelemetryRingBuffer buf(3, 100000);   // grote tijdsvenster: alleen capacity telt
  buf.push(10, "1");
  buf.push(20, "2");
  buf.push(30, "3");
  buf.push(40, "4");                     // oldest (seq1) valt eruit
  TEST_ASSERT_EQUAL_UINT(3, buf.size());
  std::vector<TelemetryFrame> all = buf.since(0);
  TEST_ASSERT_EQUAL_UINT32(2, all[0].seq);
  TEST_ASSERT_EQUAL_STRING("2", all[0].json.c_str());
  TEST_ASSERT_EQUAL_UINT32(4, buf.last_seq());  // seq blijft doortellen
}

void test_buffer_time_window_evicts_old_frames(void) {
  TelemetryRingBuffer buf(100, 2000);   // ~2 s venster
  // 50 Hz: 100 frames in 2 s -> net binnen het venster
  for (uint32_t t = 0; t <= 1900; t += 20) buf.push(t, "x");
  size_t before = buf.size();
  TEST_ASSERT_TRUE(before > 50);
  // na ~3 s totaal is het begin (t=0) ouder dan 2 s -> verdwenen
  buf.push(3000, "new");
  std::vector<TelemetryFrame> all = buf.since(0);
  TEST_ASSERT_TRUE(all.size() < before + 1);
  // elk resterend frame ligt binnen het venster t.o.v. het nieuwste
  uint32_t newest = all.back().t_ms;
  for (const TelemetryFrame& f : all) {
    TEST_ASSERT_TRUE((int32_t)(newest - f.t_ms) <= 2000);
  }
}

void test_buffer_keeps_last_two_seconds_at_50hz(void) {
  TelemetryRingBuffer buf(TLM_BUFFER_FRAMES, TLM_BUFFER_WINDOW_MS);
  // 50 Hz gedurende 3 s; laatste ~2 s moet compleet blijven (geen gat).
  for (uint32_t t = 0; t <= 3000; t += 20) buf.push(t, "f");
  std::vector<TelemetryFrame> all = buf.since(0);
  uint32_t newest = all.back().t_ms;
  TEST_ASSERT_EQUAL_UINT32(3000, newest);
  // ouder dan 2 s t.o.v. nieuwste is weg; ~100 frames over in 2 s
  TEST_ASSERT_TRUE(all.front().t_ms >= newest - TLM_BUFFER_WINDOW_MS);
  TEST_ASSERT_TRUE(all.size() >= 100);
}

// ---------------------------------------------------- replay (#30)
void test_since_returns_only_frames_after_seq(void) {
  TelemetryRingBuffer buf(8, 100000);
  buf.push(10, "a"); buf.push(20, "b"); buf.push(30, "c"); buf.push(40, "d");
  std::vector<TelemetryFrame> missed = buf.since(2);   // client kreeg 1,2
  TEST_ASSERT_EQUAL_UINT(2, missed.size());
  TEST_ASSERT_EQUAL_UINT32(3, missed[0].seq);
  TEST_ASSERT_EQUAL_UINT32(4, missed[1].seq);
  TEST_ASSERT_TRUE(buf.since(4).empty());              // niets gemist
  TEST_ASSERT_TRUE(buf.since(99).empty());
}

void test_reconnect_replay_scenario(void) {
  // WiFi-dip ~1 s: client ontving tot seq N, daarna worden frames gegenereerd
  // zonder client; bij herverbinden krijgt hij de gemiste frames in volgorde.
  TelemetryRingBuffer buf(TLM_BUFFER_FRAMES, TLM_BUFFER_WINDOW_MS);
  uint32_t last_sent_seq = 0;

  // verbonden: 25 frames (0..500 ms) verstuurd
  for (uint32_t t = 0; t <= 500; t += 20) {
    uint32_t seq = buf.push(t, "{\"t\":" + std::to_string(t) + "}");
    last_sent_seq = seq;   // verstuurd naar verbonden client
  }
  uint32_t sent_before_dip = last_sent_seq;

  // dip ~1 s (1000 ms): frames gegenereerd, NIET verstuurd (geen client)
  for (uint32_t t = 520; t <= 1500; t += 20) buf.push(t, "{\"t\":" + std::to_string(t) + "}");

  // herverbinden: replay alles met seq > last_sent_seq, in volgorde
  std::vector<TelemetryFrame> missed = buf.since(sent_before_dip);
  TEST_ASSERT_TRUE(missed.size() >= 45);               // ~1 s @50Hz gemist
  uint32_t prev = 0;
  for (const TelemetryFrame& f : missed) {
    TEST_ASSERT_TRUE(f.seq > sent_before_dip);
    TEST_ASSERT_TRUE(f.seq > prev);                    // op volgorde
    prev = f.seq;
  }
  // geen gat in `t` tussen vóór de dip en het eerste teruggespeelde frame
  // (het eerste gemiste frame ligt 20 ms na het laatste verstuurde)
  // laatste verstuurde vóór dip had t=500; eerste gemiste t=520.
}

int main(int argc, char **argv) {
  UNITY_BEGIN();
  RUN_TEST(test_schema_version_is_1);
  RUN_TEST(test_tlm_rate_default_is_50);
  RUN_TEST(test_tlm_rate_clamps_range);
  RUN_TEST(test_tlm_rate_nan_falls_back_to_default);
  RUN_TEST(test_tlm_period_ms);
  RUN_TEST(test_buffer_empty);
  RUN_TEST(test_buffer_assigns_monotonic_seq_and_keeps_order);
  RUN_TEST(test_buffer_capacity_evicts_oldest);
  RUN_TEST(test_buffer_time_window_evicts_old_frames);
  RUN_TEST(test_buffer_keeps_last_two_seconds_at_50hz);
  RUN_TEST(test_since_returns_only_frames_after_seq);
  RUN_TEST(test_reconnect_replay_scenario);
  return UNITY_END();
}
