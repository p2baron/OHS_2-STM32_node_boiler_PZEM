Boiler node firmware for the [Open Home Security](https://openhomesecurity.blogspot.com/) alarm system. Built for an STM32F103 ("STM32 Radio Node Mini") board with an RFM69HCW 868 MHz radio. It measures the power use of a domestic hot water (DHW) boiler with a PZEM-004T v4 energy meter, reads the temperature and humidity of the board, and switches a latching relay that controls the boiler's electric heating. The node sends its readings to the OHS gateway, which forwards them to MQTT and Home Assistant.

## Gateway requirement

The modified OHS gateway is needed for the heater switch, the max heating time input and the event sensor:
[p2baron/OHS_2-gateway](https://github.com/p2baron/OHS_2-gateway), branch `master`
at `ac68a91` or later. The node uses the sensor functions the upstream gateway already knows
(`T`, `H`, `p`, `e`, `V`, `c`) and these functions, which need the modified gateway:

| Function | Type | Used for |
|---|---|---|
| `y` | `I` | heater switch (element 8) |
| `n` | `I` | max heating time number input (element 10) |
| `x` | `S` | "Boiler event" text sensor (element 6) |
| `F` | `S` | heating minutes (element 9) |

Upstream has no `I` command path, no `O` handler and no number input (see the weather node
README for the full list).

## Hardware

- STM32 Radio Node Mini V1.0 (STM32F103C8T6), RFM69HCW 868 MHz module.
- Radio: SPI1 (PA4 NSS, PA5 SCK, PA6 MISO, PA7 MOSI), IRQ on PA3.
- Temperature and humidity: Si7020-A20 on PB8 (SCL) and PB9 (SDA), address 0x40, read with
  bit-banged I2C. The board schematic shows a Si7020. The HTU21D uses the same address and commands.
  The ChibiOS I2C peripheral did not get an acknowledge from the sensor on this board, so the
  driver uses GPIO instead.
- Energy meter: PZEM-004T v4 on USART1 (PA9 TX, PA10 RX), 9600 8N1, Modbus RTU, slave 0xF8.
- Heater relay: latching relay on PA8, active high. Each 500 ms pulse toggles the relay.
  PA8 is also the charger STAT net through JP2, which must stay open.
- Debug console: USART3 on PB10 (TX) and PB11 (RX), 115200 8N1.
- Status LED on PC13.
- Power: the relay module should have its own 5 V supply, not the 3V3 rail (it browned out the board).

## Radio addressing

| Item | Value |
|---|---|
| Node address | 11 (`NODE_ID`) |
| Gateway address | 1 (`GATEWAY_ID`) |
| Network ID | 100 (`NETWORK_ID`) |
| Frequency | 868 MHz |
| Encryption | AES, key from `secrets.h` (see below) |

The gateway lists this node as address 26 (`senderId + RADIO_UNIT_OFFSET`).

## Sensors and output

| Element | Function | Value |
|---|---|---|
| 0 | `T` Temperature | °C (Si7020) |
| 1 | `H` Humidity | % (Si7020) |
| 2 | `p` Power | W (PZEM) |
| 3 | `e` Energy | kWh, total since the meter was reset (PZEM) |
| 4 | `V` Voltage | V (PZEM) |
| 5 | `c` Current | A (PZEM) |
| 6 | `x` Boiler event | text: short event messages (see below) |
| 7 | – | unused (frequency and power factor are read but not sent) |
| 8 | `y` Heater (type `I`) | output: 1 = heating detected, 0 = not heating |
| 9 | `F` Heating (min) | minutes of the current heating run |
| 10 | `n` Max heating (min) | number input (type `I`): 0 = no limit, 1 to 240 minutes, default 60 |

Every 10 s the node reads the sensors and sends the values. The heating state and the
heating minutes are sent every cycle. A sensor that fails to read is skipped for that cycle.

## Heater control

- **Relay:** one 500 ms pulse on PA8 toggles the latching relay. The node pulses only when the
  gateway command differs from the state it believes the relay is in.
- **Heating detection:** the boiler is heating when the PZEM reads more than 100 W. The node
  stops counting after 3 low readings in a row.
- **Heating minutes:** count up while heating is detected, and drop to 0 when it stops.
- **Max heating time:** when a heating run reaches the limit, the node pulses the relay off and
  ignores ON commands until the gateway sends OFF. A limit of 0 means no limit.
- The node has no fail-safe if the gateway goes silent.

## Boiler event sensor

"Boiler event" (element 6) is a text sensor. The node sends a message once when the event
happens (up to 55 characters each):

| Message | When |
|---|---|
| `PZEM not responding` / `PZEM back` | the meter stops or resumes answering |
| `Max heat N min reached, heater off` | the hard limit switches the heater off |
| `Heater ON command` / `Heater OFF command` | the gateway (or HA) sends a command |
| `Heater ON refused, max heat reached` | ON arrives while the limit lockout is active |
| `Supply low, N mV` | VDD falls below 3000 mV (sent once, re-arms above 3100 mV) |
| `Settings saved` | the node writes its settings to flash |

## Building

Needs `arm-none-eabi-gcc` and a checkout of
[vysocan/ChibiOS_21.11.x](https://github.com/vysocan/ChibiOS_21.11.x), which
contains the `OHS_STM32_F103_MINI` board files.

```bash
make CHIBIOS=/path/to/ChibiOS_21.11.x
```

To build without the debug console (no USART3 output, smaller image):

```bash
make DEBUG_ENABLE=0 CHIBIOS=/path/to/ChibiOS_21.11.x
```

## Flashing

Flash `build/ch.bin` to `0x08000000` with an ST-Link:

```bash
st-flash --connect-under-reset write build/ch.bin 0x08000000
```

## Encryption key

The radio key is not stored in this repo. Create `secrets.h` from the example:

```bash
cp secrets.h.example secrets.h
# then edit RADIO_KEY to match the gateway's radio key (16 characters)
```

`secrets.h` is git-ignored. Without it the build compiles but the radio is not encrypted,
and a warning is printed to the console.

## Debug output

The console (USART3, PB10/PB11) prints in groups. Each group is a switch in `config.h`; set it
to 1 to see its lines, 0 to hide them. The whole console can be left out at build time with
`make DEBUG_ENABLE=0`.

| Switch | Default | Shows |
|---|---|---|
| `DBG_BOOT` | 1 | Start-up banner, AES state, settings saved/restored, flash errors |
| `DBG_CONF` | 1 | Register records received from the gateway, `conf sent` |
| `DBG_RADIO` | 0 | Every received packet |
| `DBG_SENSORS` | 1 | Sensor readings each cycle, VDD, and whether each value was sent ok / NO ACK |
| `DBG_HEATER` | 1 | Heater commands from the gateway and the resulting state |

## Open points

- **Relay state after a reset:** the node assumes the relay is off at boot, but a latching relay
  keeps its position through a reset. Accepted for now; the owner decided it is not important.
- **Power-up glitch:** until the firmware starts, PA8 is an input. Add a pull-down
  resistor on the relay driver so the relay stays off during reset.

## Layout

- `main.c` – application: radio, sensors, heater control, event messages, settings.
- `config.h` – addresses, timing, relay pin, limits and debug switches.
- `source/si7020.*` – temperature and humidity, bit-banged I2C on PB8/PB9.
- `source/pzem.*` – PZEM-004T v4 Modbus reader on USART1.
- `source/vdd.*` – supply voltage from the internal reference.
- `source/rfm69*.{c,h}` – RFM69 driver, copied from the OHS fingerprint node.
- `cfg/` – ChibiOS HAL/RT configuration, copied from the OHS fingerprint node.
