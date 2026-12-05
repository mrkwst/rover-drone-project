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
 *   - een hartslag laat mode/commando/setpoints ongemoeid (#63),
 *   - de safety-timeout alleen expliciet verversen,
 *   - de rijbeslissing (manual/auto/noodstop/wissen),
 *   - setpoints en PID-uitgave begrenzen/exact (64-bit) bewaren,
 *   - de snapshot-kopie en de read-modify-write BINNEN de lock gebeuren,
 *     getest met een nep-lock die de kritieke sectie meet (mutatie-gevoelig).
 */

#include <unity.h>
#include <ArduinoJson.h>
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

// Boots de volgorde van handle_ws_command() na: JSON parsen en de pure
// toestandsovergang toepassen. Zonder hartslag-gate zou {"hb":1} hier een
// impliciet T=0/S=0/M=0 opleveren en de auto-modus beëindigen (#63).
static ControlState apply_drive_message(ControlState s, const char* json,
                                        uint32_t now_ms = 5000) {
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, json);
  TEST_ASSERT_FALSE_MESSAGE(err, "test-JSON moet geldig zijn");
  return control_state_apply_drive_message(s, doc.as<JsonVariantConst>(), now_ms);
}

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

// ------------------------------------- hartslag vs. rijcommando (issue #63)
void test_heartbeat_keeps_mode_and_current_command(void) {
  ControlState s;
  s.mode = 1;              // auto/PID
  s.throttle = 42;
  s.steer = -7;
  s.timestamp = 123;
  s.setpoint_L = 150.0;
  s.setpoint_R = -140.0;

  s = apply_drive_message(s, "{\"hb\":1}");

  // Keepalive mag géén impliciet T=0/S=0/M=0 worden: auto blijft auto.
  TEST_ASSERT_EQUAL_INT(1, s.mode);
  TEST_ASSERT_EQUAL_INT(42, s.throttle);
  TEST_ASSERT_EQUAL_INT(-7, s.steer);
  TEST_ASSERT_EQUAL_UINT32(123, s.timestamp);
  TEST_ASSERT_EQUAL_DOUBLE(150.0, s.setpoint_L);
  TEST_ASSERT_EQUAL_DOUBLE(-140.0, s.setpoint_R);
}

void test_heartbeat_bool_keeps_mode(void) {
  ControlState s;
  s.mode = 1;

  s = apply_drive_message(s, "{\"hb\":true}");

  TEST_ASSERT_EQUAL_INT(1, s.mode);
}

// Een bericht met `hb` is in zijn geheel keepalive: T/S/M/t worden genegeerd,
// ook als ze zijn meegestuurd. De motortimeout wordt hier bewust niet
// ververst (dat doet handle_ws_command() alleen voor echte rijcommando's).
void test_heartbeat_wins_over_drive_fields(void) {
  ControlState s;
  s.mode = 1;              // auto/PID
  s.throttle = 42;
  s.steer = -7;
  s.timestamp = 123;
  s.setpoint_L = 150.0;
  s.setpoint_R = -140.0;

  s = apply_drive_message(s, "{\"hb\":1,\"T\":50,\"S\":5,\"M\":0,\"t\":99}");

  TEST_ASSERT_EQUAL_INT(1, s.mode);
  TEST_ASSERT_EQUAL_INT(42, s.throttle);
  TEST_ASSERT_EQUAL_INT(-7, s.steer);
  TEST_ASSERT_EQUAL_UINT32(123, s.timestamp);
  TEST_ASSERT_EQUAL_DOUBLE(150.0, s.setpoint_L);
  TEST_ASSERT_EQUAL_DOUBLE(-140.0, s.setpoint_R);
}

void test_drive_command_sets_mode_and_fields(void) {
  ControlState s;
  s.mode = 1;              // eerst auto

  s = apply_drive_message(s, "{\"T\":60,\"S\":5,\"M\":0,\"t\":777}");

  // Een echt rijcommando wijzigt de mode wél zoals bedoeld.
  TEST_ASSERT_EQUAL_INT(0, s.mode);
  TEST_ASSERT_EQUAL_INT(60, s.throttle);
  TEST_ASSERT_EQUAL_INT(5, s.steer);
  TEST_ASSERT_EQUAL_UINT32(777, s.timestamp);
}

