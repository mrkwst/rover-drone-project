#include <Arduino.h>
#include "pinout.h"
#include "state.h"
#include "encoder.h"

// ==================== ENCODER ISRs ====================
// Kwadratuur-decoding (x2): we tellen BEIDE flanken van kanaal A (CHANGE) en
// bepalen de RICHTING uit het niveau van kanaal B. Daardoor is de teller
// MET TEKEN: vooruit = +, achteruit = -.
//
// Zonder dit liep de teller altijd op, kon de PID niet achteruit regelen en
// klopte de gemeten snelheid bij draaien niet -> zie issue #14.
//
// Op elke A-flank geldt (voor de aanname "A==B is achteruit"):
//     A == B  ->  -1   (achteruit)
//     A != B  ->  +1   (vooruit)
//
// ❗ Meet de rover straks de verkeerde kant op: draai dan hier het teken om
//    (of verwissel A/B op het encoderprintje). Verifieer bij #10 door een wiel
//    met de hand vooruit te draaien -> spd moet POSITIEF zijn.
//
// millis()/micros() NIET in ISR gebruiken - alleen de teller bijwerken.
void IRAM_ATTR enc_isr_LA() {
  enc_count_L += (gpio_get_level((gpio_num_t)PIN_ENC_LA) ==
                  gpio_get_level((gpio_num_t)PIN_ENC_LB)) ? -1 : 1;
}
void IRAM_ATTR enc_isr_RA() {
  enc_count_R += (gpio_get_level((gpio_num_t)PIN_ENC_RA) ==
                  gpio_get_level((gpio_num_t)PIN_ENC_RB)) ? -1 : 1;
}

