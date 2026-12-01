/**
 * pid_work.h - Core-0-werkkoppieën van de PID (issue #33)
 * =======================================================
 *
 * PID_v1 houdt pointers naar deze doubles en schrijft/leest ze tijdens
 * Compute(). Ze zijn daarom GEEN gedeelde cross-core state: alleen Core 0
 * (control.cpp/motor.cpp) mag ze aanraken.
 *
 * Core 1 (comms.cpp) leest de setpoints en de PID-uitgave uit de
 * `ControlState`-snapshot (state.h -> control_snapshot()). Dit header wordt
 * daarom bewust NIET door comms.cpp geïncludeerd: een losse `double` uit de
 * cross-core state lezen op Core 1 geeft dan een compilefout, tenzij iemand de
 * extern handmatig redeclareert. Dat is een zachte guard, geen harde afdwinging;
 * de echte afdwinging is dat state.h de externs niet meer declareert.
 */
#ifndef PID_WORK_H
#define PID_WORK_H

extern double pid_setpoint_L, pid_input_L, pid_output_L;
extern double pid_setpoint_R, pid_input_R, pid_output_R;

#endif // PID_WORK_H
