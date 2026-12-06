/*
 * si7020.h - temperature and humidity on I2C1 (PB8 SCL, PB9 SDA)
 *
 * The board's sensor is a Si7020-A20. The HTU21D uses the same address (0x40)
 * and the same measurement commands, so this driver works with either.
 */
#ifndef SI7020_H_
#define SI7020_H_

#include <stdbool.h>

void si7020Init(void);

/* Measure both values. Returns false if the sensor does not answer or the CRC is wrong. */
bool si7020Read(float *tempC, float *humPct);

#endif /* SI7020_H_ */
