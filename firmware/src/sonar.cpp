#include <Arduino.h>
#include "pinout.h"
#include "sonar.h"

// ==================== ULTRASONIC (non-blocking) ====================
// De HC-SR04 werd met pulseIn gelezen. Dat blokkeerde Core 0 tot 2 x 30 ms per
// 10 ms-cyclus: de 1 kHz-loop stond stil en dat verhongerde eerder de WiFi-taak.
// Nu triggeren we en meten we de echo-puls met een interrupt op BEIDE flanken.
// De loop blijft dus gewoon doorlopen.
//
// De twee sensoren wisselen elkaar af (US_INTERVAL_MS) zodat ze elkaar niet
// horen. Elke sensor komt daardoor om de 80 ms aan de beurt.

volatile uint32_t us_rise_us[2];
volatile uint32_t us_width_us[2];
volatile bool     us_ready[2];

bool     us_measuring[2];
uint32_t us_started_us[2];
int      us_buf[2][3] = {{-1, -1, -1}, {-1, -1, -1}};
int      us_dist[2]   = {-1, -1};

const uint8_t US_TRIG[2] = {PIN_US_FRONT_TRIG, PIN_US_REAR_TRIG};
const uint8_t US_ECHO[2] = {PIN_US_FRONT_ECHO, PIN_US_REAR_ECHO};

void IRAM_ATTR us_isr(uint8_t i) {
  if (gpio_get_level((gpio_num_t)US_ECHO[i])) {
    us_rise_us[i] = micros();          // opgaande flank: begin van de echo
  } else {
    us_width_us[i] = micros() - us_rise_us[i];
    us_ready[i] = true;
  }
}

void IRAM_ATTR us_isr_front() { us_isr(0); }
void IRAM_ATTR us_isr_rear()  { us_isr(1); }

// Mediaan van 3: onderdrukt losse uitschieters van de HC-SR04.
// De sensor meet stabiel maar geeft af en toe een valse echo van 2-3cm of 20cm+.
// Een timeout (-1) telt gewoon mee: 2 van 3 timeouts komen er dus wél door.
int median3(int a, int b, int c) {
  if (a > b) { int t = a; a = b; b = t; }
  if (b > c) { int t = b; b = c; c = t; }
  if (a > b) { int t = a; a = b; b = t; }
  return b;
}

// 10us trig-puls. Enige blokkade die overblijft: 10 microseconden.
void us_start(uint8_t i) {
  us_ready[i] = false;
  digitalWrite(US_TRIG[i], HIGH);
  delayMicroseconds(10);
  digitalWrite(US_TRIG[i], LOW);
  us_started_us[i] = micros();
  us_measuring[i] = true;
}

void us_poll(uint8_t i) {
  if (!us_measuring[i]) return;

  noInterrupts();
  bool ready = us_ready[i];
  uint32_t w = us_width_us[i];
  if (ready) us_ready[i] = false;
  interrupts();

  int cm = -1;
  bool got = false;

  if (ready) {
    us_measuring[i] = false;
    got = true;
    if (w > 0 && w <= US_TIMEOUT_US) {
      cm = constrain((int)(w * 0.0343f / 2.0f), 2, US_MAX_DIST_CM);
    }
  } else if ((uint32_t)(micros() - us_started_us[i]) > US_TIMEOUT_US) {
    us_measuring[i] = false;   // geen echo: timeout
    got = true;
  }

  if (got) {
    us_buf[i][0] = us_buf[i][1];
    us_buf[i][1] = us_buf[i][2];
    us_buf[i][2] = cm;
    us_dist[i] = median3(us_buf[i][0], us_buf[i][1], us_buf[i][2]);
  }
}

// Elke 1 ms aanroepen vanuit de 1 kHz-loop
void us_service() {
  us_poll(0);
  us_poll(1);

  static uint32_t next_ms = 0;
  static uint8_t  turn = 0;
  uint32_t now = millis();
  if (now >= next_ms) {
    next_ms = now + US_INTERVAL_MS;
    if (!us_measuring[turn]) us_start(turn);
    turn ^= 1;
  }
}

