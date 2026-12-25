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

#include "Ticker.h"

static Ticker* armedList = nullptr;

void Ticker::start(uint32_t ms, bool rep, cb_arg_t callback, uintptr_t arg, bool noArg) {
    detach();
    cb = callback; cbArg = arg; cbNoArg = noArg;
    repeat = rep; periodMs = ms; startMs = millis();
    armed = true;
    next = armedList;
    armedList = this;
}

void Ticker::detach() {
    if (!armed) return;
    armed = false;
    for (Ticker** p = &armedList; *p != nullptr; p = &(*p)->next) {
        if (*p == this) { *p = next; break; }
    }
    next = nullptr;
}

void Ticker::PollAll() {
    const uint32_t now = millis();
    Ticker* t = armedList;
    while (t != nullptr) {
        Ticker* n = t->next;   // the callback may detach or start this ticker (or delete its owner)
        if ((uint32_t)(now - t->startMs) >= t->periodMs) {
            const cb_arg_t f = t->cb;
            const uintptr_t a = t->cbArg;
            const bool noArg = t->cbNoArg;
            if (t->repeat) t->startMs += t->periodMs;
            else t->detach();
            if (noArg) reinterpret_cast<void (*)()>(f)();
            else f(a);
        }
        t = n;
    }
}
