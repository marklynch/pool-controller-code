#ifndef DEVICE_ADDRESS_H
#define DEVICE_ADDRESS_H

#include <stdint.h>

// Bus device addresses, as they appear in a frame's source (bytes 1-2) and
// destination (bytes 3-4), big-endian. The upper 12 bits name a device family
// and the low nibble the model within it: see PROTOCOL.md, Device Addresses.
// get_device_name() gives each one its display name. Names for addresses not
// yet seen on a bus come from the Touchscreen's own device name table.

#define ADDR_BROADCAST              0xFFFF
#define ADDR_SELF                   0xAC1D  // This firmware ("Pool Controller ESP32"), the source of every frame framing_build() makes

#define ADDR_DELTA_LIGHTING         0x0040
#define ADDR_CONNECT_LITE           0x0041
#define ADDR_TOUCHSCREEN            0x0050
#define ADDR_RELAY_BOARD            0x0060
#define ADDR_PLUS4_RELAY_BOARD      0x0061
#define ADDR_CONNECT_8_10           0x0062
#define ADDR_CONNECT_LITE_PLUS      0x0063
#define ADDR_INTERNAL_CHANNELS      0x006F
#define ADDR_GENUS_HEATER           0x0070
#define ADDR_VIRON_HEATER           0x0071
#define ADDR_HINRG_GAS_HEATER       0x0072
#define ADDR_ICI_GAS_HEATER         0x0074
#define ADDR_ALL_HEATERS            0x007F
#define ADDR_VX_CHLORINATOR_TM      0x0080
#define ADDR_VX11S_V3_CHLORINATOR   0x0081
#define ADDR_E_SERIES_CHLORINATOR   0x0082
#define ADDR_US_VX_CHLORINATOR      0x0083
#define ADDR_VIRON_CHLORINATOR      0x0084
#define ADDR_ROLACHEM               0x0090
#define ADDR_VIRON_XT_PUMP          0x00A0
#define ADDR_SOLAR_PUMP             0x00A1
#define ADDR_VIRON_THREE_SPEED_PUMP 0x00A2
#define ADDR_GENUS_II_FM_RECEIVER   0x00B0
#define ADDR_WIRELESS_TRANSCEIVER   0x00B1
#define ADDR_RF_HANDHELD_REMOTE     0x00B2
#define ADDR_SPA_REMOTE_TM          0x00C0
#define ADDR_SPA_REMOTE_NT          0x00C1
#define ADDR_PLUS4_CONTROLLER       0x00C2
#define ADDR_SOLAR_CONTROLLER       0x00D0
#define ADDR_SOLAR_ROOF_SENSOR      0x00D1
#define ADDR_INTERNET_GATEWAY       0x00F0

// Heater devices sit in this range; ADDR_ALL_HEATERS (0x007F), just above it,
// is a destination no device sends from
#define ADDR_HEATER_FIRST           0x0070
#define ADDR_HEATER_LAST            0x007E

// The two bytes of an address, as a frame carries them
#define ADDR_HI(addr) ((uint8_t)((addr) >> 8))
#define ADDR_LO(addr) ((uint8_t)((addr) & 0xFF))

// An address from its two bytes
static inline uint16_t addr_from_bytes(uint8_t hi, uint8_t lo)
{
    return (uint16_t)(((uint16_t)hi << 8) | lo);
}

#endif // DEVICE_ADDRESS_H
