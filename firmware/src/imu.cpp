#include <Arduino.h>
#include "pinout.h"
#include "state.h"
#include "imu.h"

// ==================== IMU-KALIBRATIE: functies ====================
void load_imu_cal() {
  imu_prefs.begin("imu", true);   // readonly
  gyro_off[0]    = imu_prefs.getFloat("gx", 0);
  gyro_off[1]    = imu_prefs.getFloat("gy", 0);
  gyro_off[2]    = imu_prefs.getFloat("gz", 0);
  accel_off[0]   = imu_prefs.getFloat("ax", 0);
  accel_off[1]   = imu_prefs.getFloat("ay", 0);
  accel_off[2]   = imu_prefs.getFloat("az", 0);
  accel_scale[0] = imu_prefs.getFloat("sx", 1);
  accel_scale[1] = imu_prefs.getFloat("sy", 1);
  accel_scale[2] = imu_prefs.getFloat("sz", 1);
  imu_prefs.end();
}

void save_imu_cal() {
  imu_prefs.begin("imu", false);  // read-write
  imu_prefs.putFloat("gx", gyro_off[0]);
  imu_prefs.putFloat("gy", gyro_off[1]);
  imu_prefs.putFloat("gz", gyro_off[2]);
  imu_prefs.putFloat("ax", accel_off[0]);
  imu_prefs.putFloat("ay", accel_off[1]);
  imu_prefs.putFloat("az", accel_off[2]);
  imu_prefs.putFloat("sx", accel_scale[0]);
  imu_prefs.putFloat("sy", accel_scale[1]);
  imu_prefs.putFloat("sz", accel_scale[2]);
  imu_prefs.end();
}

// Korte piepjes op de buzzer (kanaal 15, motor gebruikt 0 en 1)
void imu_beep(int n) {
  ledcAttachChannel(PIN_BUZZER, 2200, 8, 15);
  for (int i = 0; i < n; i++) {
    ledcWriteTone(15, 2200);
    delay(70);
    ledcWriteTone(15, 0);
    delay(90);
  }
}

// Deelresultaat van de kalibratie bewaren, zodat een volgende ronde alleen de
// ontbrekende standen hoeft. mask: bit (i*2) = +as i, bit (i*2+1) = -as i.
void save_cal_partial(int mask, const float *vp, const float *vm) {
  imu_prefs.begin("imu", false);
  imu_prefs.putInt("cmask", mask);
  imu_prefs.putFloat("vp0", vp[0]); imu_prefs.putFloat("vp1", vp[1]); imu_prefs.putFloat("vp2", vp[2]);
  imu_prefs.putFloat("vm0", vm[0]); imu_prefs.putFloat("vm1", vm[1]); imu_prefs.putFloat("vm2", vm[2]);
  imu_prefs.end();
}

void clear_cal_partial() {
  imu_prefs.begin("imu", false);
  imu_prefs.putInt("cmask", 0);
  imu_prefs.end();
}

