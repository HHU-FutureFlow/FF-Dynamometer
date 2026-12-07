#include <stdint.h>

#define APP_ORIGIN 0x08001000UL
#define SCB_VTOR   (*(volatile uint32_t *)0xE000ED08UL)

typedef void (*pFunction)(void);

int main(void) {
  uint32_t app_sp = *(volatile uint32_t *)APP_ORIGIN;
  uint32_t app_pc = *(volatile uint32_t *)(APP_ORIGIN + 4U);

  if ((app_sp >= 0x20000000UL && app_sp <= 0x20005000UL) &&
      (app_pc >= APP_ORIGIN && app_pc < 0x08010000UL)) {
    SCB_VTOR = APP_ORIGIN;
    __asm volatile("msr msp, %0" : : "r"(app_sp) : "memory");
    pFunction jump = (pFunction)app_pc;
    jump();
  }

  while (1) {
  }
}
