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

#include "Wire.h"
#include <cstring>
#include <DALHAL/Drivers/I2C/DALHAL_I2C_Bus.h>

TwoWire Wire; // not attached, see TwoWire()

void TwoWire::setClock(uint32_t hz) {
    if (bus) bus->SetFreq(hz);
}

void TwoWire::beginTransmission(uint8_t address) {
    txAddress = address;
    txLength = 0;
    txOverflow = false;
    txPending = false;
}

size_t TwoWire::write(uint8_t data) {
    if (txLength >= I2C_BUFFER_LENGTH) { txOverflow = true; return 0; }
    txBuffer[txLength++] = data;
    return 1;
}

size_t TwoWire::write(const uint8_t* data, size_t len) {
    size_t n = 0;
    while (n < len && write(data[n])) n++;
    return n;
}

uint8_t TwoWire::endTransmission(bool sendStop) {
    if (bus == nullptr) return 4;
    if (txOverflow) return 1;
    if (!sendStop) { txPending = true; return 0; } // sent with the read (repeated start)
    return bus->Write(txAddress, txBuffer, txLength) ? 0 : 2;
}

uint8_t TwoWire::requestFrom(uint8_t address, uint8_t len, bool) {
    rxLength = rxIndex = 0;
    if (bus == nullptr || len == 0) return 0;
    if (len > I2C_BUFFER_LENGTH) len = I2C_BUFFER_LENGTH;
    if (txPending && txAddress == address) {
        txPending = false;
        if (!bus->WriteRead(address, txBuffer, txLength, rxBuffer, len)) return 0;
        rxLength = len;
    } else {
        txPending = false;
        rxLength = bus->Read(address, rxBuffer, len);
    }
    return (uint8_t)rxLength;
}

int TwoWire::available() { return (int)(rxLength - rxIndex); }

int TwoWire::read() { return rxIndex < rxLength ? rxBuffer[rxIndex++] : -1; }