// Zelf-detecterende kalibratie: de gebruiker laat het bord op elk van zijn 6
// vlakken rusten; het bord herkent de dominante as zelf. Wat al gelukt is wordt
// bewaard, zodat je niet steeds alle 6 opnieuw hoeft te doen.
bool run_imu_calibration() {
  // --- bestaande deelresultaten uit NVS laden ---
  bool  have_p[3] = {false, false, false};
  bool  have_m[3] = {false, false, false};
  float val_p[3]  = {0, 0, 0};
  float val_m[3]  = {0, 0, 0};
  imu_prefs.begin("imu", true);
  int mask = imu_prefs.getInt("cmask", 0);
  val_p[0] = imu_prefs.getFloat("vp0", 0); val_p[1] = imu_prefs.getFloat("vp1", 0); val_p[2] = imu_prefs.getFloat("vp2", 0);
  val_m[0] = imu_prefs.getFloat("vm0", 0); val_m[1] = imu_prefs.getFloat("vm1", 0); val_m[2] = imu_prefs.getFloat("vm2", 0);
  imu_prefs.end();
  for (int i = 0; i < 3; i++) {
    have_p[i] = (mask & (1 << (i * 2))) != 0;
    have_m[i] = (mask & (1 << (i * 2 + 1))) != 0;
  }
  int captured = 0;
  for (int i = 0; i < 3; i++) { if (have_p[i]) captured++; if (have_m[i]) captured++; }

  Serial.println();
  Serial.println("=== IMU-KALIBRATIE (issue #12) ===");
  if (captured > 0) {
    Serial.printf("Al %d/6 standen opgenomen in een vorige ronde - die hoef je NIET opnieuw.\n", captured);
        Serial.print("Nog nodig:");
    for (int i = 0; i < 3; i++) {
      if (!have_p[i]) Serial.printf(" +%c", "XYZ"[i]);
      if (!have_m[i]) Serial.printf(" -%c", "XYZ"[i]);
    }
    Serial.println();
  } else {
    Serial.println("Laat het bord op ELK VAN ZIJN 6 VLAKKEN rusten en hou elke stand ~2 s stil:");
    Serial.println("   1) plat, chip naar boven      2) plat, chip naar beneden (omdraaien)");
    Serial.println("   3) op zijn lange zijkant links   4) op zijn lange zijkant rechts");
    Serial.println("   5) op zijn korte zijkant (naar je toe)  6) op zijn korte zijkant (van je af)");
  }
  Serial.println("Elke stand wordt automatisch herkend - je hoeft niets te drukken.");
  Serial.println();

  double gyro_sum[3] = {0, 0, 0};
  long   gyro_n = 0;
  float avg[3] = {0, 0, 0};   // exponentieel voortschrijdend gemiddelde
  int   steady = 0;           // aantal opeenvolgende "rustige" samples

  uint32_t t0 = millis();
  while (captured < 6 && (millis() - t0) < 300000) {   // ruime limiet, geen haast
    int16_t ax, ay, az, gx, gy, gz;
    mpu.getMotion6(&ax, &ay, &az, &gx, &gy, &gz);
    float a[3] = {ax / 16384.0f, ay / 16384.0f, az / 16384.0f};

    // Stilstand-detectie met EMA: sample moet dicht bij het gemiddelde liggen.
    // (Ruwe vector-vergelijking faalde op sensornruis: d > 0,05 werd te vaak
    //  overschreden, waardoor de teller steeds opnieuw begon.)
    for (int i = 0; i < 3; i++) avg[i] = 0.9f * avg[i] + 0.1f * a[i];
    bool close = fabsf(a[0] - avg[0]) < 0.06f &&
                 fabsf(a[1] - avg[1]) < 0.06f &&
                 fabsf(a[2] - avg[2]) < 0.06f;
    steady = close ? steady + 1 : 0;

    // Dominante as bepalen
    int   k = 0;
    float m = fabsf(a[0]);
    for (int i = 1; i < 3; i++) {
      if (fabsf(a[i]) > m) { m = fabsf(a[i]); k = i; }
    }
    bool pos = (a[k] > 0);

    if (steady > 20 && m > 0.5f) {   // ~0,4 s stil bij 20 ms per sample
      // Gyro verzamelen zolang het bord stil ligt
      gyro_sum[0] += gx / 131.0; gyro_sum[1] += gy / 131.0; gyro_sum[2] += gz / 131.0;
      gyro_n++;

      if (pos && !have_p[k]) {
        have_p[k] = true; val_p[k] = a[k]; captured++;
        mask |= (1 << (k * 2));
        save_cal_partial(mask, val_p, val_m);
        Serial.printf("  opgenomen: +%c  (%+.2f g)  [%d/6]\n", "XYZ"[k], a[k], captured);
        imu_beep(1);
        steady = 0;   // pas weer tellen na een nieuwe rustperiode
      } else if (!pos && !have_m[k]) {
        have_m[k] = true; val_m[k] = a[k]; captured++;
        mask |= (1 << (k * 2 + 1));
        save_cal_partial(mask, val_p, val_m);
        Serial.printf("  opgenomen: -%c  (%+.2f g)  [%d/6]\n", "XYZ"[k], a[k], captured);
        imu_beep(1);
        steady = 0;
      }
    }

    // Elke 15 s laten zien wat er nog ontbreekt (geen tijdsdruk)
    static uint32_t last_msg = 0;
    if (millis() - last_msg > 15000) {
      last_msg = millis();
      Serial.printf("  ... nog nodig (%d/6):", captured);
      for (int i = 0; i < 3; i++) {
        if (!have_p[i]) Serial.printf(" +%c", "XYZ"[i]);
        if (!have_m[i]) Serial.printf(" -%c", "XYZ"[i]);
      }
      Serial.printf("   [%lus]\n", (millis() - t0) / 1000);
    }

    delay(20);   // 50 Hz bemonstering
  }

  // Bepaal of we kunnen afronden. Volledig (6/6) is ideaal. Is er precies EEN
  // richting van EEN as niet opgenomen (maar de tegenrichting wel), dan vullen
  // we die aan met een aanname: de schaal is het gemiddelde van de twee andere
  // assen (bij deze module allebei ~1,00). Dat is verantwoord en beter dan
  // eindeloos op één stand te blijven hangen.
  bool assumed = false;
  int  miss_axis = -1;

  if (captured < 6) {
    int miss_cnt = 0;
    for (int i = 0; i < 3; i++) {
      bool p = have_p[i], m = have_m[i];
      if (p != m) { miss_axis = i; miss_cnt++; }        // precies één richting mist
      else if (!p && !m) { miss_cnt += 2; }             // hele as mist
    }

    if (miss_cnt != 1) {
      Serial.printf("\nNOG NIET COMPLEET - %d/6 standen opgenomen.\n", captured);
      for (int i = 0; i < 3; i++) {
        if (!have_p[i]) Serial.printf("  mist: +%c\n", "XYZ"[i]);
        if (!have_m[i]) Serial.printf("  mist: -%c\n", "XYZ"[i]);
      }
      Serial.println("Deze standen zijn BEWAARD. Stuur opnieuw 'C' en doe alleen wat er nog mist.");
      imu_beep(3);
      return false;   // deelresultaat blijft in NVS staan
    }
    assumed = true;
  }

  // Offset + versterking per as (alle assen waar beide richtingen bekend zijn)
  bool sane = true;
  float scale_sum = 0; int scale_n = 0;
  for (int i = 0; i < 3; i++) {
    if (have_p[i] && have_m[i]) {
      accel_scale[i] = (val_p[i] - val_m[i]) / 2.0f;
      accel_off[i]   = (val_p[i] + val_m[i]) / 2.0f;
      scale_sum += accel_scale[i]; scale_n++;
    }
  }
  if (assumed) {
    float s = (scale_n > 0) ? (scale_sum / scale_n) : 1.0f;
    accel_scale[miss_axis] = s;
    accel_off[miss_axis]   = have_p[miss_axis] ? (val_p[miss_axis] - s)
                                               : (val_m[miss_axis] + s);
    Serial.printf("\nLET OP: richting %s%c is niet opgenomen.\n",
                  have_p[miss_axis] ? "-" : "+", "XYZ"[miss_axis]);
    Serial.printf("  Schaal %c aangenomen als gemiddelde van de andere assen: %.4f\n",
                  "XYZ"[miss_axis], s);
    Serial.println("  (opnieuw kalibreren MÉT die richting geeft een nauwkeuriger resultaat)");
  }
  for (int i = 0; i < 3; i++) {
    if (fabsf(accel_scale[i]) < 0.5f || fabsf(accel_scale[i]) > 1.5f) sane = false;
  }
  if (gyro_n > 0) {
    for (int i = 0; i < 3; i++) gyro_off[i] = gyro_sum[i] / gyro_n;
  }

  Serial.println();
  Serial.println("--- RESULTAAT ---");
  Serial.printf("accel offset [g]   : %+7.4f %+7.4f %+7.4f\n", accel_off[0], accel_off[1], accel_off[2]);
  Serial.printf("accel schaal       : %7.4f %7.4f %7.4f  (ideaal 1.000)%s\n", accel_scale[0], accel_scale[1], accel_scale[2],
                assumed ? "  <- deels aangenomen" : "");
  Serial.printf("gyro offset [d/s]  : %+7.2f %+7.2f %+7.2f  (ideaal 0.00)\n", gyro_off[0], gyro_off[1], gyro_off[2]);
  Serial.printf("gyro-samples       : %ld\n", gyro_n);

  if (!sane) {
    Serial.println("WAARSCHUWING: een schaal wijkt sterk af (>0,5) - controleer de standen.");
    imu_beep(3);
    return false;
  }

  save_imu_cal();
  if (assumed) {
    // Deelresultaat bewaren: een latere ronde met de ontbrekende richting
    // maakt de kalibratie exact (dan wordt alles opnieuw berekend).
    Serial.println("Opgeslagen in NVS (deels aangenomen). Deelresultaat bewaard voor een latere ronde.");
  } else {
    clear_cal_partial();   // volledig: deelresultaat opruimen
    Serial.println("Opgeslagen in NVS. Het bord herstart nu...");
  }
  imu_beep(2);
  return true;
}

