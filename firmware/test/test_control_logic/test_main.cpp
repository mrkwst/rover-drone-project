/**
 * test_main.cpp - Native unit tests voor control_logic.h (issue #24)
 * =================================================================
 *
 * Draaien ZONDER hardware:  `pio test -e native`
 *
 * Deze tests dekken de rekenkundige kern. Ze zijn juist bedoeld om de
 * logica te bewaken terwijl er nog geen Romi/accu is - en om de
 * regressies uit #14 (encoder-teken), #17/#26 (obstakel-rem) en #18
 * (lijnpositie) vast te pinnen.
 */

#include <unity.h>
#include "control_logic.h"
#include "pinout.h"

void setUp(void) {}
void tearDown(void) {}

// ---------------------------------------------------- obstakel-rem (#17)
void test_obstacle_pwm_disabled_passthrough(void) {
  // Rem uit -> alles ongewijzigd
  TEST_ASSERT_EQUAL_INT(500, clamp_obstacle_pwm(500, true, true, false));
  TEST_ASSERT_EQUAL_INT(-500, clamp_obstacle_pwm(-500, true, true, false));
}

void test_obstacle_pwm_front_blocks_forward_only(void) {
  // Voor-obstakel: vooruit (positief) wordt 0, achteruit (wegrijden) mag
  TEST_ASSERT_EQUAL_INT(0, clamp_obstacle_pwm(500, true, false, true));
  TEST_ASSERT_EQUAL_INT(-500, clamp_obstacle_pwm(-500, true, false, true));
  TEST_ASSERT_EQUAL_INT(0, clamp_obstacle_pwm(0, true, false, true));
}

void test_obstacle_pwm_rear_blocks_backward_only(void) {
  TEST_ASSERT_EQUAL_INT(0, clamp_obstacle_pwm(-500, false, true, true));
  TEST_ASSERT_EQUAL_INT(500, clamp_obstacle_pwm(500, false, true, true));
}

void test_obstacle_sp_front_blocks_forward_only(void) {
  TEST_ASSERT_EQUAL_DOUBLE(0.0, clamp_obstacle_sp(300.0, true, false, true));
  TEST_ASSERT_EQUAL_DOUBLE(-300.0, clamp_obstacle_sp(-300.0, true, false, true));
}

void test_obstacle_sp_disabled(void) {
  TEST_ASSERT_EQUAL_DOUBLE(200.0, clamp_obstacle_sp(200.0, true, true, false));
}

// ---------------------------------------------------- differentieel mix
void test_mix_stop(void) {
  SpeedPair p = mix_differential(0, 0, MAX_SPEED_MM_S, MAX_TURN_MM_S);
  TEST_ASSERT_EQUAL_DOUBLE(0.0, p.L);
  TEST_ASSERT_EQUAL_DOUBLE(0.0, p.R);
}

void test_mix_full_forward(void) {
  SpeedPair p = mix_differential(100, 0, MAX_SPEED_MM_S, MAX_TURN_MM_S);
  TEST_ASSERT_EQUAL_DOUBLE(MAX_SPEED_MM_S, p.L);
  TEST_ASSERT_EQUAL_DOUBLE(MAX_SPEED_MM_S, p.R);
}

void test_mix_spin_in_place(void) {
  // T=0, S=100 -> links +turn, rechts -turn (op de plaats draaien)
  SpeedPair p = mix_differential(0, 100, MAX_SPEED_MM_S, MAX_TURN_MM_S);
  TEST_ASSERT_EQUAL_DOUBLE(MAX_TURN_MM_S, p.L);
  TEST_ASSERT_EQUAL_DOUBLE(-MAX_TURN_MM_S, p.R);
}

void test_mix_clamps_at_max_speed(void) {
  // T=100, S=100: links zou 550 zijn -> begrensd op MAX_SPEED, rechts 150
  SpeedPair p = mix_differential(100, 100, MAX_SPEED_MM_S, MAX_TURN_MM_S);
  TEST_ASSERT_EQUAL_DOUBLE(MAX_SPEED_MM_S, p.L);
  TEST_ASSERT_EQUAL_DOUBLE(MAX_SPEED_MM_S - MAX_TURN_MM_S, p.R);
}

void test_mix_turn_left_clamped(void) {
  SpeedPair p = mix_differential(100, -100, MAX_SPEED_MM_S, MAX_TURN_MM_S);
  TEST_ASSERT_EQUAL_DOUBLE(MAX_SPEED_MM_S - MAX_TURN_MM_S, p.L);
  TEST_ASSERT_EQUAL_DOUBLE(MAX_SPEED_MM_S, p.R);
}

// ---------------------------------------------------- encoder ticks (#14)
void test_ticks_zero(void) {
  TEST_ASSERT_EQUAL_DOUBLE(0.0, ticks_to_mm_s(0, 0.01f));
}

void test_ticks_sign(void) {
  // Teken moet behouden blijven: kanaal B bepaalt de richting
  TEST_ASSERT_TRUE(ticks_to_mm_s(131, 1.0f) > 0.0f);
  TEST_ASSERT_TRUE(ticks_to_mm_s(-131, 1.0f) < 0.0f);
}

