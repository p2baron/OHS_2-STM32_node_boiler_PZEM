/*
 * main.c - OHS boiler node: DHW boiler energy and temperature, heater relay
 *
 *  - Si7020 (I2C1) temperature and humidity
 *  - PZEM-004T v4 (Modbus RTU, USART3) power, energy, voltage, current, frequency, power factor
 *  - Relay on PA0 (active high) switches the boiler's electric heating. Commanded by the
 *    gateway ('I' packet, output 8). Off at boot.
 */
#include <stdint.h>
#include <string.h>

#include "ch.h"
#include "hal.h"
#include "chprintf.h"
#include "board.h"
#include "rfm69.h"
#include "si7020.h"
#include "pzem.h"
#include "config.h"

#if __has_include("secrets.h")
#include "secrets.h"   /* RADIO_KEY (16 chars), git-ignored. See secrets.h.example */
#endif

#define CONSOLE (BaseSequentialStream *)&SD1   // USART1: PA9 (TX), PA10 (RX)
// Debug line, printed only when its group in config.h is 1
#define DBG_LOG(group, ...) do { if (group) chprintf(CONSOLE, __VA_ARGS__); } while (0)

typedef union {
  float   val;
  uint8_t b[4];
} floatConv_t;

static const SerialConfig serialCfg = {115200, 0, 0, 0};

static const SPIConfig spi1cfg = {
  .circular  = false,
  .data_cb   = NULL,
  .error_cb  = NULL,
  .ssport    = GPIOA,        // CS port
  .sspad     = GPIOA_SS,     // CS pin
  .cr1       = SPI_CR1_BR_2, // PCLK/32 for RFM69 (see fingerprint node)
  .cr2       = 0,
};

static rfm69Config_t rfm69cfg = {
  &SPID1,
  &spi1cfg,
  LINE_RADIO_INT,
  RADIO_FREQ,
  NODE_ID,
  NETWORK_ID,
};

// Register table: one REG_LEN record per element. Sent to the gateway on registration.
static uint8_t regs[REG_LEN * ELEMENTS];
static uint8_t msgOut[RF69_MAX_DATA_LEN];

// Gateway setting bits (ohs_conf.h): bit0 enabled, bits1-4 group, bit6 HA discovery, bit7 MQTT publish.
// The gateway overwrites its stored setting with this value on every registration.
#define SETTING_ENABLED_DEFAULT_GROUP 0x00C1  // enabled, group 0, MQTT publish, HA discovery

static void setRegRecord(uint8_t element, uint8_t function, uint8_t number, const char *name) {
  uint8_t *r = &regs[REG_LEN * element];
  r[0] = 'S';                                     // type: sensor
  r[1] = function;
  r[2] = number;
  r[3] = SETTING_ENABLED_DEFAULT_GROUP >> 8;      // setting high byte
  r[4] = SETTING_ENABLED_DEFAULT_GROUP & 0xFF;    // setting low byte
  strncpy((char *)&r[5], name, NODE_NAME_SIZE - 1);
}

static void setDefaultRegs(void) {
  memset(regs, 0, sizeof(regs));
  setRegRecord(0, 'T', 0, "Boiler temp");     // °C (Si7020)
  setRegRecord(1, 'H', 1, "Boiler humidity"); // %  (Si7020)
  setRegRecord(2, 'p', 2, "Power");           // W  (PZEM)
  setRegRecord(3, 'e', 3, "Energy");          // kWh, total since the meter was reset (PZEM)
  setRegRecord(4, 'V', 4, "Voltage");         // V  (PZEM)
  setRegRecord(5, 'c', 5, "Current");         // A  (PZEM)
  setRegRecord(6, 'q', 6, "Frequency");       // Hz (PZEM)
  setRegRecord(7, 'o', 7, "Power factor");    // %  (PZEM)
  setRegRecord(8, 'y', HEATER_ELEMENT, "Heater"); // output (type 'I'): HA switch. On = heater relay closed
  regs[REG_LEN * HEATER_ELEMENT] = 'I';       // type 'I' = output the gateway passes commands to
}

