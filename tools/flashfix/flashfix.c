/* Runs from RAM: takes the flash chip out of a paused erase (0x7A resume), waits for BUSY to clear,
   resets the chip (0x66, 0x99), then reboots into the USB loader. Direct QMI, as console-core svc_pico.c. */
#include "pico/stdlib.h"
#include "pico/bootrom.h"
#include "hardware/structs/qmi.h"
static void xfer(const uint8_t *tx, uint8_t *rx, size_t n) {
    size_t tl = n, rl = n;
    hw_set_bits(&qmi_hw->direct_csr, QMI_DIRECT_CSR_ASSERT_CS0N_BITS);
    while (tl || rl) {
        uint32_t f = qmi_hw->direct_csr;
        if (!(f & QMI_DIRECT_CSR_TXFULL_BITS) && tl) { qmi_hw->direct_tx = *tx++; tl--; }
        if (!(f & QMI_DIRECT_CSR_RXEMPTY_BITS) && rl) { *rx++ = (uint8_t)qmi_hw->direct_rx; rl--; }
    }
    hw_clear_bits(&qmi_hw->direct_csr, QMI_DIRECT_CSR_ASSERT_CS0N_BITS);
}
static uint8_t reg(uint8_t c) { uint8_t tx[2] = {c, 0}, rx[2]; xfer(tx, rx, 2); return rx[1]; }
static void cmd(uint8_t c) { uint8_t rx; xfer(&c, &rx, 1); }
int main(void) {
    rom_connect_internal_flash_fn connect = (rom_connect_internal_flash_fn)rom_func_lookup(ROM_FUNC_CONNECT_INTERNAL_FLASH);
    rom_flash_exit_xip_fn exit_xip = (rom_flash_exit_xip_fn)rom_func_lookup(ROM_FUNC_FLASH_EXIT_XIP);
    connect(); exit_xip();
    hw_set_bits(&qmi_hw->direct_csr, QMI_DIRECT_CSR_EN_BITS);
    for (int i = 0; i < 8; i++) {
        if (reg(0x35) & 0x80) cmd(0x7A);
        for (int t = 0; t < 400000 && (reg(0x05) & 1); t++) busy_wait_us(10);
    }
    cmd(0x66); cmd(0x99); busy_wait_us(100);
    hw_clear_bits(&qmi_hw->direct_csr, QMI_DIRECT_CSR_EN_BITS);
    reset_usb_boot(0, 0);
}
