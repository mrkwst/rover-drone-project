/**
 * test_main.cpp - Native tests voor batterij-feed-forward op PWM (issue #34)
 * ===========================================================================
 *
 * Draaien ZONDER hardware:  `pio test -e native`
 *
 * Twee soorten tests:
 *
 * 1. Pure logica uit control_logic.h:
 *      duty_ff = (setpoint / MAX_SPEED_MM_S) * MOTOR_MAX_DUTY * (BAT_NOMINAL / v_bat)
 *    + de spannings-bewuste simulator (snelheid ∝ duty × v_bat).
 *
 * 2. ACCEPTATIE (issue #34), end-to-end in simulatie met de ECHTE PID_v1:
 *    - In simulatie: bij een dalende v_bat blijft de gemeten snelheid gelijk.
 *    - Minder integraal-activiteit bij een setpoint-stap.
 *
 * De closed-loop-test hieronder bootst de volgorde uit control.cpp na
 * (update_sim_motor -> speed -> pid.Compute -> apply_pid_output) met een
 * nep-klok voor PID_v1's millis(), zonder Arduino-hardware.
 */

#include <unity.h>
#include <math.h>
#include "control_logic.h"
#include "pinout.h"
#include <PID_v1.h>

// ------------------------------------------------- nep-klok voor PID_v1
static unsigned long fake_millis = 0;
unsigned long millis() { return fake_millis; }

void setUp(void) {}
void tearDown(void) {}

// Simulator-parameters, gelijk aan control.cpp (issue #23 + #34)
static const float SIM_MAX_MM_S = MAX_SPEED_MM_S;   // == SIM_MAX_MM_S in control.cpp (issue #34)
static const float SIM_TAU      = 0.40f;    // SIM_TAU_L
static const float PID_KP       = 1.0f;     // PID_KP  (state.cpp)
static const float PID_KI       = 0.6f;     // PID_KI
static const float PID_KD       = 0.01f;    // PID_KD

// ==================================================== 1. BAT_NOMINAL
void test_bat_nominal_constant_is_7v4(void) {
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 7.4f, BAT_NOMINAL);
}

// ==================================================== 2. duty_ff formula
void test_ff_zero_setpoint_gives_zero(void) {
  TEST_ASSERT_EQUAL_DOUBLE(0.0, battery_feedforward_duty(0.0f, BAT_NOMINAL));
  TEST_ASSERT_EQUAL_DOUBLE(0.0, battery_feedforward_duty(0.0f, 8.4f));
  TEST_ASSERT_EQUAL_DOUBLE(0.0, battery_feedforward_duty(0.0f, 6.6f));
}

void test_ff_at_nominal_voltage_is_duty_for_setpoint(void) {
  // setpoint == MAX_SPEED, v_bat == BAT_NOMINAL -> volledige duty
  TEST_ASSERT_FLOAT_WITHIN(0.01f, MOTOR_MAX_DUTY,
                           battery_feedforward_duty(MAX_SPEED_MM_S, BAT_NOMINAL));
  // halve snelheid -> halve duty
  TEST_ASSERT_FLOAT_WITHIN(0.01f, MOTOR_MAX_DUTY / 2.0f,
                           battery_feedforward_duty(MAX_SPEED_MM_S / 2.0f, BAT_NOMINAL));
}

void test_ff_lower_voltage_gives_higher_duty(void) {
  // spanning -10% -> duty_ff / 0.9  (factor BAT_NOMINAL / v_bat)
  float at_nom = battery_feedforward_duty(100.0f, BAT_NOMINAL);
  float at_low = battery_feedforward_duty(100.0f, BAT_NOMINAL * 0.9f);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, at_nom / 0.9f, at_low);
}

void test_ff_full_battery_gives_lower_duty(void) {
  float at_nom  = battery_feedforward_duty(100.0f, BAT_NOMINAL);
  float at_full = battery_feedforward_duty(100.0f, 8.4f);
  TEST_ASSERT_TRUE(at_full < at_nom);
  // BAT_NOMINAL / 8.4V
  TEST_ASSERT_FLOAT_WITHIN(0.05f, at_nom * (BAT_NOMINAL / 8.4f), at_full);
}