/*
 * Settings store: the register table (names, MQTT/HAD bits, group) can be changed
 * from the gateway ('R' record, sent by Apply). The changed table is kept in the
 * last 1 KB flash page so it survives a reboot. The page must stay clear of the
 * firmware image.
 */
#define SETTINGS_FLASH_ADDR  0x0800FC00U   // last 1 KB page of the STM32F103C8 flash
#define SETTINGS_MAGIC       0x4F484231U   // marks a valid stored table

typedef struct {
  uint32_t magic;                      // written last, so a power cut leaves no valid image
  uint32_t sum;                        // checksum of regs
  uint8_t  regs[REG_LEN * ELEMENTS];
} settingsImage_t;

static uint32_t settingsSum(const uint8_t *p, uint32_t len) {
  uint32_t s = 0;
  for (uint32_t i = 0; i < len; i++) s = s * 31 + p[i];
  return s;
}

static bool flashWaitReady(void) {
  while (FLASH->SR & FLASH_SR_BSY) {}
  if (FLASH->SR & (FLASH_SR_PGERR | FLASH_SR_WRPRTERR)) {
    FLASH->SR = FLASH_SR_PGERR | FLASH_SR_WRPRTERR;   // clear the error flags
    return false;
  }
  return true;
}

static bool flashSaveImage(const settingsImage_t *img) {
  volatile uint16_t *dst = (volatile uint16_t *)SETTINGS_FLASH_ADDR;
  const uint16_t *src = (const uint16_t *)img;
  const uint32_t hwCount = sizeof(settingsImage_t) / 2;
  bool ok;

  if (FLASH->CR & FLASH_CR_LOCK) {
    FLASH->KEYR = FLASH_KEY1;
    FLASH->KEYR = FLASH_KEY2;
  }
  if (!flashWaitReady()) return false;

  // Erase the page
  FLASH->CR |= FLASH_CR_PER;
  FLASH->AR = SETTINGS_FLASH_ADDR;
  FLASH->CR |= FLASH_CR_STRT;
  ok = flashWaitReady();
  FLASH->CR &= ~FLASH_CR_PER;

  // Program the payload first, then the magic (so a partial write is not valid)
  if (ok) {
    FLASH->CR |= FLASH_CR_PG;
    for (uint32_t i = 2; ok && (i < hwCount); i++) {   // skip magic and sum
      dst[i] = src[i];
      ok = flashWaitReady();
    }
    for (uint32_t i = 0; ok && (i < 2); i++) {         // magic + sum last
      dst[i] = src[i];
      ok = flashWaitReady();
    }
    FLASH->CR &= ~FLASH_CR_PG;
  }
  FLASH->CR |= FLASH_CR_LOCK;
  return ok;
}

static void settingsSave(void) {
  settingsImage_t img;
  img.magic = SETTINGS_MAGIC;
  memcpy(img.regs, regs, sizeof(regs));
  img.sum = settingsSum(regs, sizeof(regs));
  if (flashSaveImage(&img)) DBG_LOG(DBG_BOOT, "settings saved to flash\r\n");
  else                      DBG_LOG(DBG_BOOT, "ERROR: settings flash write failed\r\n");
}

/*
 * Load the stored table after setDefaultRegs(). A stored record is only used when
 * its type, function and number match the default element (same sensor).
 */
static void settingsLoad(void) {
  const settingsImage_t *img = (const settingsImage_t *)SETTINGS_FLASH_ADDR;
  if (img->magic != SETTINGS_MAGIC) return;
  if (img->sum != settingsSum(img->regs, sizeof(img->regs))) return;

  for (uint8_t e = 0; e < ELEMENTS; e++) {
    const uint8_t *s = &img->regs[REG_LEN * e];
    uint8_t *d = &regs[REG_LEN * e];
    if ((s[0] == d[0]) && (s[1] == d[1]) && (s[2] == d[2])) {
      memcpy(d, s, REG_LEN);
    }
  }
  DBG_LOG(DBG_BOOT, "settings restored from flash\r\n");
}

