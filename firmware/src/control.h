/**
 * control.h - Regelkring: PID-snelheidsregeling, test-modi, simulatie (#15/#23/#32)
 */
#ifndef CONTROL_H
#define CONTROL_H

void start_test_ramp(float target_mm_s);
void update_test_ramp();
void update_pid_speed();

#endif // CONTROL_H