void test_ff_sign_follows_setpoint(void) {
  TEST_ASSERT_TRUE(battery_feedforward_duty( 100.0f, BAT_NOMINAL) > 0.0f);
  TEST_ASSERT_TRUE(battery_feedforward_duty(-100.0f, BAT_NOMINAL) < 0.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.01f,
                           battery_feedforward_duty(100.0f, BAT_NOMINAL),
                           -battery_feedforward_duty(-100.0f, BAT_NOMINAL));
}

void test_ff_invalid_voltage_gives_no_feedforward(void) {
  // Geen geldige accu-meting -> geen feed-forward; val terug op PID.
  // (Voorkomt delen door nul; de accu-noodstop regelt de veiligheid.)
  TEST_ASSERT_EQUAL_DOUBLE(0.0, battery_feedforward_duty(100.0f, 0.0f));
  TEST_ASSERT_EQUAL_DOUBLE(0.0, battery_feedforward_duty(100.0f, -7.4f));
  float nan_v = NAN;
  TEST_ASSERT_EQUAL_DOUBLE(0.0, battery_feedforward_duty(100.0f, nan_v));
}

// ==================================================== 3. totale duty = pid + duty_ff
void test_total_duty_adds_pid_residual_to_feedforward(void) {
  // v_bat == BAT_NOMINAL, setpoint==MAX -> ff = MOTOR_MAX_DUTY; +residu
  int d = duty_with_feedforward(10.0f, MAX_SPEED_MM_S, BAT_NOMINAL, MOTOR_MAX_DUTY);
  TEST_ASSERT_EQUAL_INT(MOTOR_MAX_DUTY, d);   // begrensd op +MOTOR_MAX_DUTY
}

void test_total_duty_residual_correction(void) {
  // halve snelheid-setpoint -> ff = MOTOR_MAX/2; restfout +20 -> total
  int d = duty_with_feedforward(20.0f, MAX_SPEED_MM_S / 2.0f, BAT_NOMINAL, MOTOR_MAX_DUTY);
  TEST_ASSERT_EQUAL_INT(MOTOR_MAX_DUTY / 2 + 20, d);
}

void test_total_duty_clamps_at_motor_max(void) {
  TEST_ASSERT_EQUAL_INT( MOTOR_MAX_DUTY, duty_with_feedforward( 9999.0f, MAX_SPEED_MM_S, BAT_NOMINAL, MOTOR_MAX_DUTY));
  TEST_ASSERT_EQUAL_INT(-MOTOR_MAX_DUTY, duty_with_feedforward(-9999.0f, -MAX_SPEED_MM_S, BAT_NOMINAL, MOTOR_MAX_DUTY));
}

void test_total_duty_invalid_voltage_is_pid_only(void) {
  int d = duty_with_feedforward(50.0f, MAX_SPEED_MM_S, 0.0f, MOTOR_MAX_DUTY);
  TEST_ASSERT_EQUAL_INT(50, d);
}

// ==================================================== 4. spannings-bewuste simulator
void test_sim_speed_scales_with_applied_duty(void) {
  float half = sim_target_speed_mm_s(MOTOR_MAX_DUTY / 2, MOTOR_MAX_DUTY, BAT_NOMINAL, SIM_MAX_MM_S, BAT_NOMINAL);
  float full = sim_target_speed_mm_s(MOTOR_MAX_DUTY,     MOTOR_MAX_DUTY, BAT_NOMINAL, SIM_MAX_MM_S, BAT_NOMINAL);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, full / 2.0f, half);
}

void test_sim_speed_scales_with_voltage(void) {
  // snelheid ∝ duty × v_bat (zonder compensatie)
  float at_nom = sim_target_speed_mm_s(MOTOR_MAX_DUTY / 2, MOTOR_MAX_DUTY, BAT_NOMINAL, SIM_MAX_MM_S, BAT_NOMINAL);
  float at_low = sim_target_speed_mm_s(MOTOR_MAX_DUTY / 2, MOTOR_MAX_DUTY, BAT_NOMINAL * 0.9f, SIM_MAX_MM_S, BAT_NOMINAL);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, at_nom * 0.9f, at_low);
}

