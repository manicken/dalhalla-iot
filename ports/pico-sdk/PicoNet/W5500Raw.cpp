/*
  Dalhalla IoT — JSON-configured HAL/DAL + Script Engine
  HAL = Hardware Abstraction Layer
  DAL = Device Abstraction Layer

  Provides IoT firmware building blocks for home automation and smart sensors.

  Copyright (C) 2026 Jannik Svensson

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program. If not, see <https://www.gnu.org/licenses/>.
*/

#include "W5500Raw.h"

#include <pico/stdlib.h>
#include <hardware/spi.h>
#include <hardware/gpio.h>

namespace W5500Raw {

    // block select bits of the control byte (BSB << 3), socket 0
    static constexpr uint8_t BSB_COMMON = 0x00;
    static constexpr uint8_t BSB_S0_REG = 0x01;
    static constexpr uint8_t BSB_S0_TX  = 0x02;
    static constexpr uint8_t BSB_S0_RX  = 0x03;
    static constexpr uint8_t RWB_WRITE  = 0x04;

    // common registers
    static constexpr uint16_t MR = 0x0000, SHAR = 0x0009, PHYCFGR = 0x002E, VERSIONR = 0x0039;
    // socket registers
    static constexpr uint16_t Sn_MR = 0x0000, Sn_CR = 0x0001, Sn_IR = 0x0002, Sn_SR = 0x0003;
    static constexpr uint16_t Sn_RXBUF_SIZE = 0x001E, Sn_TXBUF_SIZE = 0x001F;
    static constexpr uint16_t Sn_TX_FSR = 0x0020, Sn_TX_WR = 0x0024, Sn_RX_RSR = 0x0026, Sn_RX_RD = 0x0028;
    static constexpr uint8_t CR_OPEN = 0x01, CR_CLOSE = 0x10, CR_SEND = 0x20, CR_RECV = 0x40;
    static constexpr uint8_t MR_MACRAW = 0x04, MR_MFEN = 0x80;
    static constexpr uint8_t SR_MACRAW = 0x42;

    static spi_inst_t* bus = nullptr;
    static int csPin = -1;
    static uint32_t busHz = 0;
    static bool started = false;
    static uint16_t txPtr = 0;   // write pointer of a frame being sent in pieces

