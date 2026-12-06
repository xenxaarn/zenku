#include <console.h>
#include <fb.h>
#include <idle.h>
#include <kio.h>
#include <mouse.h>
#include <net.h>
#include <ps2.h>
#include <serial.h>
#include <types.h>

void idle_poll(void)
{
    static bool mouse_reported;
    bool activity = false;
    int before_x;
    int before_y;
    int key;

    __asm__ volatile("sti; hlt" : : : "memory");

    /* Service the NIC so a process blocked on poll()/recv() makes progress. */
    net_poll();

    /*
     * A userland compositor owns the framebuffer. Keep servicing the serial
     * console, but leave the screen, pointer, and keyboard entirely to it:
     * the kernel must not paint over the client's output.
     */
    if (fb_user_owned()) {
        /* The compositor consumes raw scancodes from /dev/input/event0, so
         * drop the console-translated keyboard copies instead of replaying
         * them into the shell prompt. Serial input stays with the console,
         * so it remains usable (and the desktop stoppable) while it runs. */
        while (keyboard_pop() >= 0) {
        }
        /* One serial byte per pass: a queued 'stop' must be fully processed
         * (and the desktop reaped) before the next command is handled. */
        key = serial_key_pop();
        if (key < 0) {
            key = serial_poll_char();
        }
        if (key >= 0) {
            console_input(key);
        }
        return;
    }

    /* Console mode only. The DHCP lease and gateway probe can block for
     * seconds in this (non-preemptible) idle path, so they must never run
     * while the compositor owns the screen. */
    net_bringup();

    /*
     * Kernel boot console: track the pointer so the user sees one before
     * the compositor starts. All window management lives in userland.
     */
    before_x = mouse_x();
    before_y = mouse_y();
    mouse_poll();
    if (mouse_x() != before_x || mouse_y() != before_y) {
        activity = true;
    }

    if (!mouse_reported && mouse_packets() > 0) {
        kprintf("mouse: pointer active (%llu packets)\n", mouse_packets());
        mouse_reported = true;
    }

    /* Drain input before repainting so a keystroke is never delayed. */
    while ((key = keyboard_pop()) >= 0) {
        console_input(key);
        activity = true;
    }
    while ((key = serial_key_pop()) >= 0) {
        console_input(key);
        activity = true;
    }
    key = serial_poll_char();
    if (key >= 0) {
        console_input(key);
        activity = true;
    }

    if (activity) {
        fb_present();
    }
}