void test_sim_applied_duty_zero_in_manual_mode(void) {
  // handmatige modus -> geen PID-uitgave, geen (verse) setpoint, GEEN feed-forward
  TEST_ASSERT_EQUAL_INT(0, sim_applied_duty(100.0f, MAX_SPEED_MM_S, BAT_NOMINAL, MOTOR_MAX_DUTY, false));
  // AUTO -> zelfde als duty_with_feedforward
  TEST_ASSERT_EQUAL_INT(duty_with_feedforward(100.0f, MAX_SPEED_MM_S, BAT_NOMINAL, MOTOR_MAX_DUTY),
                        sim_applied_duty(100.0f, MAX_SPEED_MM_S, BAT_NOMINAL, MOTOR_MAX_DUTY, true));
}

void test_sim_nominal_full_duty_gives_sim_max(void) {
  float v = sim_target_speed_mm_s(MOTOR_MAX_DUTY, MOTOR_MAX_DUTY, BAT_NOMINAL, SIM_MAX_MM_S, BAT_NOMINAL);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, SIM_MAX_MM_S, v);
}

// ==================================================== 5. ACCEPTATIE: feed-forward + spanning
// Pure bewijs: in het sim-model valt de v_bat-factor tegen de 1/v_bat-feed-forward weg.

void test_ff_cancels_voltage_in_sim(void) {
  // constant in de steady state -> dit is acceptatie-criterium 1, pure vorm
  const float setpoint = 200.0f;
  float speed_at_nominal = 0.0f;
  for (int i = 0; i <= 20; i++) {
    float v_bat = 8.4f - (8.4f - 6.6f) * (i / 20.0f);   // dalende spanning 8,4 -> 6,6 V
    // steady state: PID-restfout ~ 0; toegepaste duty = duty_ff
    int duty = duty_with_feedforward(0.0f, setpoint, v_bat, MOTOR_MAX_DUTY);
    float speed = sim_target_speed_mm_s(duty, MOTOR_MAX_DUTY, v_bat, SIM_MAX_MM_S, BAT_NOMINAL);
    if (i == 0) speed_at_nominal = speed;
    TEST_ASSERT_FLOAT_WITHIN(0.5f, speed_at_nominal, speed);   // gelijk over de hele sweep
  }
}

// -------------------------------------------- closed-loop harness (echte PID_v1)
struct ClosedLoop {
  double setpoint = 0.0;
  double input    = 0.0;
  double output   = 0.0;     // PID-only output (exclusief onze externe feed-forward!)
  PID    pid;
  float  v        = 0.0f;    // gesimuleerde werkelijke snelheid (mm/s)
  float  v_bat;
  bool   ff_on;
  float  dt;

  ClosedLoop(float v_bat_, bool ff_on_, float dt_)
    : pid(&input, &output, &setpoint, PID_KP, PID_KI, PID_KD, DIRECT),
      v_bat(v_bat_), ff_on(ff_on_), dt(dt_) {
    pid.SetMode(AUTOMATIC);
    pid.SetOutputLimits(-MOTOR_MAX_DUTY, MOTOR_MAX_DUTY);
    pid.SetSampleTime(PID_SAMPLE_MS);
  }

  int applied_duty() const {
    if (ff_on) return duty_with_feedforward((float)output, (float)setpoint, v_bat, MOTOR_MAX_DUTY);
    // zonder feed-forward: alleen PID, begrensd op +/-MOTOR_MAX_DUTY
    int d = (int)output;
    if (d >  MOTOR_MAX_DUTY) d =  MOTOR_MAX_DUTY;
    if (d < -MOTOR_MAX_DUTY) d = -MOTOR_MAX_DUTY;
    return d;
  }