/*
 * Apply one register record sent by the gateway ('R' + REG_LEN bytes).
 * The element is found by type, function and number. The change is stored
 * only when it differs from the current table.
 */
static void applyGatewayRecord(const uint8_t *rec) {
  for (uint8_t e = 0; e < ELEMENTS; e++) {
    uint8_t *r = &regs[REG_LEN * e];
    if ((r[0] == rec[0]) && (r[1] == rec[1]) && (r[2] == rec[2])) {
      if (memcmp(r, rec, REG_LEN) == 0) {
        DBG_LOG(DBG_CONF, "gateway record %u unchanged\r\n", e);
        return;
      }
      memcpy(r, rec, REG_LEN);
      r[REG_LEN - 1] = 0;                 // name always terminated
      DBG_LOG(DBG_CONF, "gateway record %u updated: setting 0x%02X%02X, name %s\r\n",
              e, r[3], r[4], &r[5]);
      settingsSave();
      return;
    }
  }
  DBG_LOG(DBG_CONF, "gateway record for %c-%c-%u not found, ignored\r\n",
          rec[0], rec[1], rec[2]);
}

/*
 * Status LED (PC13, active high)
 *   one short blink  = packet sent
 *   two short blinks = packet sent AND acknowledged by the gateway
 *   one blink only   = sent, no ACK from the gateway (after MSG_REPEAT tries)
 */
#define LED_LINE     PAL_LINE(GPIOC, GPIOC_LED)
#define LED_BLINK_MS 40   // length of one blink
#define LED_GAP_MS   80   // gap between the two ACK blinks

static void ledBlink(uint32_t onMs) {
  palSetLine(LED_LINE);
  chThdSleepMilliseconds(onMs);
  palClearLine(LED_LINE);
}

/*
 * Send to the gateway with LED feedback. rfm69SendWithRetry() requests an ACK
 * and returns RF69_RSLT_OK only when the gateway acknowledged the packet.
 */
static int8_t sendToGateway(const void *data, uint8_t len) {
  int8_t r = rfm69SendWithRetry(GATEWAY_ID, data, len, MSG_REPEAT);

  ledBlink(LED_BLINK_MS);                // sent
  if (r == RF69_RSLT_OK) {               // acknowledged by gateway
    chThdSleepMilliseconds(LED_GAP_MS);
    ledBlink(LED_BLINK_MS);
  }
  return r;
}

/*
 * Send all register records to the gateway ('R' packets)
 */
static void sendConf(uint32_t delayMs) {
  uint8_t count = 0;

  if (delayMs) chThdSleepMilliseconds(delayMs); // avoid contention with other nodes

  while (count < sizeof(regs)) {
    msgOut[0] = 'R';
    memcpy(&msgOut[1], &regs[count], REG_LEN);
    sendToGateway(msgOut, REG_LEN + 1);
    count += REG_LEN;
  }
  DBG_LOG(DBG_CONF, "conf sent\r\n");
}

/*
 * Ping: 'C' + 2
 */
static int8_t sendPing(void) {
  msgOut[0] = 'C';
  msgOut[1] = 2; // NODE_CMD_PING
  return sendToGateway(msgOut, 2);
}

/*
 * Sensor value: 'S', function, number, float (7 bytes)
 */
static int8_t sendValue(uint8_t element, float value) {
  floatConv_t u;
  u.val = value;
  msgOut[0] = 'S';
  msgOut[1] = regs[(REG_LEN * element) + 1];
  msgOut[2] = regs[(REG_LEN * element) + 2];
  memcpy(&msgOut[3], u.b, 4);
  return sendToGateway(msgOut, 7);
}

/*
 * Output state: 'O', function, number, float. The gateway shows it in Home Assistant.
 */