void test_drive_command_without_timestamp_uses_now(void) {
  ControlState s;

  s = apply_drive_message(s, "{\"M\":1}", 4242);

  TEST_ASSERT_EQUAL_INT(1, s.mode);
  TEST_ASSERT_EQUAL_UINT32(4242, s.timestamp);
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

// ------------------------------------- ramp/step-testcommando (#67)
// Het testpad mag NOOIT zelf de noodstop wissen of de motor starten. Een
// actieve e-stop blokkeert {"ramp":1}/{"step":N}; eerst bewust M:2/E sturen.
void test_decide_test_drive_blocked_by_estop(void) {
  ControlState s;
  s.mode = 1;
  s.emergency_stop = true;

  TestDriveDecision d = control_state_decide_test_drive(s);

  TEST_ASSERT_FALSE(d.allowed);
  TEST_ASSERT_TRUE(d.blocked_by_estop);
}

void test_decide_test_drive_never_clears_estop(void) {
  ControlState s;
  s.mode = 0;
  s.emergency_stop = true;

  // Ook als het testcommando in dezelfde richting als M:1 komt: de pure
  // beslissing laat de e-stop staan en geeft geen motoractie vrij.
  TestDriveDecision d = control_state_decide_test_drive(s);

  TEST_ASSERT_FALSE(d.allowed);
  TEST_ASSERT_TRUE(d.blocked_by_estop);
  // De functie is puur: de invoer (en dus de gedeelde state) blijft ongewijzigd.
  TEST_ASSERT_TRUE(s.emergency_stop);
}

void test_decide_test_drive_allowed_without_estop(void) {
  ControlState s;           // mode 0, geen noodstop
  TestDriveDecision d = control_state_decide_test_drive(s);

  // Het testpad schakelt naar PID (mode 1); zonder e-stop is dat toegestaan
  // via dezelfde control_state_decide_drive()-beslissing.
  TEST_ASSERT_TRUE(d.allowed);
  TEST_ASSERT_FALSE(d.blocked_by_estop);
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
// LET OP: dit is een **model** van de motorsturing/koppeling, GEEN
// compile-time verbinding met `main.cpp`. Deze test includeert alleen
// `control_logic.h`/`pinout.h`; de aanroep in `main.cpp` weghalen laat elke
// native test groen. De echte aanroep is alleen door review gedekt.
//
// Model van de motorsturing: `enabled` en STBY zijn LOSSE schrijfacties, net als
// in motor_enable(). Daardoor kan een preemptie er precies tussen vallen.
struct FakeMotor {
  bool enabled = false;
  bool stby = false;
  int pwm = 0;
};

static void fake_motor_enable(FakeMotor& m, bool en) {
  m.enabled = en;
  m.stby = en;
  if (!en) m.pwm = 0;
}

// De Core-0-tick voert de pure beslissing onvoorwaardelijk uit. Dit is een
// **model** van de koppeling in main.cpp (bij Disable volgt motor_enable(false)),
// geen compile-time verbinding: main.cpp wordt natief niet gecompileerd.
static void fake_core0_tick(FakeMotor& m, const ControlState& s) {
  if (core0_estop_action(s) == Core0MotorAction::Disable) {
    fake_motor_enable(m, false);
  }
}

void test_core0_estop_action_disables_on_active_estop(void) {
  ControlState s;
  s = control_state_set_estop(s, true);

  // Onvoorwaardelijk: geen motor.enabled-argument meer nodig.
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Core0MotorAction::Disable),
                        static_cast<int>(core0_estop_action(s)));
}

void test_core0_estop_action_none_when_estop_inactive(void) {
  ControlState s;                                    // geen noodstop
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Core0MotorAction::None),
                        static_cast<int>(core0_estop_action(s)));
}

void test_core0_estop_action_is_idempotent(void) {
  ControlState s;
  s = control_state_set_estop(s, true);

  // Herhaald aanroepen blijft Disable; de motor is inmiddels al uit.
  for (int i = 0; i < 3; ++i) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Core0MotorAction::Disable),
                          static_cast<int>(core0_estop_action(s)));
  }
}

void test_clearing_estop_releases_enforcement(void) {
  // Semantiek van het wissen (M:2/E) blijft ongewijzigd: wissen heft de
  // afdwinging op, maar start de motor niet automatisch (zie decide_drive).
  ControlState s;
  s = control_state_set_estop(s, true);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Core0MotorAction::Disable),
                        static_cast<int>(core0_estop_action(s)));

  s = control_state_set_estop(s, false);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Core0MotorAction::None),
                        static_cast<int>(core0_estop_action(s)));
}

