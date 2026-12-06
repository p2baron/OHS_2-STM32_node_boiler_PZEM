/*
 * si7020.c - Si7020 / HTU21D temperature and humidity
 *
 * Bit-banged I2C on PB8 (SCL) and PB9 (SDA), using GPIO only. The ChibiOS I2C
 * peripheral did not get an acknowledge from the sensor on this board, but the
 * sensor answers this software I2C (checked with the boot probe in main.c).
 */
#include <stdbool.h>

#include "ch.h"
#include "hal.h"
#include "si7020.h"

#define SI7020_ADDR        0x40
#define SI7020_CMD_RESET   0xFE   // soft reset (HTU21D needs it at start-up)
#define SI7020_CMD_TEMP    0xF3   // measure temperature, no hold master
#define SI7020_CMD_HUM     0xF5   // measure humidity, no hold master
// Conversion times. HTU21D: T up to 50 ms, RH up to 16 ms (14 bit). Si7020 is faster.
#define SI7020_CONV_T_MS   60
#define SI7020_CONV_RH_MS  30

#define BB_SCL   PAL_LINE(GPIOB, 8U)
#define BB_SDA   PAL_LINE(GPIOB, 9U)

volatile uint8_t si7020LastStep = 0;   // 0 = none, 1 = reset, 2 = temp, 3 = humidity, 4 = init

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

/* About 5 us per half bit at 72 MHz */
static void bbDelay(void) {
  for (volatile uint32_t i = 0; i < 150; i++) { }
}

/* Open-drain outputs: writing 1 releases the line, writing 0 pulls it low */
static void bbStart(void) {
  palSetLine(BB_SDA); bbDelay();
  palSetLine(BB_SCL); bbDelay();
  palClearLine(BB_SDA); bbDelay();
  palClearLine(BB_SCL); bbDelay();
}

static void bbStop(void) {
  palClearLine(BB_SDA); bbDelay();
  palSetLine(BB_SCL); bbDelay();
  palSetLine(BB_SDA); bbDelay();
}

/* Write one byte, return true if the sensor acknowledged */
static bool bbWrite(uint8_t b) {
  bool ack;
  for (uint8_t i = 0; i < 8; i++) {
    if (b & 0x80) palSetLine(BB_SDA); else palClearLine(BB_SDA);
    bbDelay();
    palSetLine(BB_SCL); bbDelay();
    palClearLine(BB_SCL); bbDelay();
    b <<= 1;
  }
  palSetLine(BB_SDA); bbDelay();          // release for the ACK bit
  palSetLine(BB_SCL); bbDelay();
  ack = (palReadLine(BB_SDA) == PAL_LOW);
  palClearLine(BB_SCL); bbDelay();
  return ack;
}

/* Read one byte; acknowledge it if 'ack' is true (NACK ends the read) */
static uint8_t bbRead(bool ack) {
  uint8_t b = 0;
  palSetLine(BB_SDA);
  for (uint8_t i = 0; i < 8; i++) {
    palSetLine(BB_SCL); bbDelay();
    b = (uint8_t)((b << 1) | (palReadLine(BB_SDA) == PAL_HIGH ? 1 : 0));
    palClearLine(BB_SCL); bbDelay();
  }
  if (ack) palClearLine(BB_SDA); else palSetLine(BB_SDA);
  bbDelay();
  palSetLine(BB_SCL); bbDelay();
  palClearLine(BB_SCL); bbDelay();
  palSetLine(BB_SDA);
  return b;
}

void si7020Init(void) {
  palSetPadMode(GPIOB, 8U, PAL_MODE_OUTPUT_OPENDRAIN);   // SCL
  palSetPadMode(GPIOB, 9U, PAL_MODE_OUTPUT_OPENDRAIN);   // SDA
  palSetLine(BB_SCL);
  palSetLine(BB_SDA);

  // Soft reset, then wait for the sensor to be ready (15 ms)
  bbStart();
  if (!bbWrite((uint8_t)(SI7020_ADDR << 1))) si7020LastStep = 4;
  bbWrite(SI7020_CMD_RESET);
  bbStop();
  chThdSleepMilliseconds(15);
}

/* Send one measurement command, wait, and read 2 data bytes + CRC */
static bool measure(uint8_t cmd, uint16_t convMs, uint8_t step, uint16_t *raw) {
  uint8_t rx[3];

  bbStart();
  if (!bbWrite((uint8_t)(SI7020_ADDR << 1))) { bbStop(); si7020LastStep = step; return false; }
  bbWrite(cmd);
  bbStop();
  chThdSleepMilliseconds(convMs);

  bbStart();
  if (!bbWrite((uint8_t)((SI7020_ADDR << 1) | 1))) { bbStop(); si7020LastStep = step; return false; }
  rx[0] = bbRead(true);
  rx[1] = bbRead(true);
  rx[2] = bbRead(false);
  bbStop();

  if (crc8(rx, 2) != rx[2]) { si7020LastStep = step; return false; }

  *raw = ((uint16_t)rx[0] << 8) | (rx[1] & 0xFC);   // clear the 2 status bits
  si7020LastStep = 0;
  return true;
}

bool si7020Read(float *tempC, float *humPct) {
  uint16_t raw;

  if (!measure(SI7020_CMD_TEMP, SI7020_CONV_T_MS, 2, &raw)) return false;
  *tempC = -46.85f + 175.72f * (float)raw / 65536.0f;

  if (!measure(SI7020_CMD_HUM, SI7020_CONV_RH_MS, 3, &raw)) return false;
  *humPct = -6.0f + 125.0f * (float)raw / 65536.0f;
  if (*humPct < 0.0f) *humPct = 0.0f;
  if (*humPct > 100.0f) *humPct = 100.0f;
  return true;
}