static int8_t sendOutputState(uint8_t element, float value) {
  floatConv_t u;
  u.val = value;
  msgOut[0] = 'O';
  msgOut[1] = regs[(REG_LEN * element) + 1];
  msgOut[2] = regs[(REG_LEN * element) + 2];
  memcpy(&msgOut[3], u.b, 4);
  return sendToGateway(msgOut, 7);
}

/*
 * Heater relay. Only the radio thread changes it (from the gateway's 'I' packet).
 */
static void heaterSet(uint8_t on) {
  palWriteLine(HEATER_LINE, on ? PAL_HIGH : PAL_LOW);
}

static uint8_t heaterIsOn(void) {
  return palReadLine(HEATER_LINE) == PAL_HIGH;
}

/*
 * Radio receive thread: handles commands from the gateway
 */
static THD_WORKING_AREA(waRadioThread, 512);
static THD_FUNCTION(RadioThread, arg) {
  (void)arg;
  chRegSetThreadName("radio");

  while (true) {
    msg_t resp = chBSemWaitTimeout(&rfm69DataReceived, TIME_INFINITE);

    if ((resp == MSG_OK) && (rfm69GetData() == RF69_RSLT_OK)) {
      DBG_LOG(DBG_RADIO, "rx from %u, len %u, first byte '%c'\r\n",
              rfm69Data.senderId, rfm69Data.length, rfm69Data.data[0]);

      if ((rfm69Data.data[0] == 'C') && (rfm69Data.data[1] == 1)) {
        // Gateway asks for registration (NODE_CMD_REGISTRATION)
        sendConf(0);
      } else if ((rfm69Data.data[0] == 'R') && (rfm69Data.senderId == GATEWAY_ID) &&
                 (rfm69Data.length == REG_LEN + 1)) {
        // Gateway changed a register record (Apply on the Nodes page)
        applyGatewayRecord(&rfm69Data.data[1]);
      } else if ((rfm69Data.data[0] == 'I') && (rfm69Data.senderId == GATEWAY_ID) &&
                 (rfm69Data.length >= 6) && (rfm69Data.data[1] == HEATER_ELEMENT)) {
        // Control: 'I', number, float value. Value above 0.5 = heater on.
        floatConv_t v;
        memcpy(v.b, &rfm69Data.data[2], 4);
        heaterSet(v.val > 0.5f);
        DBG_LOG(DBG_HEATER, "heater: %s (command %d)\r\n",
                heaterIsOn() ? "on" : "off", (int)(v.val * 10));
      }
    }
  }
}

/*
 * Application entry point
 */
