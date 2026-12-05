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
 *   - setpoints en PID-uitgave begrenzen/exact (64-bit) bewaren,
 *   - de snapshot-kopie en de read-modify-write BINNEN de lock gebeuren,
 *     getest met een nep-lock die de kritieke sectie meet (mutatie-gevoelig).
 */

#include <unity.h>
#include <cstdint>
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

// --------------------------------- noodstop niveau-getriggerd (issue #62)
void test_estop_level_triggered_disables_enabled_motor(void) {
  ControlState s;
  s = control_state_set_estop(s, true);

  // Noodstop actief en de motor staat aan -> Core 0 moet hem uitzetten.
  TEST_ASSERT_TRUE(estop_should_disable_motor(s, true));
}

void test_estop_after_snapshot_stops_within_one_core0_cycle(void) {
  // Race uit #62: Core 1 neemt een snapshot terwijl de noodstop nog vrij is,
  // Core 0 zet daarna de noodstop, en Core 1 zet vervolgens de motor aan.
  ControlState core1_snapshot;                       // genomen vóór de e-stop
  TEST_ASSERT_FALSE(core1_snapshot.emergency_stop);

  ControlState shared = control_state_set_estop(core1_snapshot, true);
  bool motor_enabled = true;                         // Core 1: motor_enable(true)

  // De eerstvolgende Core-0-cyclus leest vers en dwingt de stop af; geen
  // 500 ms-venster tot de safety-timeout.
  TEST_ASSERT_TRUE(estop_should_disable_motor(shared, motor_enabled));

  // Zodra de motor uit is, blijft de afdwinging rustig (geen blijvende actie).
  motor_enabled = false;
  TEST_ASSERT_FALSE(estop_should_disable_motor(shared, motor_enabled));
}

void test_estop_leaves_already_disabled_motor_alone(void) {
  ControlState s;
  s = control_state_set_estop(s, true);

  // Motor al uit -> niets te doen.
  TEST_ASSERT_FALSE(estop_should_disable_motor(s, false));
}

void test_no_estop_does_not_disable_enabled_motor(void) {
  ControlState s;                                    // geen noodstop
  TEST_ASSERT_FALSE(estop_should_disable_motor(s, true));
}

void test_clearing_estop_releases_level_enforcement(void) {
  // Semantiek van het wissen (M:2/E) blijft ongewijzigd: wissen heft de
  // afdwinging op, maar start de motor niet automatisch (zie decide_drive).
  ControlState s;
  s = control_state_set_estop(s, true);
  TEST_ASSERT_TRUE(estop_should_disable_motor(s, true));

  s = control_state_set_estop(s, false);
  TEST_ASSERT_FALSE(estop_should_disable_motor(s, true));
}

// --------------------------------------------------------------- PID-uitgave
void test_set_pid_output_stores_exact_doubles(void) {
  // 64-bit waarden: een verscheurde of afgeronde waarde wordt hier zichtbaar.
  ControlState s;
  s = control_state_set_pid_output(s, 123.4567890123, -0.000123456789);

  TEST_ASSERT_EQUAL_DOUBLE(123.4567890123, s.pid_output_L);
  TEST_ASSERT_EQUAL_DOUBLE(-0.000123456789, s.pid_output_R);
}

void test_set_pid_output_keeps_other_state(void) {
  // De PID-uitgave publiceren mag commando/setpoint/noodstop/timeout niet raken.
  ControlState s;
  s.throttle = -40;
  s.steer = 12;
  s.mode = 1;
  s.timestamp = 555;
  s.setpoint_L = 100.0;
  s.setpoint_R = -100.0;
  s.emergency_stop = true;
  s.last_cmd_ms = 8080;

  s = control_state_set_pid_output(s, 5.5, -6.5);

  TEST_ASSERT_EQUAL_DOUBLE(5.5, s.pid_output_L);
  TEST_ASSERT_EQUAL_DOUBLE(-6.5, s.pid_output_R);
  TEST_ASSERT_EQUAL_INT(-40, s.throttle);
  TEST_ASSERT_EQUAL_INT(12, s.steer);
  TEST_ASSERT_EQUAL_INT(1, s.mode);
  TEST_ASSERT_EQUAL_UINT32(555, s.timestamp);
  TEST_ASSERT_EQUAL_DOUBLE(100.0, s.setpoint_L);
  TEST_ASSERT_EQUAL_DOUBLE(-100.0, s.setpoint_R);
  TEST_ASSERT_TRUE(s.emergency_stop);
  TEST_ASSERT_EQUAL_UINT32(8080, s.last_cmd_ms);
}

// ------------------------------------------- kritieke sectie (nep-lock)
// De echte lock is een portMUX (state.cpp) en compileert niet native. Daarom
// testen we hier de LockedState-store die state.cpp gebruikt, met een nep-lock
// die precies bijhoudt of de kopie/mutatie BINNEN de sectie valt. Dit vervangt
// de oude tests die alleen een C++-structkopie/memcpy testten en groen bleven
// als de snapshot buiten de sectie stond.
struct ProbeLock {
  static int depth;
  static int entries;
  static int max_depth;
  static int copies_in_lock;
  static int assigns_in_lock;
  static int fn_calls_in_lock;
  static int fn_calls_outside_lock;
  static bool nested;

