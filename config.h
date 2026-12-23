/*
 * config.h - boiler node settings
 */
#ifndef CONFIG_H_
#define CONFIG_H_

// Radio addressing (must match the gateway)
#define NODE_ID             11    // This node's RFM69 address (gateway sees it as 11 + RADIO_UNIT_OFFSET)
#define GATEWAY_ID          1     // OHS gateway RFM69 address
#define NETWORK_ID          100   // OHS network ID
#define RADIO_FREQ          RF69_868MHZ

// Registration / messaging
#define VERSION             1     // Bump when the default register table changes
#define REG_LEN             21    // Size of one register record: type, function, number, setting(2), name(16)
#define NODE_NAME_SIZE      16    // As defined on gateway
#define MSG_REPEAT          3     // Retries per message
#define ELEMENTS           11     // Elements: temperature, humidity, power, energy, voltage, current, (6 and 7 unused: frequency and power factor are not sent), heater output, heating time, max heating time

// Measurement timing
#define SENSOR_PERIOD_MS    10000 // how often the sensors are read and sent

// PZEM-004T v4 slave address (factory default 0xF8)
#define PZEM_SLAVE_ADDR     0xF8

// Heater output (relay) on PA8, active high. PA8 is also the charger STAT net via JP2
// (normally open); keep JP2 open when the relay is used.
#define HEATER_LINE         PAL_LINE(GPIOA, 8U)
#define HEATER_ELEMENT      8     // element number of the heater output (see setDefaultRegs)
#define HEATER_RUNTIME_ELEMENT 9  // element number of the heating time in minutes (see setDefaultRegs)
#define HEATER_PULSE_MS     500   // latching relay: one pulse toggles the relay
#define HEATER_THRESHOLD_W  100.0f  // the boiler is heating when the meter sees more than this
#define HEATER_OFF_SAMPLES  3     // heating stops after this many readings below the threshold
#define HEATER_MAX_ELEMENT  10    // element number of the max heating time input (see setDefaultRegs)
#define HEATER_MAX_MINUTES_DEFAULT 60  // hard limit: the heater is switched off after this long (set from Home Assistant)
#define HEATER_MAX_MINUTES_MIN     1     // smallest limit; 0 means no limit
#define HEATER_MAX_MINUTES_MAX     240

// Event text sensor: short messages about the node (PZEM lost, heater command, ...)
#define EVENT_ELEMENT       6     // element number of the text sensor "Boiler event"
#define EVENT_TEXT_MAX      55    // the gateway keeps 55 characters per text message
#define VDD_LOW_MV          3000  // supply below this sends "Supply low" (once)
#define VDD_OK_MV           3100  // supply above this clears the low-supply state

// Debug console on/off. Build with `make DEBUG_ENABLE=0` to remove it (no UART, no output).
// The console is USART3 (PB10 TX, PB11 RX), 115200 8N1. The PZEM meter is on USART1 (PA9/PA10).
#ifndef DEBUG_ENABLE
#define DEBUG_ENABLE 1
#endif

// Set a group to 1 to print its lines, 0 to hide them (only when DEBUG_ENABLE is 1).
#define DBG_BOOT     1   // startup, AES state, settings load/save, flash errors
#define DBG_CONF     1   // register records from the gateway ('R'), conf sent
#define DBG_RADIO    0   // every received packet, ping acknowledged or not
#define DBG_SENSORS  1   // sensor readings each cycle, sent ok / NO ACK
#define DBG_HEATER   1   // heater output commands from the gateway and their state

#endif /* CONFIG_H_ */
