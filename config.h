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
#define ELEMENTS            9     // Elements: temperature, humidity, power, energy, voltage, current, frequency, power factor, heater output

// Measurement timing
#define SENSOR_PERIOD_MS    10000 // how often the sensors are read and sent

// PZEM-004T v4 slave address (factory default 0xF8)
#define PZEM_SLAVE_ADDR     0xF8

// Heater output (relay) on PA0, active high
#define HEATER_LINE         PAL_LINE(GPIOA, 0U)
#define HEATER_ELEMENT      8     // element number of the heater output (see setDefaultRegs)

// Serial debug output: console is USART1 (PA9 TX, PA10 RX), 115200 8N1.
// Set a group to 1 to print its lines, 0 to hide them.
#define DBG_BOOT     1   // startup, AES state, settings load/save, flash errors
#define DBG_CONF     1   // register records from the gateway ('R'), conf sent
#define DBG_RADIO    0   // every received packet, ping acknowledged or not
#define DBG_SENSORS  1   // sensor readings each cycle, sent ok / NO ACK
#define DBG_HEATER   1   // heater output commands from the gateway and their state

#endif /* CONFIG_H_ */
