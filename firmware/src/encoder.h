/**
 * encoder.h - Encoder-ISRs (issue #14 / #32)
 * Kwadratuur x2: beide flanken van kanaal A, richting uit kanaal B.
 */
#ifndef ENCODER_H
#define ENCODER_H

#include <Arduino.h>

// IRAM_ATTR staat op de definitie in encoder.cpp (niet hier): twee keer
// resulteert in conflicterende IRAM-secties.
void enc_isr_LA();
void enc_isr_RA();

#endif // ENCODER_H