  static void reset() {
    depth = entries = max_depth = 0;
    copies_in_lock = assigns_in_lock = 0;
    fn_calls_in_lock = fn_calls_outside_lock = 0;
    nested = false;
  }

  void lock() {
    if (depth > 0) nested = true;   // enter -> enter is verboden
    ++depth;
    if (depth > max_depth) max_depth = depth;
    ++entries;
  }
  void unlock() { --depth; }
};

int ProbeLock::depth = 0;
int ProbeLock::entries = 0;
int ProbeLock::max_depth = 0;
int ProbeLock::copies_in_lock = 0;
int ProbeLock::assigns_in_lock = 0;
int ProbeLock::fn_calls_in_lock = 0;
int ProbeLock::fn_calls_outside_lock = 0;
bool ProbeLock::nested = false;

struct ProbeState {
  int value = 0;
  ProbeState() = default;
  explicit ProbeState(int v) : value(v) {}
  ProbeState(const ProbeState& other) : value(other.value) {
    if (ProbeLock::depth > 0) ++ProbeLock::copies_in_lock;
  }
  ProbeState& operator=(const ProbeState& other) {
    value = other.value;
    if (ProbeLock::depth > 0) ++ProbeLock::assigns_in_lock;
    return *this;
  }
};

void test_locked_snapshot_copies_inside_lock(void) {
  ProbeLock::reset();
  LockedState<ProbeState, ProbeLock> store;
  store.update([](const ProbeState&) { return ProbeState(42); });
  ProbeLock::reset();   // alleen de snapshot hieronder meten

  ProbeState snap = store.snapshot();

  TEST_ASSERT_EQUAL_INT(42, snap.value);
  // De kopie van de state moet onder de lock vallen; buiten de sectie = 0.
  TEST_ASSERT_EQUAL_INT(1, ProbeLock::copies_in_lock);
  TEST_ASSERT_EQUAL_INT(1, ProbeLock::entries);
  TEST_ASSERT_EQUAL_INT(0, ProbeLock::depth);
  TEST_ASSERT_FALSE(ProbeLock::nested);
}

void test_locked_update_read_modify_write_inside_lock(void) {
  ProbeLock::reset();
  LockedState<ProbeState, ProbeLock> store;

  store.update([](const ProbeState& s) {
    if (ProbeLock::depth > 0) ++ProbeLock::fn_calls_in_lock;
    else ++ProbeLock::fn_calls_outside_lock;
    return ProbeState(s.value + 7);
  });

  // De mutatie (fn + toewijzing) moet binnen de sectie vallen.
  TEST_ASSERT_EQUAL_INT(1, ProbeLock::fn_calls_in_lock);
  TEST_ASSERT_EQUAL_INT(0, ProbeLock::fn_calls_outside_lock);
  TEST_ASSERT_EQUAL_INT(1, ProbeLock::assigns_in_lock);
  TEST_ASSERT_EQUAL_INT(1, ProbeLock::entries);
  TEST_ASSERT_EQUAL_INT(1, ProbeLock::max_depth);
  TEST_ASSERT_EQUAL_INT(0, ProbeLock::depth);
  TEST_ASSERT_FALSE(ProbeLock::nested);
}

void test_locked_store_never_nests_or_leaks_lock(void) {
  ProbeLock::reset();
  LockedState<ProbeState, ProbeLock> store;

  store.update([](const ProbeState& s) { return ProbeState(s.value + 1); });
  ProbeState a = store.snapshot();
  ProbeState b = store.snapshot();

  TEST_ASSERT_EQUAL_INT(1, a.value);
  TEST_ASSERT_EQUAL_INT(1, b.value);
  // Elke operatie opent precies één keer de lock (geen enter -> enter) en
  // sluit hem weer; max_depth blijft dus 1.
  TEST_ASSERT_EQUAL_INT(3, ProbeLock::entries);
  TEST_ASSERT_EQUAL_INT(1, ProbeLock::max_depth);
  TEST_ASSERT_EQUAL_INT(0, ProbeLock::depth);
  TEST_ASSERT_FALSE(ProbeLock::nested);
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

  RUN_TEST(test_estop_level_triggered_disables_enabled_motor);
  RUN_TEST(test_estop_after_snapshot_stops_within_one_core0_cycle);
  RUN_TEST(test_estop_leaves_already_disabled_motor_alone);
  RUN_TEST(test_no_estop_does_not_disable_enabled_motor);
  RUN_TEST(test_clearing_estop_releases_level_enforcement);

  RUN_TEST(test_set_pid_output_stores_exact_doubles);
  RUN_TEST(test_set_pid_output_keeps_other_state);

  RUN_TEST(test_locked_snapshot_copies_inside_lock);
  RUN_TEST(test_locked_update_read_modify_write_inside_lock);
  RUN_TEST(test_locked_store_never_nests_or_leaks_lock);

  return UNITY_END();
}
