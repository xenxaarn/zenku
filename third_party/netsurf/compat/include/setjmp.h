#ifndef ZENKU_COMPAT_SETJMP_H
#define ZENKU_COMPAT_SETJMP_H
typedef struct { long __regs[8]; } jmp_buf[1];
int setjmp(jmp_buf env);
void longjmp(jmp_buf env, int val) __attribute__((noreturn));
#endif
