/*
 * pzem.c - PZEM-004T v4 reader (Modbus RTU, USART1: PA9 TX, PA10 RX)
 */
#include <string.h>

#include "ch.h"
#include "hal.h"
#include "board.h"
#include "pzem.h"
#include "config.h"

#define PZEM_BAUD        9600
#define PZEM_REG_COUNT   10     // 0x0000..0x0009
#define PZEM_TIMEOUT_MS  500

static const SerialConfig pzemSerialCfg = {PZEM_BAUD, 0, 0, 0};

static uint16_t crc16(const uint8_t *buf, uint8_t len) {
  uint16_t crc = 0xFFFF;
  for (uint8_t i = 0; i < len; i++) {
    crc ^= buf[i];
    for (uint8_t b = 0; b < 8; b++) {
      if (crc & 0x0001) crc = (crc >> 1) ^ 0xA001;
      else              crc >>= 1;
    }
  }
  return crc;
}

void pzemInit(void) {
  palSetPadMode(GPIOA, GPIOA_TX1, PAL_MODE_STM32_ALTERNATE_PUSHPULL);
  palSetPadMode(GPIOA, GPIOA_RX1, PAL_MODE_INPUT_PULLUP);
  sdStart(&SD1, &pzemSerialCfg);
}

bool pzemRead(pzemData_t *out) {
  uint8_t req[8];
  // Reply: address, function, byte count (20), 20 data bytes, CRC (2)
  uint8_t rep[5 + 2 * PZEM_REG_COUNT];
  uint16_t reg[PZEM_REG_COUNT];
  uint16_t crc;
  size_t got;

  // Request frame
  req[0] = PZEM_SLAVE_ADDR;
  req[1] = 0x04;
  req[2] = 0x00;                      // start register high
  req[3] = 0x00;                      // start register low
  req[4] = 0x00;                      // quantity high
  req[5] = PZEM_REG_COUNT;            // quantity low
  crc = crc16(req, 6);
  req[6] = crc & 0xFF;                // CRC low byte first
  req[7] = crc >> 8;

  // Discard anything left over, then ask
  while (sdGetTimeout(&SD1, TIME_IMMEDIATE) != MSG_TIMEOUT) { }
  sdWriteTimeout(&SD1, req, sizeof(req), TIME_MS2I(PZEM_TIMEOUT_MS));

  got = sdReadTimeout(&SD1, rep, sizeof(rep), TIME_MS2I(PZEM_TIMEOUT_MS));
  if (got != sizeof(rep)) return false;
  if (rep[0] != PZEM_SLAVE_ADDR) return false;
  if (rep[1] != 0x04) return false;   // 0x84 would be an exception
  if (rep[2] != 2 * PZEM_REG_COUNT) return false;

  crc = crc16(rep, sizeof(rep) - 2);
  if ((rep[sizeof(rep) - 2] != (crc & 0xFF)) || (rep[sizeof(rep) - 1] != (crc >> 8))) return false;

  for (uint8_t i = 0; i < PZEM_REG_COUNT; i++) {
    reg[i] = ((uint16_t)rep[3 + 2 * i] << 8) | rep[4 + 2 * i];
  }

  // Two-register values: low word first, then high word
  out->voltage     = reg[0] / 10.0f;
  out->current     = ((uint32_t)reg[1] | ((uint32_t)reg[2] << 16)) / 1000.0f;
  out->power       = ((uint32_t)reg[3] | ((uint32_t)reg[4] << 16)) / 10.0f;
  out->energyKwh   = ((uint32_t)reg[5] | ((uint32_t)reg[6] << 16)) / 1000.0f;   // Wh -> kWh
  out->frequency   = reg[7] / 10.0f;
  out->powerFactor = reg[8];          // 0.01 units = percent
  return true;
}
