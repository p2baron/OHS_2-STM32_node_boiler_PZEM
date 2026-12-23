/*
 * vdd.h - supply voltage monitor (internal VREFINT, no extra hardware)
 */
#ifndef VDD_H_
#define VDD_H_

#include <stdint.h>

/* Supply voltage now, in millivolts (also updates the lowest value seen). */
uint16_t vddReadMv(void);

/* Raw ADC reading and factory calibration value of the last measurement (diagnostics) */
extern volatile uint16_t vddLastRaw;
extern volatile uint16_t vddLastCal;

/* Lowest supply voltage seen since boot, in millivolts. */
uint16_t vddMinMvSeen(void);

#endif /* VDD_H_ */
