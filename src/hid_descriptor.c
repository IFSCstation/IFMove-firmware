#include "hid_descriptor.h"
#include "gamepad.h"

// Descritor HID: botoes, hat, X/Y/Z/Rz e Rx/Ry/Slider (movimento).
// Deve bater byte a byte com gamepad_report_t.
const uint8_t gp_hid_descriptor[] = {
    0x05, 0x01,                     // Usage Page (Generic Desktop)
    0x09, 0x05,                     // Usage (Game Pad)
    0xA1, 0x01,                     // Collection (Application)
    0x85, GP_REPORT_ID,             //   Report ID (1 = Input Report)

    // Botoes + padding ate completar 16 bits
    0x05, 0x09,                     //   Usage Page (Button)
    0x19, 0x01,                     //   Usage Minimum (1)
    0x29, GP_BUTTON_COUNT,          //   Usage Maximum
    0x15, 0x00,                     //   Logical Minimum (0)
    0x25, 0x01,                     //   Logical Maximum (1)
    0x75, 0x01,                     //   Report Size (1)
    0x95, GP_BUTTON_COUNT,          //   Report Count
    0x81, 0x02,                     //   Input (Data,Var,Abs)
    0x75, 0x01,                     //   Report Size (1)
    0x95, (16 - GP_BUTTON_COUNT),   //   Report Count (padding)
    0x81, 0x03,                     //   Input (Const)

    // Hat switch (4 bits) + 4 bits de padding
    0x05, 0x01,                     //   Usage Page (Generic Desktop)
    0x09, 0x39,                     //   Usage (Hat Switch)
    0x15, 0x00,                     //   Logical Minimum (0)
    0x25, 0x07,                     //   Logical Maximum (7)
    0x35, 0x00,                     //   Physical Minimum (0)
    0x46, 0x3B, 0x01,               //   Physical Maximum (315)
    0x65, 0x14,                     //   Unit (Degrees)
    0x75, 0x04,                     //   Report Size (4)
    0x95, 0x01,                     //   Report Count (1)
    0x81, 0x42,                     //   Input (Data,Var,Abs,Null state)
    0x75, 0x04,                     //   Report Size (4)
    0x95, 0x01,                     //   Report Count (1)
    0x81, 0x03,                     //   Input (Const)
    0x35, 0x00,                     //   Physical Minimum (0)
    0x45, 0x00,                     //   Physical Maximum (0)
    0x65, 0x00,                     //   Unit (None)

    // Sticks: X, Y, Z, Rz (int16, -32767..32767)
    0x05, 0x01,                     //   Usage Page (Generic Desktop)
    0x09, 0x30,                     //   Usage (X)
    0x09, 0x31,                     //   Usage (Y)
    0x09, 0x32,                     //   Usage (Z)
    0x09, 0x35,                     //   Usage (Rz)
    0x16, 0x01, 0x80,               //   Logical Minimum (-32767)
    0x26, 0xFF, 0x7F,               //   Logical Maximum (32767)
    0x75, 0x10,                     //   Report Size (16)
    0x95, 0x04,                     //   Report Count (4)
    0x81, 0x02,                     //   Input (Data,Var,Abs)

    // Movimento: Rx, Ry, Slider
    0x09, 0x33,                     //   Usage (Rx)
    0x09, 0x34,                     //   Usage (Ry)
    0x09, 0x36,                     //   Usage (Slider)
    0x16, 0x01, 0x80,               //   Logical Minimum (-32767)
    0x26, 0xFF, 0x7F,               //   Logical Maximum (32767)
    0x75, 0x10,                     //   Report Size (16)
    0x95, 0x03,                     //   Report Count (3)
    0x81, 0x02,                     //   Input (Data,Var,Abs)

    // ==== Output Report: RGB LED (Report ID 2) ====
    // This allows the host to set the LED color via SET_REPORT (Output)
    0x85, 0x02,                     //   Report ID (2)
    0x09, 0x30,                     //   Usage (X) -> Red
    0x09, 0x31,                     //   Usage (Y) -> Green
    0x09, 0x32,                     //   Usage (Z) -> Blue
    0x15, 0x00,                     //   Logical Minimum (0)
    0x25, 0xFF,                     //   Logical Maximum (255)
    0x75, 0x08,                     //   Report Size (8 bits)
    0x95, 0x03,                     //   Report Count (3 bytes: R, G, B)
    0x91, 0x02,                     //   Output (Data,Var,Abs)

    0xC0                            // End Collection
};

const size_t gp_hid_descriptor_len = sizeof(gp_hid_descriptor);