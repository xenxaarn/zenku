#ifndef ZENKU_INPUT_H
#define ZENKU_INPUT_H

#include <types.h>
#include <zenku_abi.h>

/*
 * Kernel event queues behind /dev/input/event0 (keyboard) and
 * /dev/input/mouse0. Drivers push from IRQ context; readers pop from
 * syscall context. Both paths mask interrupts around the ring indices.
 */

void input_push_key(uint8_t scancode);
void input_push_mouse_rel(int dx, int dy);
void input_push_mouse_button(int button, bool down);

/* Pop the oldest event. Returns 0 on success and -EAGAIN when empty. */
int input_read_key(struct zenku_input_event *out);
int input_read_mouse(struct zenku_input_event *out);

bool input_key_pending(void);
bool input_mouse_pending(void);

/* Readiness for poll(2): returns ZENKU_POLLIN when events are queued. */
short input_poll(bool mouse, short events);

#endif /* ZENKU_INPUT_H */
