// nogamepad.c: Windows only. Keeps GLFW (inside raylib) from looking for gamepads, which we
// don't use. The first joystick call has DirectInput ask every HID device what it is, and one
// that doesn't answer holds up the start: 30 seconds, on a machine that has such a device.
//
// build.sh links with --wrap for these two, the ones raylib makes by itself (as the window
// opens, and every frame), so they come here instead. With no joystick ever present, raylib
// doesn't get to the others.
#if defined(_WIN32)

typedef void (*JoystickCallback)(int id, int event);

int __wrap_glfwJoystickPresent(int id);
JoystickCallback __wrap_glfwSetJoystickCallback(JoystickCallback callback);

int __wrap_glfwJoystickPresent(int id) { (void)id; return 0; }
JoystickCallback __wrap_glfwSetJoystickCallback(JoystickCallback callback) { (void)callback; return 0; }

#else
typedef int NoGamepadUnused;   // (a C file can't be empty)
#endif
