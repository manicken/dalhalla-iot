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

#pragma once

#include <Arduino.h>
#include <System/Platform/Platform.h> // DALHAL_PLATFORM_*
#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include <time.h>
#include <functional>

enum class Loglevel : uint8_t {
    Info = 0,
    Warn = 1,
    Error = 2
};

struct LogEntry {
      time_t timestamp;
      Loglevel level;
      union {
          uint32_t errorCode;
          const __FlashStringHelper* message;
      };
      char* text;
      const __FlashStringHelper* source;
      bool isCode;
      bool isNew = false;
      /** used when the same exact error happens repetitively */
      uint32_t repeatCount = 0;
      LogEntry();
      void Clear();
      void Set(time_t time, Loglevel level, uint32_t errorCode);
      void Set(time_t time, Loglevel level, const __FlashStringHelper* message);
      void Set(time_t time, Loglevel level, uint32_t errorCode, const char* text);
      void Set(time_t time, Loglevel level, const __FlashStringHelper* message, const char* text);
      void Set(time_t time, Loglevel level, uint32_t errorCode, const DALHAL::ZeroCopyString& zcStr);
      void Set(time_t time, Loglevel level, const __FlashStringHelper* message, const DALHAL::ZeroCopyString& zcStr);

      bool isEqual(Loglevel lvl, uint32_t err, const __FlashStringHelper* msg, const char* txt, bool codeFlag) const;
      bool isEqual(Loglevel lvl, uint32_t err, const __FlashStringHelper* msg, const DALHAL::ZeroCopyString& zcStr, bool codeFlag) const;

      ~LogEntry();

      // Delete copy constructor and copy assignment
      LogEntry(const LogEntry&) = delete;
      LogEntry& operator=(const LogEntry&) = delete;

      void MessageWriteTo(DALHAL::StringBuilderStreamer& sbs) const;
      void PrintTo(DALHAL::StringBuilderStreamer& sbs) const;
      void PrintTo(Stream &out = Serial) const;

  };

class Logger {
  using LogEntrySendCallback = std::function<void(const std::string& response)>;
    
  public:
    Logger();
    void EmitLastEntry();
    void Error(uint32_t code);
    void Error(const __FlashStringHelper* msg);
    void Error(uint32_t code, const char* text);
    void Error(const __FlashStringHelper* msg, const char* text);
    void Error(const __FlashStringHelper* msg, const DALHAL::ZeroCopyString& zcStr);
    void Info(uint32_t code);
    void Info(const __FlashStringHelper* msg);
    void Info(uint32_t code, const char* text);
    void Info(const __FlashStringHelper* msg, const char* text);
    void Info(const __FlashStringHelper* msg, const DALHAL::ZeroCopyString& zcStr);
    void Warn(uint32_t code);
    void Warn(const __FlashStringHelper* msg);
    void Warn(uint32_t code, const char* text);
    void Warn(const __FlashStringHelper* msg, const char* text);
    void Warn(const __FlashStringHelper* msg, const DALHAL::ZeroCopyString& zcStr);
    void printAllLogs(DALHAL::StringBuilderStreamer& sbs, bool onlyPrintNew = false);
    void printAllLogs(Stream &out = Serial, bool onlyPrintNew = false);
    void ClearLog();
        
    const LogEntry& getLastEntry() const;
    bool UpdateLastEntryIfEqual(Loglevel lvl, uint32_t err, const __FlashStringHelper* msg, const char* txt, bool codeFlag);
    bool UpdateLastEntryIfEqual(Loglevel lvl, uint32_t err, const __FlashStringHelper* msg, const DALHAL::ZeroCopyString& zcStr, bool codeFlag);
    void setLastEntrySource(const __FlashStringHelper* src);

    /** called with every new (or repeated) entry after it is printed, nullptr = none; used by the boot display
        (DALHAL_BootDisplay.h) to show the warnings and errors of the boot */
    void (*onEntry)(const LogEntry& entry) = nullptr;

  private:
#if defined(ESP32) 
    static constexpr size_t LOG_BUFFER_SIZE = 128;
#elif defined(ESP8266)
  static constexpr size_t LOG_BUFFER_SIZE = 8;
#elif (defined(_WIN32) || defined(__linux__) || defined(__APPLE__))
  static constexpr size_t LOG_BUFFER_SIZE = 2048; // could surely be much bigger but think this is enought
#elif defined(DALHAL_PLATFORM_TEENSY4)
  static constexpr size_t LOG_BUFFER_SIZE = 256;  // 1 MB RAM
#else
  static constexpr size_t LOG_BUFFER_SIZE = 32;   // a new platform: small until it is given its own size
#endif
    LogEntry buffer[LOG_BUFFER_SIZE];
    size_t head = 0;
    bool wrapped = false;
    void addAndAdvance(LogEntry&& entry);
    void advance();
};
/*
class PrintStreamAdapter : public Stream {
public:
  PrintStreamAdapter(Print &p) : _print(p) {}

  size_t write(uint8_t b) override { return _print.write(b); }
  size_t write(const uint8_t *buffer, size_t size) override { return _print.write(buffer, size); }

  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }

private:
  Print &_print;
};
*/

// Declare a global instance
extern Logger GlobalLogger;

#define SET_ERR_LOC(loc) GlobalLogger.setLastEntrySource(loc)