// ==================== MPU6050 ====================
void read_mpu6050() {
  int16_t ax, ay, az, gx, gy, gz;
  mpu.getMotion6(&ax, &ay, &az, &gx, &gy, &gz);
  
  // Converteer naar fysieke eenheden EN pas de kalibratie toe (issue #12).
  // Zonder correctie is de accel-vectorlengte 0,85-1,09 g i.p.v. 1,00 g en
  // loopt de yaw weg door de gyro-offset.
  sensors.accel_x = ((ax / 16384.0f) - accel_off[0]) / accel_scale[0];  // +-2g
  sensors.accel_y = ((ay / 16384.0f) - accel_off[1]) / accel_scale[1];
  sensors.accel_z = ((az / 16384.0f) - accel_off[2]) / accel_scale[2];
  sensors.gyro_x = (gx / 131.0f) - gyro_off[0];     // +-250 deg/s
  sensors.gyro_y = (gy / 131.0f) - gyro_off[1];
  sensors.gyro_z = (gz / 131.0f) - gyro_off[2];
  
  // Eenvoudige complementaire filter voor roll/pitch
  // (voor yaw heb je magnetometer nodig)
  float dt = 0.01;  // 100Hz loop
  float acc_roll = atan2(sensors.accel_y, sensors.accel_z) * 180.0 / PI;
  float acc_pitch = atan2(-sensors.accel_x, sqrt(sensors.accel_y*sensors.accel_y + sensors.accel_z*sensors.accel_z)) * 180.0 / PI;
  
  const float alpha = 0.98;
  sensors.roll = alpha * (sensors.roll + sensors.gyro_x * dt) + (1 - alpha) * acc_roll;
  sensors.pitch = alpha * (sensors.pitch + sensors.gyro_y * dt) + (1 - alpha) * acc_pitch;
  sensors.yaw += sensors.gyro_z * dt;  // met gyro-offset gecorrigeerd -> minder drift
  
  sensors.imu_last_ms = millis();

  // 'i' op de seriele poort -> 1 Hz IMU-waarden (verificatie kalibratie)
  static uint32_t last_dbg = 0;
  if (imu_debug && (millis() - last_dbg) > 1000) {
    last_dbg = millis();
    float len = sqrtf(sensors.accel_x*sensors.accel_x +
                      sensors.accel_y*sensors.accel_y +
                      sensors.accel_z*sensors.accel_z);
    Serial.printf("IMU r=%6.1f p=%6.1f y=%7.1f | acc %+5.2f %+5.2f %+5.2f (len %.2f g)"
                  " | gyro %+6.1f %+6.1f %+6.1f d/s\n",
                  sensors.roll, sensors.pitch, sensors.yaw,
                  sensors.accel_x, sensors.accel_y, sensors.accel_z, len,
                  sensors.gyro_x, sensors.gyro_y, sensors.gyro_z);
  }
}