  // Eén PID-periode, zelfde volgorde als update_pid_speed() in control.cpp:
  // 1) sim-motor met vorige toegepaste duty -> snelheid -> PID-input
  // 2) pid.Compute()
  // 3) (aanroeper leest output / applied_duty voor de motor)
  void step() {
    int duty = applied_duty();                       // vorige cyclus
    float tgt = sim_target_speed_mm_s(duty, MOTOR_MAX_DUTY, v_bat, SIM_MAX_MM_S, BAT_NOMINAL);
    v += (tgt - v) * (dt / SIM_TAU);                 // eerste-orde motor
    input = v;
    fake_millis += PID_SAMPLE_MS;
    pid.Compute();
  }

  float speed() const { return v; }
};

static void run_seconds(ClosedLoop &l, float seconds) {
  int n = (int)(seconds / l.dt + 0.5f);
  for (int i = 0; i < n; i++) l.step();
}

// ==================================================== 6. ACCEPTATIE closed-loop

void test_acceptance_speed_constant_when_battery_drops(void) {
  // Acceptatie 1: in simulatie blijft de gemeten snelheid gelijk bij dalende v_bat.
  const float setpoint = 200.0f;
  const float dt = PID_SAMPLE_MS / 1000.0f;
  const float tol = 6.0f;   // mm/s; feed-forward + PID houden snelheid vast

  ClosedLoop loop(8.4f, /*ff_on=*/true, dt);
  loop.setpoint = setpoint;

  // op setpoint komen bij volle accu
  run_seconds(loop, 5.0f);
  float speed_full = loop.speed();
  TEST_ASSERT_FLOAT_WITHIN(tol, setpoint, speed_full);

  // accu langzaam leeg: 8,4 V -> 6,6 V in stappen; snelheid mag niet wegzakken
  for (int i = 1; i <= 9; i++) {
    loop.v_bat = 8.4f - (8.4f - 6.6f) * (i / 9.0f);
    run_seconds(loop, 1.0f);
    float s = loop.speed();
    TEST_ASSERT_FLOAT_WITHIN(tol, speed_full, s);   // gelijk aan snelheid bij volle accu
    TEST_ASSERT_FLOAT_WITHIN(tol, setpoint, s);     // en nog steeds op setpoint
  }
  TEST_ASSERT_FLOAT_WITHIN(tol, speed_full, loop.speed());
}

void test_acceptance_less_integral_activity_on_setpoint_step(void) {
  // Acceptatie 2: bij een setpoint-stap accumuleert de PID-INTEGRAAL minder.
  // Meten: som van |PID-output| (PID-only, EXCLUSIEF onze externe feed-forward)
  // + totale restfout-integral. De PID hoeft minder "bij te bijten".
  const float dt = PID_SAMPLE_MS / 1000.0f;
  const float setpoint = 200.0f;

  auto run_step = [&](bool ff_on, double &out_sum, double &err_sum) {
    ClosedLoop loop(BAT_NOMINAL, ff_on, dt);
    out_sum = 0.0;
    err_sum = 0.0;
    // setpoint-stap 0 -> 200 in één keer
    loop.setpoint = setpoint;
    int n = (int)(1.5f / dt + 0.5f);
    for (int i = 0; i < n; i++) {
      loop.step();
      out_sum += (loop.output > 0 ? loop.output : -loop.output);  // |PID-output|
      double err = loop.setpoint - loop.input;
      err_sum += (err > 0 ? err : -err);                          // |restfout|
    }
  };

  double out_ff_on, err_ff_on, out_ff_off, err_ff_off;
  run_step(true,  out_ff_on,  err_ff_on);
  run_step(false, out_ff_off, err_ff_off);

  // PID-uitgave (integraal-bijdrage) kleiner mét feed-forward
  TEST_ASSERT_TRUE(out_ff_on < out_ff_off);
  // totale restfout kleiner mét feed-forward
  TEST_ASSERT_TRUE(err_ff_on < err_ff_off);
}

