/**
 * test_control_state - Native tests voor de cross-core commando-state (issue #33)
 * ============================================================================
 *
 * Pure logica, geen hardware: `pio test -e native`.
 *
 * `handle_ws_command()` draait op Core 1 (AsyncTCP) en schrijft de commando-,
 * setpoint- en noodstoptoestand; `core0_task()` leest die op Core 0. Een 8-byte
 * `double` is daar niet atomair. De firmware publiceert/leest die toestand nu
 * als ÉÉN snapshot onder een portMUX (state.cpp). Deze tests pinnen de pure
 * overgangen die onder die lock draaien:
 *
 *   - commando-velden opslaan + begrenzen (zonder de rest te raken),
 *   - de safety-timeout alleen expliciet verversen,
 *   - de rijbeslissing (manual/auto/noodstop/wissen),
 *   - setpoints begrenzen en exact (64-bit) bewaren,
 *   - de snapshot is trivially copyable, zodat een kopie onder de lock een
 *     samenhangende memcpy is en geen verscheurde double.
 */

#include <unity.h>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include "control_logic.h"
#include "pinout.h"

void setUp(void) {}
void tearDown(void) {}

// De portMUX-snapshot in state.cpp is een gewone struct-kopie. Als ControlState
// ooit een pointer of virtuele functie krijgt, is die kopie niet meer veilig.
static_assert(std::is_trivially_copyable<ControlState>::value,
              "ControlState moet trivially copyable zijn (snapshot onder portMUX)");

// ---------------------------------------------- commando-velden (Core 1 -> 0)
void test_command_fields_store_raw_values(void) {
  // Ongewijzigd bewaren (geen nieuwe begrenzing in dit datapad): de motorweg
  // (mix_differential/constrain) doet het begrenzen, precies als voorheen.
  ControlState s;
  s = control_state_apply_command_fields(s, 250, -250, 1, 4242);

  TEST_ASSERT_EQUAL_INT(250, s.throttle);
  TEST_ASSERT_EQUAL_INT(-250, s.steer);
  TEST_ASSERT_EQUAL_INT(1, s.mode);
  TEST_ASSERT_EQUAL_UINT32(4242, s.timestamp);
}

void test_command_fields_do_not_touch_last_cmd_or_estop(void) {
  ControlState s;
  s.last_cmd_ms = 1111;
  s.emergency_stop = true;

  s = control_state_apply_command_fields(s, 40, 5, 0, 9999);

  // Een hartslag/commando-veld mag de motortimeout NIET verversen (#20).
  TEST_ASSERT_EQUAL_UINT32(1111, s.last_cmd_ms);
  // En het wissen van de noodstop blijft een aparte, bewuste stap.
  TEST_ASSERT_TRUE(s.emergency_stop);
}

void test_command_fields_keep_setpoints(void) {
  ControlState s;
  s.setpoint_L = 123.5;
  s.setpoint_R = -45.25;

  s = control_state_apply_command_fields(s, 10, 0, 0, 1);

  // Een gewoon rijcommando laat een lopende ramp/stap-setpoint staan.
  TEST_ASSERT_EQUAL_DOUBLE(123.5, s.setpoint_L);
  TEST_ASSERT_EQUAL_DOUBLE(-45.25, s.setpoint_R);
}

// ------------------------------------------------ safety-timeout (last_cmd_ms)
void test_touch_last_cmd_only_updates_time(void) {
  ControlState s;
  s.throttle = 33;
  s.setpoint_L = 200.0;
  s.emergency_stop = true;

  s = control_state_touch_last_cmd(s, 7777);

  TEST_ASSERT_EQUAL_UINT32(7777, s.last_cmd_ms);
  TEST_ASSERT_EQUAL_INT(33, s.throttle);
  TEST_ASSERT_EQUAL_DOUBLE(200.0, s.setpoint_L);
  TEST_ASSERT_TRUE(s.emergency_stop);
}

// --------------------------------------------------------- rijbeslissing
void test_decide_manual_drives_openloop(void) {
  ControlState s;           // mode 0, geen noodstop
  DriveDecision d = control_state_decide_drive(s, false);

  TEST_ASSERT_EQUAL_INT((int)DriveAction::OpenLoop, (int)d.action);
  TEST_ASSERT_FALSE(d.clear_estop);
}

void test_decide_auto_drives_pid(void) {
  ControlState s;
  s.mode = 1;
  DriveDecision d = control_state_decide_drive(s, false);

  TEST_ASSERT_EQUAL_INT((int)DriveAction::Pid, (int)d.action);
  TEST_ASSERT_FALSE(d.clear_estop);
}

void test_decide_estop_blocks_drive(void) {
  ControlState s;
  s.mode = 1;
  s.emergency_stop = true;

  DriveDecision d = control_state_decide_drive(s, false);

  // Actief noodstop: geen motoractie, en niet stilzwijgend wissen.
  TEST_ASSERT_EQUAL_INT((int)DriveAction::None, (int)d.action);
  TEST_ASSERT_FALSE(d.clear_estop);
}

void test_decide_mode2_clears_estop_without_driving(void) {
  ControlState s;
  s.mode = 2;
  s.emergency_stop = true;

  DriveDecision d = control_state_decide_drive(s, false);

  TEST_ASSERT_TRUE(d.clear_estop);
  // Wissen start de motoren NIET automatisch: wachten op een rijcommando.
  TEST_ASSERT_EQUAL_INT((int)DriveAction::None, (int)d.action);
}