void test_ticks_known_speed(void) {
  // 1310 ticks in 1 s -> 1310 / 13.096 ticks/mm = ~100 mm/s
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 100.0f, ticks_to_mm_s(1310, 1.0f));
  // 1310 ticks in 0.5 s -> ~200 mm/s
  TEST_ASSERT_FLOAT_WITHIN(0.2f, 200.0f, ticks_to_mm_s(1310, 0.5f));
}

void test_ticks_zero_dt_guard(void) {
  TEST_ASSERT_EQUAL_DOUBLE(0.0, ticks_to_mm_s(500, 0.0f));
}

// ---------------------------------------------------- lijnpositie (#18)
void test_line_all_white_is_center(void) {
  int raw[4] = {3600, 3600, 3600, 3600};   // 4095-3600 = 495 < 2000 -> geen lijn
  TEST_ASSERT_EQUAL_DOUBLE(0.0, compute_line_pos(raw, LINE_THRESHOLD));
}

void test_line_all_black_is_center(void) {
  int raw[4] = {0, 0, 0, 0};                // alle vier op de lijn -> symmetrisch
  TEST_ASSERT_EQUAL_DOUBLE(0.0, compute_line_pos(raw, LINE_THRESHOLD));
}

void test_line_only_left_outer(void) {
  int raw[4] = {0, 3600, 3600, 3600};       // alleen L2 -> gewicht -150 -> -1.5
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -1.5f, compute_line_pos(raw, LINE_THRESHOLD));
}

void test_line_only_left_inner(void) {
  int raw[4] = {3600, 0, 3600, 3600};       // L1 -> -0.5
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -0.5f, compute_line_pos(raw, LINE_THRESHOLD));
}

void test_line_only_right_inner(void) {
  int raw[4] = {3600, 3600, 0, 3600};       // R1 -> +0.5
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, compute_line_pos(raw, LINE_THRESHOLD));
}

void test_line_only_right_outer(void) {
  int raw[4] = {3600, 3600, 3600, 0};       // R2 -> +1.5
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.5f, compute_line_pos(raw, LINE_THRESHOLD));
}

void test_line_threshold_respected(void) {
  // val = 4095-raw net ONDER de drempel -> telt niet mee
  int raw[4] = {4095 - (LINE_THRESHOLD - 1), 3600, 3600, 3600};
  TEST_ASSERT_EQUAL_DOUBLE(0.0, compute_line_pos(raw, LINE_THRESHOLD));
  // net BOVEN de drempel -> telt wel mee
  int raw2[4] = {4095 - (LINE_THRESHOLD + 1), 3600, 3600, 3600};
  TEST_ASSERT_TRUE(compute_line_pos(raw2, LINE_THRESHOLD) < 0.0f);
}

// ---------------------------------------------------- ramp-test (#15)
void test_ramp_start_at_zero(void) {
  TEST_ASSERT_EQUAL_DOUBLE(0.0, ramp_setpoint(0.0f, 100.0f, 200.0f));
}

void test_ramp_linear(void) {
  TEST_ASSERT_EQUAL_DOUBLE(100.0, ramp_setpoint(1.0f, 100.0f, 200.0f));
  TEST_ASSERT_EQUAL_DOUBLE(50.0, ramp_setpoint(0.5f, 100.0f, 200.0f));
}

void test_ramp_clamps_at_target(void) {
  TEST_ASSERT_EQUAL_DOUBLE(200.0, ramp_setpoint(2.0f, 100.0f, 200.0f));
  TEST_ASSERT_EQUAL_DOUBLE(200.0, ramp_setpoint(99.0f, 100.0f, 200.0f));
}

// ---------------------------------------------------------------------------
int main(int argc, char **argv) {
  (void)argc; (void)argv;
  UNITY_BEGIN();

  RUN_TEST(test_obstacle_pwm_disabled_passthrough);
  RUN_TEST(test_obstacle_pwm_front_blocks_forward_only);
  RUN_TEST(test_obstacle_pwm_rear_blocks_backward_only);
  RUN_TEST(test_obstacle_sp_front_blocks_forward_only);
  RUN_TEST(test_obstacle_sp_disabled);

  RUN_TEST(test_mix_stop);
  RUN_TEST(test_mix_full_forward);
  RUN_TEST(test_mix_spin_in_place);
  RUN_TEST(test_mix_clamps_at_max_speed);
  RUN_TEST(test_mix_turn_left_clamped);

  RUN_TEST(test_ticks_zero);
  RUN_TEST(test_ticks_sign);
  RUN_TEST(test_ticks_known_speed);
  RUN_TEST(test_ticks_zero_dt_guard);

  RUN_TEST(test_line_all_white_is_center);
  RUN_TEST(test_line_all_black_is_center);
  RUN_TEST(test_line_only_left_outer);
  RUN_TEST(test_line_only_left_inner);
  RUN_TEST(test_line_only_right_inner);
  RUN_TEST(test_line_only_right_outer);
  RUN_TEST(test_line_threshold_respected);

  RUN_TEST(test_ramp_start_at_zero);
  RUN_TEST(test_ramp_linear);
  RUN_TEST(test_ramp_clamps_at_target);

  return UNITY_END();
}