    static inline void Select() {
        spi_set_baudrate(bus, busHz); // the bus may be shared (SD card) with another speed
        spi_set_format(bus, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
        gpio_put((uint)csPin, 0);
    }
    static inline void Deselect() { gpio_put((uint)csPin, 1); }

    static void Header(uint16_t addr, uint8_t bsb, bool write) {
        const uint8_t h[3] = { (uint8_t)(addr >> 8), (uint8_t)addr, (uint8_t)((bsb << 3) | (write ? RWB_WRITE : 0)) };
        spi_write_blocking(bus, h, 3);
    }

    static void Read(uint16_t addr, uint8_t bsb, uint8_t* buf, size_t len) {
        Select();
        Header(addr, bsb, false);
        spi_read_blocking(bus, 0, buf, len);
        Deselect();
    }

    static void Write(uint16_t addr, uint8_t bsb, const uint8_t* buf, size_t len) {
        Select();
        Header(addr, bsb, true);
        spi_write_blocking(bus, buf, len);
        Deselect();
    }

    static uint8_t Read8(uint16_t addr, uint8_t bsb) { uint8_t v; Read(addr, bsb, &v, 1); return v; }
    static void Write8(uint16_t addr, uint8_t bsb, uint8_t v) { Write(addr, bsb, &v, 1); }
    static uint16_t Read16(uint16_t addr, uint8_t bsb) { uint8_t b[2]; Read(addr, bsb, b, 2); return (uint16_t)((b[0] << 8) | b[1]); }
    static void Write16(uint16_t addr, uint8_t bsb, uint16_t v) { const uint8_t b[2] = { (uint8_t)(v >> 8), (uint8_t)v }; Write(addr, bsb, b, 2); }

    /** the RX/TX size registers change while the chip works: read until two reads agree (the datasheet way) */
    static uint16_t Read16Stable(uint16_t addr) {
        uint16_t a = Read16(addr, BSB_S0_REG), b;
        for (int i = 0; i < 8; i++) {
            b = Read16(addr, BSB_S0_REG);
            if (a == b) return a;
            a = b;
        }
        return a;
    }

    static bool Command(uint8_t cmd) {
        Write8(Sn_CR, BSB_S0_REG, cmd);
        for (int i = 0; i < 1000; i++) { // the chip clears it when it took the command (a few us)
            if (Read8(Sn_CR, BSB_S0_REG) == 0) return true;
        }
        return false;
    }

    bool Begin(spi_inst_t* spi, int cs, int rst, uint32_t hz, const uint8_t mac[6]) {
        started = false;
        bus = spi; csPin = cs; busHz = hz;
        if (bus == nullptr || cs < 0) return false;
        gpio_init((uint)cs);
        gpio_set_dir((uint)cs, GPIO_OUT);
        gpio_put((uint)cs, 1);
        if (rst >= 0) {
            gpio_init((uint)rst);
            gpio_set_dir((uint)rst, GPIO_OUT);
            gpio_put((uint)rst, 0);
            sleep_us(600);              // at least 500 us
            gpio_put((uint)rst, 1);
            sleep_ms(2);                // the PLL locks in < 1 ms
        }
        Write8(MR, BSB_COMMON, 0x80);   // soft reset (also after the pin: a clean state either way)
        for (int i = 0; i < 100 && (Read8(MR, BSB_COMMON) & 0x80); i++) sleep_ms(1);
        if (Read8(VERSIONR, BSB_COMMON) != 0x04) return false; // no W5500 (or the wiring)

        Write(SHAR, BSB_COMMON, mac, 6);
        // all buffer memory to socket 0: the others to 0 first (the sum may not exceed 16 KB)
        for (uint8_t s = 1; s < 8; s++) {
            const uint8_t bsb = (uint8_t)(s * 4 + 1);
            Write8(Sn_RXBUF_SIZE, bsb, 0);
            Write8(Sn_TXBUF_SIZE, bsb, 0);
        }
        Write8(Sn_RXBUF_SIZE, BSB_S0_REG, 16);
        Write8(Sn_TXBUF_SIZE, BSB_S0_REG, 16);
        Write8(Sn_MR, BSB_S0_REG, MR_MACRAW | MR_MFEN);
        Write8(Sn_IR, BSB_S0_REG, 0xFF);
        if (!Command(CR_OPEN) || Read8(Sn_SR, BSB_S0_REG) != SR_MACRAW) return false;
        started = true;
        return true;
    }

    bool Started() { return started; }

    bool LinkUp() {
        return started && (Read8(PHYCFGR, BSB_COMMON) & 0x01) != 0;
    }

    uint16_t NextFrameLength() {
        if (!started) return 0;
        if (Read16Stable(Sn_RX_RSR) < 2) return 0;
        uint8_t h[2];
        Read(Read16(Sn_RX_RD, BSB_S0_REG), BSB_S0_RX, h, 2);
        const uint16_t total = (uint16_t)((h[0] << 8) | h[1]); // includes these 2 bytes
        if (total < 2 + 14 || total > 2 + 1536) { // broken: reopen the socket, the buffer is lost
            Command(CR_CLOSE);
            Command(CR_OPEN);
            return 0;
        }
        return (uint16_t)(total - 2);
    }

    bool ReadFrame(uint8_t* buf, uint16_t max) {
        const uint16_t rd = Read16(Sn_RX_RD, BSB_S0_REG);
        uint8_t h[2];
        Read(rd, BSB_S0_RX, h, 2);
        const uint16_t len = (uint16_t)(((h[0] << 8) | h[1]) - 2);
        Read((uint16_t)(rd + 2), BSB_S0_RX, buf, len < max ? len : max); // the address wraps in the 16 KB buffer
        Write16(Sn_RX_RD, BSB_S0_REG, (uint16_t)(rd + 2 + len));
        Command(CR_RECV);
        return true;
    }

    bool SendBegin(uint16_t len) {
        if (!started || len == 0 || len > 1514) return false;
        const uint32_t t0 = time_us_32();
        while (Read16Stable(Sn_TX_FSR) < len) { // the chip is still sending earlier frames
            if (time_us_32() - t0 > 20000) return false;
        }
        txPtr = Read16(Sn_TX_WR, BSB_S0_REG);
        return true;
    }

    void SendPiece(const uint8_t* data, uint16_t len) {
        Write(txPtr, BSB_S0_TX, data, len);
        txPtr = (uint16_t)(txPtr + len);
    }

    bool SendEnd() {
        Write16(Sn_TX_WR, BSB_S0_REG, txPtr);
        return Command(CR_SEND);
    }

    bool SendFrame(const uint8_t* data, uint16_t len) {
        if (!SendBegin(len)) return false;
        SendPiece(data, len);
        return SendEnd();
    }

}