// ==================================================== 7. INTERACTIE feed-forward x obstakel-rem (#26 + #34)
// Feed-forward kan NOOIT een obstakel-rem omzeilen: de obstakel-clamp knijpt
// de volledige toegepaste duty (PID + duty_ff) in de geblokkeerde richting tot 0.

void test_feedforward_does_not_override_front_obstacle_stop(void) {
  const float setpoint = 200.0f;   // vooruit -> duty_ff > 0
  float duty_ff = battery_feedforward_duty(setpoint, BAT_NOMINAL);
  TEST_ASSERT_TRUE(duty_ff > 0.0f);                       // feed-forward is positief
  int pwm = duty_with_feedforward(10.0f, setpoint, BAT_NOMINAL, MOTOR_MAX_DUTY);
  TEST_ASSERT_TRUE(pwm > 0);
  // obstakel vóór -> niet vooruit, ook niet door de feed-forward
  TEST_ASSERT_EQUAL_INT(0, clamp_obstacle_pwm(pwm, /*obst_front=*/true, /*obst_rear=*/false, /*enabled=*/true));
  // wegrijden (achteruit) blijft mogelijk; rem klemt alleen de kant van het obstakel
  TEST_ASSERT_TRUE(clamp_obstacle_pwm(-pwm, true, false, true) <= 0);
}

void test_feedforward_does_not_override_rear_obstacle_stop(void) {
  const float setpoint = -200.0f;  // achteruit -> duty_ff < 0
  float duty_ff = battery_feedforward_duty(setpoint, BAT_NOMINAL);
  TEST_ASSERT_TRUE(duty_ff < 0.0f);                       // feed-forward is negatief
  int pwm = duty_with_feedforward(-10.0f, setpoint, BAT_NOMINAL, MOTOR_MAX_DUTY);
  TEST_ASSERT_TRUE(pwm < 0);
  // obstakel achter -> niet achteruit, ook niet door de feed-forward
  TEST_ASSERT_EQUAL_INT(0, clamp_obstacle_pwm(pwm, /*obst_front=*/false, /*obst_rear=*/true, /*enabled=*/true));
  // wegrijden (vooruit) blijft mogelijk
  TEST_ASSERT_TRUE(clamp_obstacle_pwm(-pwm, false, true, true) >= 0);
}

// ==================================================== 8. firmware-sim obstakelclamp (update_sim_motor-pariteit)
// update_sim_motor() past NA sim_applied_duty dezelfde clamp_obstacle_pwm toe
// als apply_pid_output() op de echte motorweg: geen sim-beweging waar de echte
// firmware stopt. (update_sim_motor zelf zit in control.cpp; hier testen we de
// pure compositie die hij uitvoert.)

void test_sim_applied_duty_front_obstacle_blocks_forward(void) {
  // AUTO, setpoint vooruit -> toegepaste sim-duty positief...
  int duty = sim_applied_duty(0.0f, 200.0f, BAT_NOMINAL, MOTOR_MAX_DUTY, /*auto_mode=*/true);
  TEST_ASSERT_TRUE(duty > 0);
  // ...maar met een obstakel vóór wordt de SIM-duty 0 (niet vooruit)
  TEST_ASSERT_EQUAL_INT(0, clamp_obstacle_pwm(duty, /*obst_front=*/true, /*obst_rear=*/false, /*enabled=*/true));
  // wegrijden (achteruit) blijft mogelijk; achteruit ongeclamped
  TEST_ASSERT_EQUAL_INT(-duty, clamp_obstacle_pwm(-duty, true, false, true));
}

void test_sim_applied_duty_rear_obstacle_blocks_backward(void) {
  int duty = sim_applied_duty(0.0f, -200.0f, BAT_NOMINAL, MOTOR_MAX_DUTY, /*auto_mode=*/true);
  TEST_ASSERT_TRUE(duty < 0);
  TEST_ASSERT_EQUAL_INT(0, clamp_obstacle_pwm(duty, /*obst_front=*/false, /*obst_rear=*/true, /*enabled=*/true));
  TEST_ASSERT_EQUAL_INT(-duty, clamp_obstacle_pwm(-duty, false, true, true));
}

