Boiler node firmware for the [Open Home Security](https://openhomesecurity.blogspot.com/) alarm system. Built for an STM32F103 ("STM32 Radio Node Mini") board with an RFM69HCW 868 MHz radio. It measures the power use of a domestic hot water (DHW) boiler with a PZEM-004T v4 energy meter, reads the temperature and humidity of the board, and switches a relay that controls the boiler's electric heating. The node sends its readings to the OHS gateway, which forwards them to MQTT and Home Assistant.

## Gateway requirement

The modified OHS gateway is needed for the heater switch:
[p2baron/OHS_2-gateway](https://github.com/p2baron/OHS_2-gateway), branch `master`
at `ac68a91` or later. This node uses only sensor functions that the upstream gateway
already knows (`T`, `H`, `p`, `e`, `V`, `c`, `q`, `o`) and the output type `I`, function `y`.
The heater switch in Home Assistant (`y`, number 8) needs the modified gateway: upstream
has no `I` command path and no `O` handler (see the weather node README for the full list).

## Hardware

- STM32 Radio Node Mini V1.0 (STM32F103C8T6), RFM69HCW 868 MHz module.
- Radio: SPI1 (PA4 NSS, PA5 SCK, PA6 MISO, PA7 MOSI), IRQ on PA3.
- Temperature and humidity: Si7020-A20 on PB8 (SCL) and PB9 (SDA), address 0x40, read with
  bit-banged I2C. The board schematic shows a Si7020. The HTU21D uses the same address and commands.
  The ChibiOS I2C peripheral did not get an acknowledge from the sensor on this board, so the
  driver uses GPIO instead.
- Energy meter: PZEM-004T v4 on USART3 (PB10 TX, PB11 RX), 9600 8N1, Modbus RTU, slave 0xF8.
- Heater relay: PA0, active high. The relay is off at boot.
- Console (debug output): USART1 on PA9 (TX) and PA10 (RX), 115200 8N1.
- Status LED on PC13.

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
| 6 | `q` Frequency | Hz (PZEM) |
| 7 | `o` Power factor | % (PZEM, 0.01 units) |
| 8 | `y` Heater (type `I`) | output: on = relay closed |

Every 10 s the node reads both sensors and sends the values. The heater state is reported
every cycle. A sensor that fails to read is skipped for that cycle.

## Building

Needs `arm-none-eabi-gcc` and a checkout of
[vysocan/ChibiOS_21.11.x](https://github.com/vysocan/ChibiOS_21.11.x), which
contains the `OHS_STM32_F103_MINI` board files.

```bash
make CHIBIOS=/path/to/ChibiOS_21.11.x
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

The console prints in groups. Each group is a switch in `config.h`; set it to 1 to see
its lines, 0 to hide them.

| Switch | Default | Shows |
|---|---|---|
| `DBG_BOOT` | 1 | Start-up banner, AES state, settings saved/restored, flash errors |
| `DBG_CONF` | 1 | Register records received from the gateway, `conf sent` |
| `DBG_RADIO` | 0 | Every received packet |
| `DBG_SENSORS` | 1 | Sensor readings each cycle and whether each value was sent ok / NO ACK |
| `DBG_HEATER` | 1 | Heater commands from the gateway and the resulting state |

## Open points

- **Heater fail-safe:** when the gateway goes silent, the heater should switch off. Not
  implemented yet; to be decided with the owner.
- **Power-up glitch:** until the firmware starts, PA0 is an input. Add a pull-down
  resistor on the relay driver so the relay stays off during reset.

## Layout

- `main.c` – application: radio, sensors, heater output, settings.
- `config.h` – addresses, timing, relay pin and debug switches.
- `source/si7020.*` – temperature and humidity, bit-banged I2C on PB8/PB9.
- `source/pzem.*` – PZEM-004T v4 Modbus reader.
- `source/rfm69*.{c,h}` – RFM69 driver, copied from the OHS fingerprint node.
- `cfg/` – ChibiOS HAL/RT configuration, copied from the OHS fingerprint node.
