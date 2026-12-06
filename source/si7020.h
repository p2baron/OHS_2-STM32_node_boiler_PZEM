/*
 * si7020.h - temperature and humidity on PB8 (SCL) and PB9 (SDA), bit-banged I2C
 *
 * The board's sensor is a Si7020-A20. The HTU21D uses the same address (0x40)
 * and the same measurement commands, so this driver works with either.
 */
#ifndef SI7020_H_
#define SI7020_H_

#include <stdbool.h>
#include <stdint.h>

void si7020Init(void);

/* Measure both values. Returns false if the sensor does not answer or the CRC is wrong. */
bool si7020Read(float *tempC, float *humPct);

/* Last failure step: 0 = none, 1 = reset, 2 = temperature, 3 = humidity, 4 = init */
extern volatile uint8_t si7020LastStep;

#endif /* SI7020_H_ */
