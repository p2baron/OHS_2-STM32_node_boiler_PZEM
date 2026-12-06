/*
 * pzem.h - PZEM-004T v4 energy meter over Modbus RTU (USART3, PB10 TX, PB11 RX)
 *
 * The meter is read with function 0x04 (input registers) 0x0000..0x0009 at
 * 9600 8N1, slave address PZEM_SLAVE_ADDR (factory default 0xF8).
 */
#ifndef PZEM_H_
#define PZEM_H_

#include <stdbool.h>
#include <stdint.h>

typedef struct {
  float voltage;      // V
  float current;      // A
  float power;        // W
  float energyKwh;    // kWh, total since the meter was reset
  float frequency;    // Hz
  float powerFactor;  // percent (the meter's 0.01 units)
} pzemData_t;

void pzemInit(void);

/* Read all values. Returns false if the meter does not answer or the CRC is wrong. */
bool pzemRead(pzemData_t *out);

#endif /* PZEM_H_ */
