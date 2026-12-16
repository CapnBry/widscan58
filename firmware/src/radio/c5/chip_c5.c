/* ESP32-C5 fix-ups at boot (widscan58.h). GPL-3.0-or-later. */
#include "widscan58.h"
#include "hal/uart_ll.h"
#include "soc/pcr_reg.h"

void widscan58_chip_init(void) {
    /* C5 rev <= 1.0: startup gates UART0's clocks when it isn't the console,
     * and then a USB Serial/JTAG (RTS) reset leaves the ROM looping with USB
     * dead: no esptool auto-reset, and closing the port could wedge the board.
     * IDF only skips the gating when USB Serial/JTAG is the console
     * (IDFGH-17050, esp-idf#18089); ours is off, so undo it here. */
    uart_ll_enable_bus_clock(UART_NUM_0, true);
    uart_ll_sclk_enable(&UART0);
    /* Gate the CPU clock in WFI (the idle task's wait, e.g. the scanner's
     * rotation throttle). Its reset default keeps the clock running, and IDF
     * only clears it on older chips (rtc_init, cpu_waiti_clk_gate). Costs only
     * a JTAG debugger's memory access while the CPU waits. */
    REG_CLR_BIT(PCR_CPU_WAITI_CONF_REG, PCR_CPU_WAIT_MODE_FORCE_ON);
}
