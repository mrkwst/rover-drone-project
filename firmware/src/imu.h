/**
 * imu.h - MPU6050 + kalibratie (issue #12 / #32)
 */
#ifndef IMU_H
#define IMU_H

void load_imu_cal();
bool run_imu_calibration();
void clear_cal_partial();
void read_mpu6050();

#endif // IMU_H