void test_decide_estop_clear_flag_without_driving(void) {
  ControlState s;
  s.mode = 1;
  s.emergency_stop = true;

  DriveDecision d = control_state_decide_drive(s, true);   // {"E":true}

  TEST_ASSERT_TRUE(d.clear_estop);
  TEST_ASSERT_EQUAL_INT((int)DriveAction::None, (int)d.action);
}

void test_decide_unknown_mode_does_nothing(void) {
  ControlState s;
  s.mode = 3;

  DriveDecision d = control_state_decide_drive(s, false);

  TEST_ASSERT_EQUAL_INT((int)DriveAction::None, (int)d.action);
  TEST_ASSERT_FALSE(d.clear_estop);
}

// -------------------------------------------------------------- setpoints
void test_setpoint_clamps_to_max_speed(void) {
  ControlState s;
  s = control_state_apply_setpoint(s, 999.0, -999.0, MAX_SPEED_MM_S);

  TEST_ASSERT_EQUAL_DOUBLE(MAX_SPEED_MM_S, s.setpoint_L);
  TEST_ASSERT_EQUAL_DOUBLE(-MAX_SPEED_MM_S, s.setpoint_R);
}

void test_setpoint_keeps_fractional_double(void) {
  // Exacte 64-bit waarde: een verscheurde read zou hier zichtbaar worden.
  ControlState s;
  s = control_state_apply_setpoint(s, 123.4567890123, -0.000123456789, MAX_SPEED_MM_S);

  TEST_ASSERT_EQUAL_DOUBLE(123.4567890123, s.setpoint_L);
  TEST_ASSERT_EQUAL_DOUBLE(-0.000123456789, s.setpoint_R);
}

void test_setpoint_keeps_estop_and_last_cmd(void) {
  ControlState s;
  s.emergency_stop = true;
  s.last_cmd_ms = 4711;

  s = control_state_apply_setpoint(s, 10.0, 10.0, MAX_SPEED_MM_S);

  TEST_ASSERT_TRUE(s.emergency_stop);
  TEST_ASSERT_EQUAL_UINT32(4711, s.last_cmd_ms);
}

// ------------------------------------------------------------- noodstop
void test_set_estop_both_ways(void) {
  ControlState s;
  s = control_state_set_estop(s, true);
  TEST_ASSERT_TRUE(s.emergency_stop);

  s = control_state_set_estop(s, false);
  TEST_ASSERT_FALSE(s.emergency_stop);
}

// ------------------------------------------------------- snapshot-kopie
void test_snapshot_copy_is_independent(void) {
  ControlState published;
  published.setpoint_L = 123.4567890123;
  published.setpoint_R = -98.7654321;
  published.emergency_stop = true;
  published.last_cmd_ms = 42;

  // state.cpp kopieert precies zo onder de portMUX.
  ControlState snapshot = published;

  published.setpoint_L = 0.0;
  published.emergency_stop = false;

  TEST_ASSERT_EQUAL_DOUBLE(123.4567890123, snapshot.setpoint_L);
  TEST_ASSERT_EQUAL_DOUBLE(-98.7654321, snapshot.setpoint_R);
  TEST_ASSERT_TRUE(snapshot.emergency_stop);
  TEST_ASSERT_EQUAL_UINT32(42, snapshot.last_cmd_ms);
}

void test_memcpy_snapshot_matches_struct_copy(void) {
  ControlState published;
  published.throttle = -100;
  published.mode = 1;
  published.setpoint_L = 350.0;
  published.setpoint_R = -350.0;
  published.emergency_stop = true;
  published.last_cmd_ms = 9001;

  ControlState snapshot;
  std::memcpy(&snapshot, &published, sizeof(snapshot));

  TEST_ASSERT_EQUAL_INT(published.throttle, snapshot.throttle);
  TEST_ASSERT_EQUAL_INT(published.mode, snapshot.mode);
  TEST_ASSERT_EQUAL_DOUBLE(published.setpoint_L, snapshot.setpoint_L);
  TEST_ASSERT_EQUAL_DOUBLE(published.setpoint_R, snapshot.setpoint_R);
  TEST_ASSERT_EQUAL_INT(published.emergency_stop, snapshot.emergency_stop);
  TEST_ASSERT_EQUAL_UINT32(published.last_cmd_ms, snapshot.last_cmd_ms);
}

int main(int, char**) {
  UNITY_BEGIN();

  RUN_TEST(test_command_fields_store_raw_values);
  RUN_TEST(test_command_fields_do_not_touch_last_cmd_or_estop);
  RUN_TEST(test_command_fields_keep_setpoints);
  RUN_TEST(test_touch_last_cmd_only_updates_time);

  RUN_TEST(test_decide_manual_drives_openloop);
  RUN_TEST(test_decide_auto_drives_pid);
  RUN_TEST(test_decide_estop_blocks_drive);
  RUN_TEST(test_decide_mode2_clears_estop_without_driving);
  RUN_TEST(test_decide_estop_clear_flag_without_driving);
  RUN_TEST(test_decide_unknown_mode_does_nothing);

  RUN_TEST(test_setpoint_clamps_to_max_speed);
  RUN_TEST(test_setpoint_keeps_fractional_double);
  RUN_TEST(test_setpoint_keeps_estop_and_last_cmd);

  RUN_TEST(test_set_estop_both_ways);

  RUN_TEST(test_snapshot_copy_is_independent);
  RUN_TEST(test_memcpy_snapshot_matches_struct_copy);

  return UNITY_END();
}