int main(void) {
  halInit();
  chSysInit();

  // LED
  palSetPadMode(GPIOC, GPIOC_LED, PAL_MODE_OUTPUT_PUSHPULL);

  // Console
  palSetPadMode(GPIOA, GPIOA_TX1, PAL_MODE_STM32_ALTERNATE_PUSHPULL);
  palSetPadMode(GPIOA, GPIOA_RX1, PAL_MODE_INPUT);
  sdStart(&SD1, &serialCfg);

  // SPI1 + RFM69 pins
  palSetPadMode(GPIOA, GPIOA_SCK, PAL_MODE_STM32_ALTERNATE_PUSHPULL);
  palSetPadMode(GPIOA, GPIOA_MISO, PAL_MODE_INPUT);
  palSetPadMode(GPIOA, GPIOA_MOSI, PAL_MODE_STM32_ALTERNATE_PUSHPULL);
  palSetPadMode(GPIOA, GPIOA_SS, PAL_MODE_OUTPUT_PUSHPULL);
  palSetLineMode(LINE_RADIO_INT, PAL_MODE_INPUT);

  // Heater relay: off until the gateway asks for it
  palSetLineMode(HEATER_LINE, PAL_MODE_OUTPUT_PUSHPULL);
  heaterSet(0);

  DBG_LOG(DBG_BOOT, "\r\nOHS boiler node, node %u -> gateway %u, net %u\r\n",
          NODE_ID, GATEWAY_ID, NETWORK_ID);

  si7020Init();
  pzemInit();
  spiStart(&SPID1, &spi1cfg);
  rfm69Start(&rfm69cfg);
  rfm69SetHighPower(true); // RFM69HCW

#if defined(RADIO_KEY)
  rfm69Encrypt(RADIO_KEY);
  DBG_LOG(DBG_BOOT, "AES encryption enabled\r\n");
#else
  DBG_LOG(DBG_BOOT, "WARNING: no secrets.h, radio is NOT encrypted\r\n");
#endif

  setDefaultRegs();
  settingsLoad();   // restore gateway changes from flash (if any)
  chThdCreateStatic(waRadioThread, sizeof(waRadioThread), NORMALPRIO, RadioThread, NULL);

  // Register at boot, staggered by node address
  sendConf(NODE_ID * 1000);

  while (true) {
    float tempC = 0.0f, humPct = 0.0f;
    pzemData_t pz;
    bool haveTH = si7020Read(&tempC, &humPct);
    bool havePz = pzemRead(&pz);

    if (!haveTH) DBG_LOG(DBG_SENSORS, "si7020 read failed: step %u\r\n", si7020LastStep);
    if (!havePz) DBG_LOG(DBG_SENSORS, "pzem read failed\r\n");

    // Integer printout (chprintf has no float support here)
    if (haveTH && havePz) {
      DBG_LOG(DBG_SENSORS, "T %d (0.1C) H %d (0.1%%) P %d W E %d Wh V %d (0.1V) I %d mA F %d (0.1Hz) PF %d%%\r\n",
              (int)(tempC * 10), (int)(humPct * 10), (int)pz.power, (int)(pz.energyKwh * 1000),
              (int)(pz.voltage * 10), (int)(pz.current * 1000), (int)(pz.frequency * 10),
              (int)pz.powerFactor);
    }

    int8_t r0 = RF69_RSLT_OK, r1 = RF69_RSLT_OK, r2 = RF69_RSLT_OK, r3 = RF69_RSLT_OK;
    int8_t r4 = RF69_RSLT_OK, r5 = RF69_RSLT_OK, r6 = RF69_RSLT_OK, r7 = RF69_RSLT_OK;
    int8_t rp = sendPing();
    (void)rp;

    if (haveTH) {
      r0 = sendValue(0, tempC);
      r1 = sendValue(1, humPct);
    }
    if (havePz) {
      r2 = sendValue(2, pz.power);
      r3 = sendValue(3, pz.energyKwh);
      r4 = sendValue(4, pz.voltage);
      r5 = sendValue(5, pz.current);
      r6 = sendValue(6, pz.frequency);
      r7 = sendValue(7, pz.powerFactor);
    }

    DBG_LOG(DBG_SENSORS, "sent: T %s H %s P %s E %s V %s I %s F %s PF %s\r\n",
            haveTH ? ((r0 == RF69_RSLT_OK) ? "ok" : "NO ACK") : "-",
            haveTH ? ((r1 == RF69_RSLT_OK) ? "ok" : "NO ACK") : "-",
            havePz ? ((r2 == RF69_RSLT_OK) ? "ok" : "NO ACK") : "-",
            havePz ? ((r3 == RF69_RSLT_OK) ? "ok" : "NO ACK") : "-",
            havePz ? ((r4 == RF69_RSLT_OK) ? "ok" : "NO ACK") : "-",
            havePz ? ((r5 == RF69_RSLT_OK) ? "ok" : "NO ACK") : "-",
            havePz ? ((r6 == RF69_RSLT_OK) ? "ok" : "NO ACK") : "-",
            havePz ? ((r7 == RF69_RSLT_OK) ? "ok" : "NO ACK") : "-");

    // Heater state, every cycle, so the gateway and Home Assistant always know it
    (void)sendOutputState(HEATER_ELEMENT, heaterIsOn() ? 1.0f : 0.0f);

    chThdSleepMilliseconds(SENSOR_PERIOD_MS);
  }
}
