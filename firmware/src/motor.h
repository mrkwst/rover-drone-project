/**
 * motor.h - Motor-aansturing (issue #32)
 * TB6612FNG: PWM + richting, differentieel rijden, PID-uitgave toepassen.
 */
#ifndef MOTOR_H
#define MOTOR_H

void motor_set_pwm(int pwm_L, int pwm_R);
void motor_enable(bool en);
void motor_drive(int throttle, int steer);       // open-loop (manual)
void motor_drive_pid(int throttle, int steer);   // setpoints voor de PID (auto)
void apply_pid_output();                         // PID-uitgave -> motoren

#endif // MOTOR_H
