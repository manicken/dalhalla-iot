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

// I2C_Slave without a hardware slave:
//   pc_sim   no bus, the master side is simulated: SimMasterWrite queues a write as the interrupt would,
//            SimMasterRead takes bytes from the prepared answer (SetTx) and counts the read
//   Arduino  not supported (only ESP8266 is built on Arduino now), Open gives nullptr
#include "DALHAL_I2C_Slave.h"
#if defined(DALHAL_BACKEND_PC) || defined(DALHAL_BACKEND_ARDUINO)

#include <cstring>
#include <DALHAL/Support/DALHAL_Logger.h>
#include "DALHAL_I2C_Bus.h"

namespace Drivers {

#if defined(DALHAL_BACKEND_PC)

    I2C_Slave* I2C_Slave::Open(int port, uint8_t sdaPin, uint8_t sclPin, uint8_t addr7) {
        (void)addr7;
        if (!I2C_Bus::ClaimPort(port)) return nullptr; // logged
        return new I2C_Slave(port, sdaPin, sclPin);
    }

    I2C_Slave::~I2C_Slave() { I2C_Bus::ReleasePort(port); }

    bool I2C_Slave::SetTx(const uint8_t* data, size_t len) {
        if (len == 0 || len > MAX_TX) return false;
        memcpy(simTx, data, len);
        simTxLen = len;
        simTxPos = 0;
        return true;
    }

    void I2C_Slave::SimMasterWrite(const uint8_t* data, size_t len) { PushRx(data, len); }

    size_t I2C_Slave::SimMasterRead(uint8_t* buf, size_t len) {
        for (size_t i = 0; i < len; i++) buf[i] = (simTxPos < simTxLen) ? simTx[simTxPos++] : 0xFF;
        CountRead();
        return len;
    }

#else

    I2C_Slave* I2C_Slave::Open(int port, uint8_t sdaPin, uint8_t sclPin, uint8_t addr7) {
        (void)port; (void)sdaPin; (void)sclPin; (void)addr7;
        GlobalLogger.Error(F("I2C slave is not supported on this platform"));
        return nullptr;
    }

    I2C_Slave::~I2C_Slave() {}

    bool I2C_Slave::SetTx(const uint8_t* data, size_t len) { (void)data; (void)len; return false; }

#endif

}

#endif
