#include <errno.h>
#include <input.h>
#include <pit.h>
#include <process.h>
#include <types.h>
#include <zenku_abi.h>

#define INPUT_QUEUE_SIZE 256

struct event_queue {
    struct zenku_input_event events[INPUT_QUEUE_SIZE];
    volatile uint16_t head;
    volatile uint16_t tail;
    volatile bool eof;
};

static struct event_queue g_key_queue;
static struct event_queue g_mouse_queue;

static uint64_t irq_save(void)
{
    uint64_t flags;

    __asm__ volatile("pushfq; pop %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void irq_restore(uint64_t flags)
{
    if (flags & (1ull << 9)) {
        __asm__ volatile("sti" : : : "memory");
    }
}

static unsigned input_time_ms(void)
{
    uint32_t hz = pit_frequency();

    if (hz == 0) {
        return 0;
    }
    return (unsigned)(pit_ticks() * 1000 / hz);
}

static void queue_push(struct event_queue *q, uint16_t type, uint16_t code,
                       int value)
{
    uint16_t next = (uint16_t)((q->head + 1) % INPUT_QUEUE_SIZE);
    struct zenku_input_event *ev;

    if (next == q->tail) {
        return; /* drop when full */
    }
    ev = &q->events[q->head];
    ev->type = type;
    ev->code = code;
    ev->value = value;
    ev->time_ms = input_time_ms();
    q->head = next;
}

static bool queue_pending(const struct event_queue *q)
{
    return q->head != q->tail;
}

static int queue_pop(struct event_queue *q, struct zenku_input_event *out)
{
    uint64_t flags;
    int rc;

    if (!out) {
        return -EINVAL;
    }
    flags = irq_save();
    if (q->head == q->tail) {
        rc = -EAGAIN;
    } else {
        *out = q->events[q->tail];
        q->tail = (uint16_t)((q->tail + 1) % INPUT_QUEUE_SIZE);
        rc = 0;
    }
    irq_restore(flags);
    return rc;
}

void input_push_key(uint8_t scancode)
{
    queue_push(&g_key_queue, ZENKU_EV_KEY, scancode,
               (scancode & 0x80) ? 0 : 1);
    process_wake_io();
}

void input_push_mouse_rel(int dx, int dy)
{
    if (dx) {
        queue_push(&g_mouse_queue, ZENKU_EV_REL, ZENKU_REL_X, dx);
    }
    if (dy) {
        queue_push(&g_mouse_queue, ZENKU_EV_REL, ZENKU_REL_Y, dy);
    }
    process_wake_io();
}

void input_push_mouse_button(int button, bool down)
{
    queue_push(&g_mouse_queue, ZENKU_EV_BTN, (uint16_t)button, down ? 1 : 0);
    process_wake_io();
}

int input_read_key(struct zenku_input_event *out)
{
    return queue_pop(&g_key_queue, out);
}

int input_read_mouse(struct zenku_input_event *out)
{
    return queue_pop(&g_mouse_queue, out);
}

bool input_key_pending(void)
{
    return queue_pending(&g_key_queue);
}

bool input_mouse_pending(void)
{
    return queue_pending(&g_mouse_queue);
}

short input_poll(bool mouse, short events)
{
    short revents = 0;

    if (!(events & ZENKU_POLLIN)) {
        return 0;
    }
    if (mouse) {
        if (queue_pending(&g_mouse_queue)) {
            revents |= ZENKU_POLLIN;
        }
    } else if (queue_pending(&g_key_queue)) {
        revents |= ZENKU_POLLIN;
    }
    return revents;
}
