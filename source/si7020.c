/*
 * si7020.c - Si7020 / HTU21D temperature and humidity over I2C1
 */
#include "ch.h"
#include "hal.h"
#include "si7020.h"

#define SI7020_ADDR        0x40
#define SI7020_CMD_TEMP    0xF3   // measure temperature, no hold master
#define SI7020_CMD_HUM     0xF5   // measure humidity, no hold master
#define SI7020_CONV_MS     40     // conversion time (datasheet max 25 ms RH, 22 ms T at 14 bit)

static const I2CConfig i2cCfg = {
  .op_mode    = OPMODE_I2C,
  .clock_speed = 100000,
  .duty_cycle = STD_DUTY_CYCLE,
};

/* CRC-8, polynomial 0x31, initial value 0 (as in the datasheet) */
static uint8_t crc8(const uint8_t *d, uint8_t len) {
  uint8_t crc = 0;
  for (uint8_t i = 0; i < len; i++) {
    crc ^= d[i];
    for (uint8_t b = 0; b < 8; b++) {
      crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
  }
  return crc;
}

void si7020Init(void) {
  palSetPadMode(GPIOB, GPIOB_SCL1, PAL_MODE_STM32_ALTERNATE_OPENDRAIN);
  palSetPadMode(GPIOB, GPIOB_SDA1, PAL_MODE_STM32_ALTERNATE_OPENDRAIN);
  i2cStart(&I2CD1, &i2cCfg);
}

/* Send one measurement command, wait, and read 2 data bytes + CRC */
static bool measure(uint8_t cmd, uint16_t *raw) {
  uint8_t rx[3];
  msg_t r;

  r = i2cMasterTransmitTimeout(&I2CD1, SI7020_ADDR, &cmd, 1, NULL, 0, TIME_MS2I(50));
  if (r != MSG_OK) return false;
  chThdSleepMilliseconds(SI7020_CONV_MS);
  r = i2cMasterReceiveTimeout(&I2CD1, SI7020_ADDR, rx, sizeof(rx), TIME_MS2I(50));
  if (r != MSG_OK) return false;
  if (crc8(rx, 2) != rx[2]) return false;

  *raw = ((uint16_t)rx[0] << 8) | (rx[1] & 0xFC);   // clear the 2 status bits
  return true;
}

bool si7020Read(float *tempC, float *humPct) {
  uint16_t raw;

  if (!measure(SI7020_CMD_TEMP, &raw)) return false;
  *tempC = -46.85f + 175.72f * (float)raw / 65536.0f;

  if (!measure(SI7020_CMD_HUM, &raw)) return false;
  *humPct = -6.0f + 125.0f * (float)raw / 65536.0f;
  if (*humPct < 0.0f) *humPct = 0.0f;
  if (*humPct > 100.0f) *humPct = 100.0f;
  return true;
}
