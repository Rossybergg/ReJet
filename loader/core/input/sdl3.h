/* The few parts of SDL 3 (libsdl.org, zlib licence) that ReJet uses for controllers, called from SDL3.dll beside
 * ReJet.exe. Loaded by hand rather than linked, so ReJet still starts, with XInput controllers and the keyboard, when
 * the DLL is missing. Names and values as in SDL 3.4's own headers. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SDLCALL __cdecl
#define SDL_INIT_GAMEPAD 0x00002000u

typedef uint32_t SDL_JoystickID;
typedef struct SDL_Gamepad SDL_Gamepad;
typedef struct SDL_Joystick SDL_Joystick;

enum { /* SDL_GamepadButton */
    SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
    SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_GUIDE, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK,
    SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
    SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
    SDL_GAMEPAD_BUTTON_MISC1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,
    SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, SDL_GAMEPAD_BUTTON_TOUCHPAD
};
enum { /* SDL_GamepadAxis; sticks -32768 to 32767 with down positive, triggers 0 to 32767 */
    SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY,
    SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_GAMEPAD_AXIS_COUNT
};
#define SDL_JOYSTICK_TYPE_GAMEPAD 1

typedef struct SDL_VirtualJoystickDesc { /* a pretend controller (REJET_VIRTUALPAD); version = its size */
    uint32_t version;
    uint16_t type, padding, vendor_id, product_id, naxes, nbuttons, nballs, nhats, ntouchpads, nsensors, padding2[2];
    uint32_t button_mask, axis_mask;
    const char *name;
    const void *touchpads, *sensors;
    void *userdata;
    void(SDLCALL *Update)(void *);
    void(SDLCALL *SetPlayerIndex)(void *, int);
    bool(SDLCALL *Rumble)(void *, uint16_t, uint16_t);
    bool(SDLCALL *RumbleTriggers)(void *, uint16_t, uint16_t);
    bool(SDLCALL *SetLED)(void *, uint8_t, uint8_t, uint8_t);
    bool(SDLCALL *SendEffect)(void *, const void *, int);
    bool(SDLCALL *SetSensorsEnabled)(void *, bool);
    void(SDLCALL *Cleanup)(void *);
} SDL_VirtualJoystickDesc;
_Static_assert(sizeof(SDL_VirtualJoystickDesc) == 84, "SDL's own size for it on x86");

/* X(result, name, arguments) */
#define SDL3_FUNCTIONS(X)                                                                 \
    X(int, SDL_GetVersion, (void))                                                        \
    X(const char *, SDL_GetError, (void))                                                 \
    X(bool, SDL_SetHint, (const char *, const char *))                                    \
    X(bool, SDL_Init, (uint32_t))                                                         \
    X(void, SDL_free, (void *))                                                           \
    X(void, SDL_SetGamepadEventsEnabled, (bool))                                          \
    X(void, SDL_SetJoystickEventsEnabled, (bool))                                         \
    X(void, SDL_UpdateGamepads, (void))                                                   \
    X(SDL_JoystickID *, SDL_GetGamepads, (int *))                                         \
    X(const char *, SDL_GetGamepadPathForID, (SDL_JoystickID))                            \
    X(int, SDL_GetRealGamepadTypeForID, (SDL_JoystickID))                                 \
    X(SDL_Gamepad *, SDL_OpenGamepad, (SDL_JoystickID))                                   \
    X(void, SDL_CloseGamepad, (SDL_Gamepad *))                                            \
    X(const char *, SDL_GetGamepadName, (SDL_Gamepad *))                                  \
    X(uint16_t, SDL_GetGamepadVendor, (SDL_Gamepad *))                                    \
    X(uint16_t, SDL_GetGamepadProduct, (SDL_Gamepad *))                                   \
    X(int, SDL_GetGamepadButtonLabel, (SDL_Gamepad *, int))                               \
    X(bool, SDL_GetGamepadButton, (SDL_Gamepad *, int))                                   \
    X(int16_t, SDL_GetGamepadAxis, (SDL_Gamepad *, int))                                  \
    X(bool, SDL_RumbleGamepad, (SDL_Gamepad *, uint16_t, uint16_t, uint32_t))             \
    X(SDL_JoystickID, SDL_AttachVirtualJoystick, (const SDL_VirtualJoystickDesc *))       \
    X(SDL_Joystick *, SDL_OpenJoystick, (SDL_JoystickID))                                 \
    X(bool, SDL_SetJoystickVirtualButton, (SDL_Joystick *, int, bool))                    \
    X(bool, SDL_SetJoystickVirtualAxis, (SDL_Joystick *, int, int16_t))