void test_model_interleaving_stale_core1_snapshot_is_undone_by_next_core0_tick(void) {
  FakeMotor m;
  ControlState core1_snapshot;                       // genomen vóór de e-stop
  TEST_ASSERT_FALSE(core1_snapshot.emergency_stop);

  // Core 1 zet de motor aan op basis van zijn (stale) snapshot.
  fake_motor_enable(m, true);
  TEST_ASSERT_TRUE(m.enabled);
  TEST_ASSERT_TRUE(m.stby);

  // Core 0 zet de noodstop en draait zijn tick: motor uit.
  ControlState shared = control_state_set_estop(core1_snapshot, true);
  fake_core0_tick(m, shared);
  TEST_ASSERT_FALSE(m.enabled);
  TEST_ASSERT_FALSE(m.stby);
  TEST_ASSERT_EQUAL_INT(0, m.pwm);

  // Core 1 schrijft daarna alsnog STBY HIGH + PWM (te late schrijf).
  m.stby = true;
  m.pwm = 100;
  TEST_ASSERT_TRUE(m.stby);                          // tussenstand: gevaarlijk

  // De volgende Core-0-tick draait dat terug, ongeacht `enabled`.
  fake_core0_tick(m, shared);
  TEST_ASSERT_FALSE(m.enabled);
  TEST_ASSERT_FALSE(m.stby);
  TEST_ASSERT_EQUAL_INT(0, m.pwm);
}

void test_model_interleaving_preempted_enable_is_undone_by_next_core0_tick(void) {
  FakeMotor m;
  ControlState shared = control_state_set_estop(ControlState{}, true);

  // Core 1 in motor_enable(true): enabled = true, dan PREEMPTIE vóór STBY HIGH.
  m.enabled = true;
  TEST_ASSERT_FALSE(m.stby);

  // Core 0 tick: motor uit (enabled=false, STBY LOW, PWM 0).
  fake_core0_tick(m, shared);
  TEST_ASSERT_FALSE(m.enabled);
  TEST_ASSERT_FALSE(m.stby);

  // Core 1 hervat: STBY HIGH + motor_drive*() -> PWM != 0. `enabled` blijft
  // false, dus een gate op motor.enabled zou hier blind zijn.
  m.stby = true;
  m.pwm = 70;
  TEST_ASSERT_FALSE(m.enabled);
  TEST_ASSERT_TRUE(m.stby);
  TEST_ASSERT_EQUAL_INT(70, m.pwm);

  // Volgende Core-0-tick: onvoorwaardelijk uit.
  fake_core0_tick(m, shared);
  TEST_ASSERT_FALSE(m.enabled);
  TEST_ASSERT_FALSE(m.stby);
  TEST_ASSERT_EQUAL_INT(0, m.pwm);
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
  RUN_TEST(test_heartbeat_keeps_mode_and_current_command);
  RUN_TEST(test_heartbeat_bool_keeps_mode);
  RUN_TEST(test_heartbeat_wins_over_drive_fields);
  RUN_TEST(test_drive_command_sets_mode_and_fields);
  RUN_TEST(test_drive_command_without_timestamp_uses_now);
  RUN_TEST(test_touch_last_cmd_only_updates_time);

  RUN_TEST(test_decide_manual_drives_openloop);
  RUN_TEST(test_decide_auto_drives_pid);
  RUN_TEST(test_decide_estop_blocks_drive);
  RUN_TEST(test_decide_mode2_clears_estop_without_driving);
  RUN_TEST(test_decide_estop_clear_flag_without_driving);
  RUN_TEST(test_decide_unknown_mode_does_nothing);

  RUN_TEST(test_decide_test_drive_blocked_by_estop);
  RUN_TEST(test_decide_test_drive_never_clears_estop);
  RUN_TEST(test_decide_test_drive_allowed_without_estop);

  RUN_TEST(test_setpoint_clamps_to_max_speed);
  RUN_TEST(test_setpoint_keeps_fractional_double);
  RUN_TEST(test_setpoint_keeps_estop_and_last_cmd);

  RUN_TEST(test_set_estop_both_ways);

  RUN_TEST(test_core0_estop_action_disables_on_active_estop);
  RUN_TEST(test_core0_estop_action_none_when_estop_inactive);
  RUN_TEST(test_core0_estop_action_is_idempotent);
  RUN_TEST(test_clearing_estop_releases_enforcement);
  RUN_TEST(test_model_interleaving_stale_core1_snapshot_is_undone_by_next_core0_tick);
  RUN_TEST(test_model_interleaving_preempted_enable_is_undone_by_next_core0_tick);

  RUN_TEST(test_set_pid_output_stores_exact_doubles);
  RUN_TEST(test_set_pid_output_keeps_other_state);

  RUN_TEST(test_locked_snapshot_copies_inside_lock);
  RUN_TEST(test_locked_update_read_modify_write_inside_lock);
  RUN_TEST(test_locked_store_never_nests_or_leaks_lock);

  return UNITY_END();
}
