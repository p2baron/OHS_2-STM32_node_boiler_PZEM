/*
 * vdd.c - supply voltage (VDD) from the internal voltage reference (VREFINT)
 *
 * VREFINT is a fixed voltage inside the chip. Measuring it against VDD gives
 * VDD = 3.3 V * VREFINT_CAL / raw, using the factory calibration value at
 * 0x1FFFF7BA (12-bit reading at 3.3 V).
 */
#include <stdint.h>

#include "ch.h"
#include "hal.h"
#include "vdd.h"

#define VREFINT_CAL_ADDR  0x1FFFF7BAU
#define VREFINT_CHANNEL   17U

static volatile uint16_t vddMinMv = 0xFFFF;
volatile uint16_t vddLastRaw = 0;
volatile uint16_t vddLastCal = 0;

static void adcSetup(void) {
  RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;
  ADC1->CR2 |= ADC_CR2_TSVREFE;                 // enable the internal reference channel
  ADC1->SMPR1 |= (7U << 21);                    // channel 17: longest sample time (239.5 cycles)
  ADC1->SQR3 = VREFINT_CHANNEL;                 // one conversion, channel 17
  ADC1->CR2 |= ADC_CR2_ADON;                    // power up
  for (volatile uint32_t i = 0; i < 2000; i++) { }   // ADC stabilisation time
  ADC1->CR2 |= ADC_CR2_CAL;                     // calibrate
  while (ADC1->CR2 & ADC_CR2_CAL) { }
}

static uint16_t adcReadVrefint(void) {
  static uint8_t ready = 0;
  if (!ready) {
    adcSetup();
    ready = 1;
  }
  ADC1->CR2 |= ADC_CR2_ADON;                    // start a conversion (ADC is already on)
  while (!(ADC1->SR & ADC_SR_EOC)) { }
  return (uint16_t)ADC1->DR;
}

uint16_t vddReadMv(void) {
  uint16_t cal = *(volatile uint16_t *)VREFINT_CAL_ADDR;
  uint16_t raw = adcReadVrefint();
  uint32_t mv;

  vddLastRaw = raw;
  vddLastCal = cal;
  if (raw == 0) return 0;
  if ((cal == 0) || (cal == 0xFFFF)) {
    // No factory calibration on this chip: use the nominal 1.2 V reference (about +/-3 %)
    mv = (1200UL * 4095UL) / raw;
  } else {
    mv = (3300UL * cal) / raw;
  }
  if (mv < vddMinMv) vddMinMv = (uint16_t)mv;
  return (uint16_t)mv;
}

uint16_t vddMinMvSeen(void) {
  return vddMinMv;
}