void test_sim_applied_duty_obstacle_disabled_passthrough(void) {
  int duty = sim_applied_duty(0.0f, 200.0f, BAT_NOMINAL, MOTOR_MAX_DUTY, /*auto_mode=*/true);
  // rem uit -> ongewijzigd (zoals apply_pid_output + nep-rover)
  TEST_ASSERT_EQUAL_INT(duty, clamp_obstacle_pwm(duty, true, true, /*enabled=*/false));
}

void test_sim_applied_duty_manual_mode_stays_zero_with_obstacle(void) {
  // handmatige modus -> sim-duty 0; clamp laat 0 ongewijzigd
  int duty = sim_applied_duty(100.0f, MAX_SPEED_MM_S, BAT_NOMINAL, MOTOR_MAX_DUTY, /*auto_mode=*/false);
  TEST_ASSERT_EQUAL_INT(0, duty);
  TEST_ASSERT_EQUAL_INT(0, clamp_obstacle_pwm(duty, true, true, true));
}

void test_obstacle_stop_applies_after_feedforward_even_when_pid_zero(void) {
  // setpoint 0: geen duty_ff; alsnog een (klein) positief PID-signaal wordt
  // door de rem afgeknepen zodra er een obstakel voor is.
  int pwm = duty_with_feedforward(5.0f, 0.0f, BAT_NOMINAL, MOTOR_MAX_DUTY);
  TEST_ASSERT_EQUAL_INT(5, pwm);
  TEST_ASSERT_EQUAL_INT(0, clamp_obstacle_pwm(pwm, true, false, true));
  // rem uit -> ongewijzigd
  TEST_ASSERT_EQUAL_INT(pwm, clamp_obstacle_pwm(pwm, true, false, false));
}

// ---------------------------------------------------------------------------
int main(int argc, char **argv) {
  (void)argc; (void)argv;
  UNITY_BEGIN();

  RUN_TEST(test_bat_nominal_constant_is_7v4);

  RUN_TEST(test_ff_zero_setpoint_gives_zero);
  RUN_TEST(test_ff_at_nominal_voltage_is_duty_for_setpoint);
  RUN_TEST(test_ff_lower_voltage_gives_higher_duty);
  RUN_TEST(test_ff_full_battery_gives_lower_duty);
  RUN_TEST(test_ff_sign_follows_setpoint);
  RUN_TEST(test_ff_invalid_voltage_gives_no_feedforward);

  RUN_TEST(test_total_duty_adds_pid_residual_to_feedforward);
  RUN_TEST(test_total_duty_residual_correction);
  RUN_TEST(test_total_duty_clamps_at_motor_max);
  RUN_TEST(test_total_duty_invalid_voltage_is_pid_only);

  RUN_TEST(test_sim_speed_scales_with_applied_duty);
  RUN_TEST(test_sim_speed_scales_with_voltage);
  RUN_TEST(test_sim_applied_duty_zero_in_manual_mode);
  RUN_TEST(test_sim_nominal_full_duty_gives_sim_max);

  RUN_TEST(test_ff_cancels_voltage_in_sim);

  RUN_TEST(test_acceptance_speed_constant_when_battery_drops);
  RUN_TEST(test_acceptance_less_integral_activity_on_setpoint_step);

  RUN_TEST(test_feedforward_does_not_override_front_obstacle_stop);
  RUN_TEST(test_feedforward_does_not_override_rear_obstacle_stop);
  RUN_TEST(test_sim_applied_duty_front_obstacle_blocks_forward);
  RUN_TEST(test_sim_applied_duty_rear_obstacle_blocks_backward);
  RUN_TEST(test_sim_applied_duty_obstacle_disabled_passthrough);
  RUN_TEST(test_sim_applied_duty_manual_mode_stays_zero_with_obstacle);
  RUN_TEST(test_obstacle_stop_applies_after_feedforward_even_when_pid_zero);

  return UNITY_END();
}
