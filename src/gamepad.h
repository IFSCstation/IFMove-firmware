#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Formato do relatorio HID. Se mudar esta struct, atualize hid_descriptor.c.
// ---------------------------------------------------------------------------

#define GP_REPORT_ID 1
#define GP_BUTTON_COUNT 15 // 1..15 (o descritor completa o resto com padding)
#define GP_AXIS_MIN (-32767)
#define GP_AXIS_MAX 32767

typedef enum
{
    GP_HAT_UP = 0,
    GP_HAT_UP_RIGHT,
    GP_HAT_RIGHT,
    GP_HAT_DOWN_RIGHT,
    GP_HAT_DOWN,
    GP_HAT_DOWN_LEFT,
    GP_HAT_LEFT,
    GP_HAT_UP_LEFT,
    GP_HAT_NEUTRAL,
} gp_hat_t;

typedef struct __attribute__((packed))
{
    uint16_t buttons;   // bit 0 = botao 1 ... bit 13 = botao 14
    uint8_t hat;        // gp_hat_t
    int16_t x, y;       // analogico esquerdo  (eixos X, Y)
    int16_t z, rz;      // analogico direito   (eixos Z, Rz)
    int16_t gx, gy, gz; // movimento           (eixos Rx, Ry, Slider)
} gamepad_report_t;

_Static_assert(sizeof(gamepad_report_t) == 17, "gamepad_report_t nao bate com o descritor HID");
_Static_assert(GP_BUTTON_COUNT >= 1 && GP_BUTTON_COUNT <= 15, "GP_BUTTON_COUNT deve estar entre 1 e 15");

// Tudo neutro: sem botoes, hat solto e eixos no centro.
static inline void gp_report_init(gamepad_report_t *r)
{
    memset(r, 0, sizeof(*r));
    r->hat = GP_HAT_NEUTRAL;
}

// n = 1..GP_BUTTON_COUNT
static inline void gp_set_button(gamepad_report_t *r, int n, bool pressed)
{
    if (n < 1 || n > GP_BUTTON_COUNT)
    {
        return;
    }
    const uint16_t mask = (uint16_t)(1u << (n - 1));
    if (pressed)
    {
        r->buttons |= mask;
    }
    else
    {
        r->buttons &= (uint16_t)~mask;
    }
}

// Converte 4 direcoes em valor de hat (direcoes opostas se cancelam).
static inline uint8_t gp_hat_from_dpad(bool up, bool right, bool down, bool left)
{
    if (up && down)
    {
        up = false;
        down = false;
    }
    if (left && right)
    {
        left = false;
        right = false;
    }

    if (up && right)
        return GP_HAT_UP_RIGHT;
    if (down && right)
        return GP_HAT_DOWN_RIGHT;
    if (down && left)
        return GP_HAT_DOWN_LEFT;
    if (up && left)
        return GP_HAT_UP_LEFT;
    if (up)
        return GP_HAT_UP;
    if (right)
        return GP_HAT_RIGHT;
    if (down)
        return GP_HAT_DOWN;
    if (left)
        return GP_HAT_LEFT;
    return GP_HAT_NEUTRAL;
}
