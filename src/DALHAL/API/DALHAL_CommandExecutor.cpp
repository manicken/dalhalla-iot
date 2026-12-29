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

#include "DALHAL_CommandExecutor.h"
#include <cstdio>  // snprintf (request ids)
#include <cstdlib> // malloc
#include <cstring> // memcpy

#include <DALHAL/Support/DALHAL_MACROS.h>

#include <DALHAL/Support/DALHAL_Logger.h>

#include <BUILD_INFO.h>
#include <DALHAL/Support/base64.h>

#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Config_Strings.h>

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/Manager/DALHAL_DeviceManager.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>

#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>

#include <DALHAL/Devices/_Registry/DALHAL_DevicesRegistry.h>
#include <DALHAL/Devices/System/DALHAL_SystemConfig.h> // DALHAL_SYSTEM_CONFIG
#include <DALHAL/Devices/System/_Registry/DALHAL_SystemRegistry.h> // SystemRegistry (/sys/cfg.json)
#include <System/RecoveryUpdater.h> // system/update (DALHAL_RECOVERY_UPDATER)
#include <DALHAL/Drivers/SD/DALHAL_SD_Card.h> // system/sd (DALHAL_SD_CARD)
#if !defined(DALHAL_MINIMAL)
#include <DALHAL/ScriptEngine/DALHAL_SCRIPT_ENGINE.h>
#endif
#include <System/Platform/Platform.h> // DALHAL_BACKEND_*, DALHAL_HAS_*
#include <System/Info.h> // system/info

#include <DALHAL/Drivers/HearbeatLed.h>

//#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Schema_ToJsonString.h>
#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Schema_ToJsonString.h>

#include <DALHAL/API/DALHAL_BlockStreamer.h>
#include <DALHAL/API/DALHAL_FsCommands.h> // fs/...
#include <DALHAL/API/DALHAL_SerialAPI.h>    // system/serial/framed
#include <DALHAL/API/DALHAL_SerialFramed.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#if defined(DALHAL_HAS_WIFI) && defined(ESP8266)
#include <ESP8266WiFi.h>
#elif defined(DALHAL_HAS_WIFI) && defined(ESP32)
#include <WiFi.h>
#endif

#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
#include <iostream>
#endif

#include "WebSocket/FrontendFiles/DALHAL_FileList.h"

namespace DALHAL {

#if defined(ESP32)
    portMUX_TYPE CommandExecutor::g_pendingMux = portMUX_INITIALIZER_UNLOCKED;
#elif defined(ESP8266)

#elif defined(_WIN32) || defined(__linux__) || defined(__MAC__)
    std::mutex CommandExecutor::g_pendingMutex;
#else

#endif
    std::queue<PendingRequest> CommandExecutor::g_pending;

    // ---------------------------------------------------------------- request ids (docs/API.md)
    // Every queued WebSocket command gets an id 1..255, so answers that come later (AsyncReply) can never mix with
    // others: text frames get "id":n, binary frames the prefix byte n. The ids go round (nextId), so an id that was
    // just freed is the last to be used again (a late answer cannot land at a new command).

    static uint8_t s_idUsed[256];          // 1 = in use; [0] is never used
    static uint8_t s_nextId = 1;
    static uint8_t s_curId = 0;            // the command that runs now (ProcessPending)
    static bool s_curDetached = false;
    static const CommandCallback* s_curCb = nullptr;

    static uint8_t AllocId() {
        for (uint32_t k = 0; k < 255; k++) {
            const uint8_t id = s_nextId;
            s_nextId = (s_nextId == 255) ? 1 : (uint8_t)(s_nextId + 1);
            if (s_idUsed[id] == 0) { s_idUsed[id] = 1; return id; }
        }
        return 0;
    }

    /** a callback that marks every frame with the request id */
    CommandCallback CommandExecutor::WithRequestId(const CommandCallback& raw, uint8_t id) {
        return [raw, id](const ZeroCopyString& zc, CmdCbType type) -> bool {
            const size_t len = zc.Length();
            if (type == CmdCbType::Data) {
                char* p = const_cast<char*>(zc.start) - 1; // the spare byte in front (CmdCbType::Data)
                *p = (char)id;
                return raw(ZeroCopyString(p, len + 1), type);
            }
            if (len < 2 || zc.start[0] != '{') return raw(zc, type); // plain text: no place for an id
            // {"id":n, + the rest of the object
            char head[16];
            const int h = snprintf(head, sizeof(head), "{\"id\":%u%s", (unsigned)id, zc.start[1] == '}' ? "" : ",");
            const size_t total = (size_t)h + len - 1;
            char small[DALHAL_API_STREAMWRITER_HEADER_FOOTER_BUFFER_SIZE + 16];
            char* out = total <= sizeof(small) ? small : (char*)malloc(total);
            if (out == nullptr) return false;
            memcpy(out, head, (size_t)h);
            memcpy(out + h, zc.start + 1, len - 1);
            const bool ok = raw(ZeroCopyString(out, total), type);
            if (out != small) free(out);
            return ok;
        };
    }

    static void SendMarker(const CommandCallback& cb, const char* json) {
        ZeroCopyString zc(json);
        cb(zc, CmdCbType::Control);
    }

    void CommandExecutor::ProcessPending() {
        while (true) {
            CommandExecutor_LOCK_QUEUE();
            if (g_pending.empty()) {
                CommandExecutor_UNLOCK_QUEUE();
                break;
            }
            PendingRequest pr = std::move(g_pending.front());
            g_pending.pop();
            CommandExecutor_UNLOCK_QUEUE();

            const uint8_t id = AllocId();
            if (id == 0) { // all 255 busy: refused; the client still takes it as the answer of this command
                SendMarker(pr.cb, "{\"type\":\"cmd\",\"id\":0,\"error\":\"busy\"}");
                continue;
            }
            CommandCallback cb = WithRequestId(pr.cb, id);
            SendMarker(cb, "{\"type\":\"cmd\"}");
            s_curId = id; s_curCb = &cb; s_curDetached = false;
            if (pr.binary) { // the same id/cmd/done as a command: the client waits for its answer the same way
                FsCommands::OnBinary(reinterpret_cast<const uint8_t*>(pr.command.data()), pr.command.size(), cb);
            } else {
                ZeroCopyString zcCmd(pr.command.c_str());
                execute(zcCmd, cb);
            }
            const bool detached = s_curDetached;
            s_curId = 0; s_curCb = nullptr; s_curDetached = false;
            if (!detached) {
                SendMarker(cb, "{\"type\":\"done\"}");
                s_idUsed[id] = 0;
            }
        }
    }

    bool CommandExecutor::Detach(AsyncReply& out) {
        if (s_curCb == nullptr || s_curDetached) return false;
        out.cb = *s_curCb;
        out.id = s_curId;
        s_curDetached = true;
        return true;
    }

    void CommandExecutor::Release(AsyncReply& reply) {
        if (reply.id == 0) return;
        SendMarker(reply.cb, "{\"type\":\"done\"}"); // false when the client is gone: nothing to do
        s_idUsed[reply.id] = 0;
        reply.id = 0;
        reply.cb = nullptr;
    }

    // Command frame parsing is intentionally layered to preserve routing integrity.
    //
    // Format:
    //   <type>/<uid>#<cmd>/<params>
    //
    // Parsing rules:
    // 1. First '/' splits transport layer (type) from the rest.
    // 2. Second '/' splits device routing layer (uid + possible cmd/params).
    // 3. '#' is ONLY valid inside the routing segment and separates UID from function name.
    // 4. Everything after '#' is treated as opaque function parameters.
    //
    // Important design rule:
    // - '/' defines protocol boundaries (scoped split order)
    // - '#' defines execution boundary (function dispatch)
    // - parameters are never parsed at routing level to avoid delimiter collisions
    //
    // This ordering ensures payload content cannot corrupt UID or command resolution.
    CommandExecutor::ReadWriteCmdParameters::ReadWriteCmdParameters(ZeroCopyString& zcStr) {
        zcStr.Trim();
        if (zcStr.StartsWith('?')) {
            isHelpRequest = true;
            zcStr.start++;
        } else {
            isHelpRequest = false;
        }
        zcUid = zcStr.SplitOffHead('/');
        zcUid.Trim();
        const char* cmdSeparator = zcUid.FindCharReverse('#');
        if (cmdSeparator != nullptr) {
            zcCmd = zcUid.SplitOffTail(cmdSeparator);
            zcCmd.Trim();
            cmdIsPresent = true;
        } else {
            cmdIsPresent = false;
        }
        // the bracket is on the function when there is one ("dev#fn[3]"), else on the device ("arr[3]")
        ZeroCopyString& zcBracketOwner = cmdIsPresent ? zcCmd : zcUid;
        const char* startBracket = zcBracketOwner.FindChar('[');
        const char* endBracket = zcBracketOwner.FindChar(']');
        if (startBracket != nullptr) { // do not really care if end bracket is found or not actually we only need the first to make the split
            zcBracketParameter = zcBracketOwner.SplitOffTail(startBracket);
            if (endBracket != nullptr) {
                zcBracketParameter.end = endBracket;
            }
            zcBracketParameter.Trim();
            zcBracketOwner.Trim();
            isBracketOp = true;
        } else {
            isBracketOp = false;
        }
        zcParameters = zcStr; // the value is the rest
        zcParameters.Trim();
    }

    CommandExecutor::ExecCmdParameters::ExecCmdParameters(ZeroCopyString& zcStr) {
        zcStr.Trim();
        if (zcStr.StartsWith('?')) {
            isHelpRequest = true;
            zcStr.start++;
        }
        zcUid = zcStr.SplitOffHead('/');
        zcUid.Trim();
        const char* cmdSeparator = zcUid.FindCharReverse('#');
        if (cmdSeparator != nullptr) {
            zcCmd = zcUid.SplitOffTail(cmdSeparator);
            zcCmd.Trim();
            cmdIsPresent = true;
        } else {
            cmdIsPresent = false;
        }
        // here are not any parameters
    }

#define DALHAL_CMD_CHILDREN(n) n, DALHAL_ARRAY_COUNT(n)
#define DALHAL_CMD_EXEC_ENTRY(name, exec, help) { CE_MATCH_EMIT_STR(name), exec, CE_EMIT_STR(help) }
#define DALHAL_CMD_GROUP_ENTRY(name, childs, help) { CE_MATCH_EMIT_STR(name), DALHAL_CMD_CHILDREN(childs), CE_EMIT_STR(help) }
#define DALHAL_CMD_EXEC_AND_GROUP_ENTRY(name, exec, childs, help) { CE_MATCH_EMIT_STR(name), exec, DALHAL_CMD_CHILDREN(childs), CE_EMIT_STR(help) }

#define DALHAL_CMD_EXEC_ENTRY_WFLAG(name, exec, flags, help) { CE_MATCH_EMIT_STR(name), exec, flags, CE_EMIT_STR(help) }
#define DALHAL_CMD_GROUP_ENTRY_WFLAG(name, childs, flags, help) { CE_MATCH_EMIT_STR(name), DALHAL_CMD_CHILDREN(childs), flags, CE_EMIT_STR(help) }
#define DALHAL_CMD_EXEC_AND_GROUP_ENTRY_WFLAG(name, exec, childs, flags, help) { CE_MATCH_EMIT_STR(name), exec, DALHAL_CMD_CHILDREN(childs), flags, CE_EMIT_STR(help) }

    bool ConnectToNewWiFi(const char* ssid, const char* pass);
    bool reloadJSON(ZeroCopyString& zcStr, CommandCallback cb);


    HALOperationResult Exec_Help_Cmd_All(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Help_Cmd_Type(ZeroCopyString& zcStr, CommandCallback cb);
    

    HALOperationResult Exec_System_Info(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_System_Runtime(ZeroCopyString& zcStr, CommandCallback cb);
#if defined(DALHAL_SD_CARD)
    HALOperationResult Exec_System_Sd_Info(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_System_Sd_Mount(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_System_Sd_Unmount(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_System_Sd_Format(ZeroCopyString& zcStr, CommandCallback cb);
#endif
    HALOperationResult Exec_System_Heap(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_System_Reset_Restart(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_System_HeartbeatLed(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_System_Build_Ver_Print(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_System_Serial_Framed(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_WiFi_Scan(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_WiFi_Set_b64(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_WiFi_Set_Json(ZeroCopyString& zcStr, CommandCallback cb);

    HALOperationResult Exec_Hal_Exec(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_Read_String(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_Read_Value(ZeroCopyString& zcStr, CommandCallback cb); // to make explicit type functions obsolete

    HALOperationResult Exec_Hal_Write_String(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_Write_Value(ZeroCopyString& zcStr, CommandCallback cb);  // to make explicit type functions obsolete

    HALOperationResult Exec_Hal_Config_Reload(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_Config_Unload(ZeroCopyString& zcStr, CommandCallback cb);

#if !defined(DALHAL_MINIMAL)
    HALOperationResult Exec_Hal_Scripts_Reload(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_Scripts_Validate(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_Scripts_Check(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_Scripts_Unload(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_Scripts_Stop(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_Scripts_Start(ZeroCopyString& zcStr, CommandCallback cb);
#endif

    HALOperationResult Exec_Hal_GetAvailableGPIOs(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_PrintDevices(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_PrintLog(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_ClearLog(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_PrintRegistry_Types(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_PrintRegistry_Functions(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_PrintRegistry_Events(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_Hal_PrintJsonSchemas(ZeroCopyString& zcStr, CommandCallback cb);
#if defined(DALHAL_SYSTEM_CONFIG)
    HALOperationResult Exec_Hal_PrintSysJsonSchemas(ZeroCopyString& zcStr, CommandCallback cb);
    HALOperationResult Exec_System_SysCfg(ZeroCopyString& zcStr, CommandCallback cb);
#endif
#if defined(DALHAL_RECOVERY_UPDATER)
    HALOperationResult Exec_System_Update(ZeroCopyString& zcStr, CommandCallback cb);
#endif

    HALOperationResult Exec_Api_PrintVirtualFiles(ZeroCopyString& zcStr, CommandCallback cb);

    static constexpr CommandNode HalWriteItems[] = {
        DALHAL_CMD_EXEC_ENTRY("string", Exec_Hal_Write_String, "hal write string"),
        DALHAL_CMD_EXEC_ENTRY("str", Exec_Hal_Write_String, "hal write string - short alias for string"),
        DALHAL_CMD_EXEC_ENTRY("value", Exec_Hal_Write_Value, "hal write numeric value"),
        DALHAL_CMD_EXEC_ENTRY("val", Exec_Hal_Write_Value, "hal write numeric value - short alias for value"),
    };

    static constexpr CommandNode HalReadItems[] = {
        DALHAL_CMD_EXEC_ENTRY("string", Exec_Hal_Read_String, "hal read string"),
        DALHAL_CMD_EXEC_ENTRY("str", Exec_Hal_Read_String, "hal read string - short alias for string"),
        DALHAL_CMD_EXEC_ENTRY("value", Exec_Hal_Read_Value, "hal read numeric value"),
        DALHAL_CMD_EXEC_ENTRY("val", Exec_Hal_Read_Value, "hal read numeric value - short alias for value"),
    };

#if !defined(DALHAL_MINIMAL)
    static constexpr CommandNode HalScriptItems[] = {
        DALHAL_CMD_EXEC_ENTRY_WFLAG("reload", Exec_Hal_Scripts_Reload, CommandNode::Flags::AUTOGEN_BUTTON, "scripts reload"),
        DALHAL_CMD_EXEC_ENTRY("validate", Exec_Hal_Scripts_Validate, "validate one script file of the scripts folder without loading it: hal/scripts/validate/<file>, the errors are in the log"),
        DALHAL_CMD_EXEC_ENTRY("check", Exec_Hal_Scripts_Check, "validate a script text without a file: hal/scripts/check/<name>/<script text>, the errors (with line/col of the text) are in the log"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("unload", Exec_Hal_Scripts_Unload, CommandNode::Flags::AUTOGEN_BUTTON, "hal script unload, can be used to provide a clean slate before loading new script"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("stop", Exec_Hal_Scripts_Stop, CommandNode::Flags::AUTOGEN_BUTTON, "scripts stop/pause execution"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("start", Exec_Hal_Scripts_Start, CommandNode::Flags::AUTOGEN_BUTTON, "scripts start/resume execution"),
    };
#endif

    static constexpr CommandNode HalConfigItems[] = {
        DALHAL_CMD_EXEC_ENTRY_WFLAG("reload", Exec_Hal_Config_Reload, CommandNode::Flags::AUTOGEN_BUTTON, "hal config first validate cfg from file and if success, 1. unloads the current cfg. 2. load new cfg. 3. reload/validate script."),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("unload", Exec_Hal_Config_Unload, CommandNode::Flags::AUTOGEN_BUTTON, "hal config/script unload, this makes the current cfg clean, can be used to make sure that the memory is clean before loading new config"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("list", Exec_Hal_PrintDevices, CommandNode::Flags::AUTOGEN_BUTTON, "list all current loaded devices"),
    };

    static constexpr CommandNode HalMetaRegistryItems[] = {
        DALHAL_CMD_EXEC_ENTRY_WFLAG("types", Exec_Hal_PrintRegistry_Types, CommandNode::Flags::AUTOGEN_BUTTON, "print device type registry basedata"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("functions", Exec_Hal_PrintRegistry_Functions, CommandNode::Flags::AUTOGEN_BUTTON, "print device type registry with functions"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("events", Exec_Hal_PrintRegistry_Events, CommandNode::Flags::AUTOGEN_BUTTON, "print device type registry with events"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("cfgschema", Exec_Hal_PrintJsonSchemas, CommandNode::Flags::AUTOGEN_BUTTON, "print config json schema"),
#if defined(DALHAL_SYSTEM_CONFIG)
        DALHAL_CMD_EXEC_ENTRY_WFLAG("syscfgschema", Exec_Hal_PrintSysJsonSchemas, CommandNode::Flags::AUTOGEN_BUTTON, "print the json schema of /sys/cfg.json"),
#endif
    };

    static constexpr CommandNode HalMetaItems[] = {
        DALHAL_CMD_EXEC_ENTRY_WFLAG("gpio", Exec_Hal_GetAvailableGPIOs, CommandNode::Flags::AUTOGEN_BUTTON, "get a list of available GPIO on this target and their functions"),
        DALHAL_CMD_GROUP_ENTRY("reg", HalMetaRegistryItems, "print registry metadata"),
    };

    static constexpr CommandNode HalItems[] = {
        DALHAL_CMD_EXEC_ENTRY("exec", Exec_Hal_Exec, "run device exec cmd"),
        DALHAL_CMD_GROUP_ENTRY("write", HalWriteItems, "run device write cmds"),
        DALHAL_CMD_GROUP_ENTRY("read", HalReadItems, "run device read cmds"),
        DALHAL_CMD_GROUP_ENTRY("wr", HalWriteItems, "run device write cmds - alias for write"),
        DALHAL_CMD_GROUP_ENTRY("rd", HalReadItems, "run device read cmds - alias for read"),
        DALHAL_CMD_GROUP_ENTRY("config", HalConfigItems, "hal config cmds"),
#if !defined(DALHAL_MINIMAL)
        DALHAL_CMD_GROUP_ENTRY("scripts", HalScriptItems, "script specific commands"),
#endif
        DALHAL_CMD_GROUP_ENTRY("meta", HalMetaItems, "print metadata"),
    };
#if defined(DALHAL_HAS_WIFI) // Arduino WiFi API (arduino core or ports/esp-idf/WiFi)
    static constexpr CommandNode WiFiItems[] = {
        DALHAL_CMD_EXEC_ENTRY("scan", Exec_WiFi_Scan, "Scan WiFi for AP:s"),
        DALHAL_CMD_EXEC_ENTRY("set_b64", Exec_WiFi_Set_b64, "Set current WiFi settings from the given b64 encoded string"),
        DALHAL_CMD_EXEC_ENTRY("set_json", Exec_WiFi_Set_Json, "Set current WiFi settings from the given json encoded string"),
    };
#endif
#if defined(DALHAL_SD_CARD)
    static constexpr CommandNode SystemSdItems[] = {
        DALHAL_CMD_EXEC_ENTRY_WFLAG("info", Exec_System_Sd_Info, CommandNode::Flags::AUTOGEN_BUTTON, "the SD card: mounted, bus, id (system/sd/format needs it), size and used in kB"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("mount", Exec_System_Sd_Mount, CommandNode::Flags::AUTOGEN_BUTTON, "mount the SD card at /sd again (the settings of the boot: /sys/cfg.json or the autodetect)"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("unmount", Exec_System_Sd_Unmount, (CommandNode::Flags::AUTOGEN_BUTTON | CommandNode::Flags::DANGER), "unmount the SD card, it can be taken out"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("format", Exec_System_Sd_Format, CommandNode::Flags::DANGER, "system/sd/format/<id>: format the SD card, everything on it is lost; <id> is the id of system/sd/info (only the card that was seen is formatted). ESP-IDF and Teensy"),
    };
#endif
    static constexpr CommandNode SystemSerialItems[] = {
        DALHAL_CMD_EXEC_ENTRY("framed", Exec_System_Serial_Framed, "system/serial/framed[/<baud>]: the framed mode of the serial port (only as a text line on it): the WebSocket protocol in SLIP frames, for a bridge or Web Serial (docs/API.md); baud = the UART speed while it is on"),
    };
    static constexpr CommandNode SystemItems[] = {
        
        DALHAL_CMD_EXEC_ENTRY("info", Exec_System_Info, "System info"),
        DALHAL_CMD_EXEC_ENTRY("runtime", Exec_System_Runtime, "only what changes while running: uptime, heap, system time (the auto refresh of the System Info tab)"),
#if !defined(DALHAL_PLATFORM_PC)
        DALHAL_CMD_EXEC_ENTRY_WFLAG("heap", Exec_System_Heap, CommandNode::Flags::AUTOGEN_BUTTON, "Print heap info"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("reset", Exec_System_Reset_Restart, (CommandNode::Flags::AUTOGEN_BUTTON | CommandNode::Flags::DANGER), "Reset the system"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("restart", Exec_System_Reset_Restart, (CommandNode::Flags::DANGER), "Restart the system (same as reset)"),
#endif
        DALHAL_CMD_EXEC_ENTRY("HeartbeatLed", Exec_System_HeartbeatLed, "HeartBeatLed set timings"),
        DALHAL_CMD_EXEC_ENTRY("ver", Exec_System_Build_Ver_Print, "Print current build version"),
        DALHAL_CMD_GROUP_ENTRY("serial", SystemSerialItems, "the serial port API"),
#if defined(DALHAL_SD_CARD)
        DALHAL_CMD_GROUP_ENTRY("sd", SystemSdItems, "the SD card (/sd): info, mount, unmount, format"),
#endif
#if defined(DALHAL_SYSTEM_CONFIG)
        DALHAL_CMD_EXEC_ENTRY_WFLAG("syscfg", Exec_System_SysCfg, CommandNode::Flags::AUTOGEN_BUTTON, "the items of /sys/cfg.json and their state"),
#endif
#if defined(DALHAL_RECOVERY_UPDATER)
        DALHAL_CMD_EXEC_ENTRY_WFLAG("update", Exec_System_Update, (CommandNode::Flags::DANGER), "restart into the recovery updater (http://<ip>/, espota on ESP32), it boots the app again after 10 min without an update"),
#endif
    };

    static constexpr CommandNode ApiItems[] = {
         DALHAL_CMD_EXEC_ENTRY("vFiles", Exec_Api_PrintVirtualFiles, "Print all current virtual files"),
    };

    static constexpr CommandNode HelpItems[] = {
        DALHAL_CMD_EXEC_ENTRY("all", Exec_Help_Cmd_All, "Returns the whole cmd tree"),
        DALHAL_CMD_EXEC_ENTRY("type", Exec_Help_Cmd_Type, "help/type/<type>: functions and events of a device type (help/type alone lists the types); a configured device: ?<path>, e.g. hal/read/value/?hum"),
    };

    static constexpr CommandNode FsItems[] = {
        DALHAL_CMD_EXEC_ENTRY("mounts", FsCommands::Exec_Mounts, "the mounted filesystems with total/used bytes"),
        DALHAL_CMD_EXEC_ENTRY("list", FsCommands::Exec_List, "fs/list/fs=littlefs&path=%2Fdir: the folder as JSON (the parameters %XX encoded, as /fs?op=list)"),
        DALHAL_CMD_EXEC_ENTRY("get", FsCommands::Exec_Get, "fs/get/fs=&path=&offset=0&len=8192: a part of a file (binary block)"),
        DALHAL_CMD_EXEC_ENTRY("put", FsCommands::Exec_Put, "fs/put/fs=&path=&size=N[&chunk=M]: starts an upload, the data follows as binary messages [1][data] of at most 8192 (or M) bytes"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("delete", FsCommands::Exec_Delete, CommandNode::Flags::DANGER, "fs/delete/fs=&path=: a file or an empty folder (&recursive=1&confirm=<last 6 hex digits of the MAC>: a folder with its content)"),
        DALHAL_CMD_EXEC_ENTRY("mkdir", FsCommands::Exec_Mkdir, "fs/mkdir/fs=&path=: a folder"),
        DALHAL_CMD_EXEC_ENTRY("rename", FsCommands::Exec_Rename, "fs/rename/fs=&from=&to=: rename/move within one filesystem"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("format", FsCommands::Exec_Format, CommandNode::Flags::DANGER, "fs/format/confirm=<last 6 hex digits of the MAC>: format LittleFS, ALL files are lost (save fs/raw first); mounted again after it"),
        DALHAL_CMD_EXEC_ENTRY("rawinfo", FsCommands::Exec_RawInfo, "fs/rawinfo: the size of the raw LittleFS image (fs/raw) and a file name for it"),
        DALHAL_CMD_EXEC_ENTRY("raw", FsCommands::Exec_Raw, "fs/raw/offset=0&len=8192: a part of the LittleFS partition as it is on flash (binary block), the backup before a format; ESP32 and Teensy 4"),
    };

    static constexpr CommandNode LogItems[] = {
        DALHAL_CMD_EXEC_ENTRY_WFLAG("print", Exec_PrintLog, CommandNode::Flags::AUTOGEN_BUTTON, "print log"),
        DALHAL_CMD_EXEC_ENTRY_WFLAG("clear", Exec_ClearLog, (CommandNode::Flags::AUTOGEN_BUTTON | CommandNode::Flags::DANGER), "clear log"),
    };

    static constexpr CommandNode RootItems[] = {
        DALHAL_CMD_GROUP_ENTRY("hal", HalItems, "HAL subsystem"),
        DALHAL_CMD_GROUP_ENTRY("api", ApiItems, "API specific commands"),
        DALHAL_CMD_GROUP_ENTRY("system", SystemItems, "System commands"),
        DALHAL_CMD_GROUP_ENTRY("fs", FsItems, "the filesystems (the frontend and the extensions; tools can also use HTTP /fs?op=..)"),
#if defined(DALHAL_HAS_WIFI) // Arduino WiFi API (arduino core or ports/esp-idf/WiFi)
        DALHAL_CMD_GROUP_ENTRY("wifi", WiFiItems, "WiFi management"),
#endif
        DALHAL_CMD_GROUP_ENTRY("log", LogItems, "dalhal logger"),
        DALHAL_CMD_EXEC_AND_GROUP_ENTRY("help", Exec_Help_Cmd_All, HelpItems, "Show help"),
    };

    static constexpr CommandNode RootItem = {
        CE_MATCH_EMIT_STR(""), DALHAL_CMD_CHILDREN(RootItems), CE_EMIT_STR("root item")
    };

    void PrintOperationSuccess(const char* tag, CommandCallback cb) {
        BlockStreamer bs(cb, tag, BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write(F("{\"info\":\"OK\"}"));
    }

    void PrintOperationFail(const char* tag, ZeroCopyString& message, CommandCallback cb) {
        BlockStreamer bs(cb, tag, BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        sbs.write_jsonMemberStart(F("error"));
        sbs.write_jsonQuoted(message.start, message.Length());
        sbs.write_json_object_end();
    }

    static void PrintHelpNodeJson(const CommandNode& node, StringBuilderStreamer& sbs) {
        sbs.write_json_object_begin();

        // name
        sbs.write_jsonMemberStart(F("name"));
        node.name(nullptr, &sbs);

        // help
        sbs.write_json_value_separator();
        sbs.write_jsonMemberStart(F("help"));
        node.help(sbs);

        if (node.flags & CommandNode::Flags::AUTOGEN_BUTTON) {
            sbs.write_json_value_separator();
            sbs.write_jsonBool(F("autogenbutton"), true);
        }

        if (node.flags & CommandNode::Flags::DANGER) {
            sbs.write_json_value_separator();
            sbs.write_jsonBool(F("autogendanger"), true);
        }

        // children
        sbs.write_json_value_separator();
        sbs.write_jsonMemberStart(F("children"));
        sbs.write_json_array_begin();

        for (size_t i = 0; i < node.children_count; i++) {
            if (node.children[i].flags & CommandNode::Flags::HIDDEN) {
                continue;
            }
            if (i > 0) {
                sbs.write_json_value_separator();
            }

            PrintHelpNodeJson(node.children[i], sbs);
        }

        sbs.write_json_array_end();

        sbs.write_json_object_end();
    }

    HALOperationResult ValidateDeviceExistence(CommandExecutor::ReadWriteCmdParameters& params, BlockStreamer& bs, Device** outDevice) {
        // check if have uid given
        if (params.zcUid.IsEmpty()) {
            StringBuilderStreamer& sbs = bs.writer();
            sbs.write_json_object_begin();
            sbs.write_jsonString(F("error"), F("uid path is empty"));
            sbs.write_json_object_end();
            return HALOperationResult::DeviceUIDPathEmpty;
        }
        // check if device exists
        UIDPath uidPath(params.zcUid);
        DeviceFindResult devFindRes = DeviceManager::findDevice(uidPath, *outDevice);
        if (devFindRes != DeviceFindResult::Success) {
            StringBuilderStreamer& sbs = bs.writer();
            sbs.write_json_object_begin();
            sbs.write_jsonMemberStart(F("error"));
            sbs.write_char('"');
            sbs.write(F("device not found: "));
            sbs.write(params.zcUid);
            sbs.write_char('"');
            sbs.write_json_object_end();
            return HALOperationResult::DeviceNotFound;
        }

        return HALOperationResult::Success;
    }

    HALOperationResult ExecuteNode(const CommandNode& node, ZeroCopyString& zcStr, CommandCallback cb) {
        if (zcStr.IsEmpty()) {
            if (node.execute != nullptr) {
                return node.execute(zcStr, cb);
            }

            return HALOperationResult::UnsupportedCommand;
        }

        ZeroCopyString next = zcStr.SplitOffHead('/');

        for (size_t i = 0; i < node.children_count; i++) {
            const CommandNode& child = node.children[i];

            if (child.name(&next, nullptr)) {

                // If there is more path remaining, descend
                if (zcStr.NotEmpty() && child.children_count > 0) {
                    return ExecuteNode(child, zcStr, cb);
                }

                // Path ended here
                if (child.execute != nullptr) {
                    return child.execute(zcStr, cb);
                }

                // No execution here, but maybe children exist
                if (child.children_count > 0) {
                    return ExecuteNode(child, zcStr, cb);
                }

                return HALOperationResult::UnsupportedCommand;
            }
        }

        // No child matched
        // Allow current node to consume remaining args
        if (node.execute != nullptr) {
            return node.execute(zcStr, cb);
        }

        return HALOperationResult::UnsupportedCommand;
    }

    bool CommandExecutor::execute(ZeroCopyString& zcStr, CommandCallback cb) {
        ZeroCopyString zcStrCmd = zcStr; // create copy to make it possible to print full cmd in case of error

        HALOperationResult res = ExecuteNode(RootItem, zcStr, cb);
        if (res != HALOperationResult::Success) {
            BlockStreamer bs(cb, zcStrCmd.start, BlockStreamer::DataType::Json);
            StringBuilderStreamer& sbs = bs.writer();
            sbs.write_json_object_begin();
            sbs.write_jsonString(F("error"), HALOperationResultToString(res));
            sbs.write_json_value_separator();
            sbs.write_jsonString(F("cmd"), zcStrCmd);
            sbs.write_json_object_end();
            return false;
        } 
        return true;
    }

    bool reloadJSON(ZeroCopyString& zcStr, CommandCallback cb) {
        ZeroCopyString zcOptionalFileName = zcStr.SplitOffHead('/');
#ifdef DALHAL_CommandExecutor_DEBUG_CMD
        message += "\"filename\":\"" + (zcOptionalFileName.NotEmpty()?zcOptionalFileName.ToString():"default") + "\"}";
#endif
        std::string filePath;
#if defined(ESP32) || defined(ESP8266) || defined(__IMXRT1062__)
        filePath = '/';
#endif
        if (zcOptionalFileName.Length() == 0) {
            filePath += DALHAL::ToStdString(F("hal/cfg.json")).c_str();
        } else {
            filePath += DALHAL::ToStdString(F("hal/")).c_str() + zcOptionalFileName.ToString();
        }

#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
        std::cout << "Reload cfg json: " << filePath << std::endl;  
#endif
        BlockStreamer bs(cb, "reloadJSON", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        if (DeviceManager::ReadJSON(filePath.c_str())) {
#if !defined(DALHAL_MINIMAL)
            // the devices were replaced: the loaded scripts point to the old ones, so they can not be kept
            // (an invalid cfg keeps the old devices, and with them the running scripts)
            ScriptEngine::UnloadAllScripts();
#endif
            sbs.write(F("{\"info\":\"OK\"}"));
            DeviceManager::begin();
            
            return true;
        } else {
            sbs.write(F("{\"info\":\"FAIL\"}"));
            return false;
        }
    }

#if defined(DALHAL_HAS_WIFI) // Arduino WiFi API (arduino core or ports/esp-idf/WiFi)
    bool ConnectToNewWiFi(const char* ssid, const char* pass) {
        bool anyError = false;
        WiFi.persistent(true);      // ESP8266: saves credentials to flash. ESP32: harmless, ignored.
        if (!WiFi.begin(ssid, pass)) { anyError = true; }      // Connects to the AP.
        if (!WiFi.setAutoConnect(true)) {anyError = true; }    // ESP32: ensures reconnect on boot. ESP8266: also works.
        if (!WiFi.setAutoReconnect(true)) { anyError = true; } // ESP32: reconnect if connection drops. ESP8266: ignored (does nothing).
        WiFi.persistent(false); 
        return anyError == false;
    }
#endif

    HALOperationResult Exec_Help_Cmd_All(ZeroCopyString& zcStr, CommandCallback cb) {

        BlockStreamer bs(cb, "help", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();

        sbs.write_json_object_begin();

        sbs.write_jsonMemberStart(F("root"));
        PrintHelpNodeJson(RootItem, sbs);

        sbs.write_json_object_end();

        return HALOperationResult::Success; 
    }
    /** help/type/<type>: the functions (with help) and events of a device type, e.g. help/type/DHT;
     * help/type alone lists the types (as hal/meta/reg/types). The help of a configured device: ?<path>, e.g.
     * hal/read/value/?hum */
    HALOperationResult Exec_Help_Cmd_Type(ZeroCopyString& zcStr, CommandCallback cb) {
        ZeroCopyString zcType = zcStr.SplitOffHead('/');
        zcType.Trim();
        if (zcType.IsEmpty()) {
            return Exec_Hal_PrintRegistry_Types(zcStr, cb);
        }
        char type[32];
        const size_t len = zcType.Length();
        BlockStreamer bs(cb, "help/type", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        if (len >= sizeof(type)) {
            sbs.write_jsonString(F("error"), F("type name too long"));
            sbs.write_json_object_end();
            return HALOperationResult::InvalidArgument;
        }
        memcpy(type, zcType.start, len);
        type[len] = '\0';

        sbs.write_jsonMemberStart(F("types"));
        sbs.write_json_array_begin();
        bool first = true;
        uint32_t matches = Registry::PrintTypeHelpTo(RootDevicesRegistry, type, sbs, first);
        sbs.write_json_array_end();
        if (matches == 0) {
            sbs.write_json_value_separator();
            sbs.write_jsonString(F("error"), F("unknown device type, help/type lists the types"));
        }
        sbs.write_json_object_end();
        return (matches > 0) ? HALOperationResult::Success : HALOperationResult::InvalidArgument;
    }
    HALOperationResult Exec_System_Info(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "info", BlockStreamer::DataType::Json);
        Info::getInfo(bs.writer());
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_System_Runtime(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "runtime", BlockStreamer::DataType::Json);
        Info::getRuntime(bs.writer());
        return HALOperationResult::Success;
    }
#if defined(DALHAL_SD_CARD)
    /** the state of the card as the members of an object (after its first member) */
    static void WriteSdState(StringBuilderStreamer& sbs) {
        const char* bus = Drivers::SD_Card::BusName();
        char id[16];
        const bool hasId = Drivers::SD_Card::CardId(id);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("mounted"), bus[0] != '\0');
        sbs.write_json_value_separator(); sbs.write_jsonString(F("bus"), bus);
        if (hasId) { sbs.write_json_value_separator(); sbs.write_jsonString(F("id"), id); }
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("total_kb"), (uint32_t)(Drivers::SD_Card::TotalBytes() / 1024));
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("used_kb"), (uint32_t)(Drivers::SD_Card::UsedBytes() / 1024));
    }
    HALOperationResult Exec_System_Sd_Info(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "sd", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        sbs.write_jsonBool(F("sd"), true);
        WriteSdState(sbs);
        sbs.write_json_object_end();
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_System_Sd_Mount(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "sd", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        const bool ok = Drivers::SD_Card::Mount();
        char id[16];
        if (ok) sbs.write_jsonString(F("info"), F("mounted at /sd"));
        else if (Drivers::SD_Card::CardId(id)) sbs.write_jsonString(F("error"), F("the card answers but has no usable filesystem: format it (system/sd/format/<id>)"));
        else sbs.write_jsonString(F("error"), F("no card answers (none in the slot, or it needs a power cycle: take it out and in)"));
        WriteSdState(sbs);
        sbs.write_json_object_end();
        return HALOperationResult::Success; // the command ran, the answer says if the card is mounted (an error result would drop it)
    }
    HALOperationResult Exec_System_Sd_Unmount(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "sd", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        Drivers::SD_Card::Unmount();
        sbs.write_jsonString(F("info"), F("unmounted, the card can be taken out"));
        WriteSdState(sbs);
        sbs.write_json_object_end();
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_System_Sd_Format(ZeroCopyString& zcStr, CommandCallback cb) {
        std::string id = zcStr.SplitOffHead('/').ToString();
        BlockStreamer bs(cb, "sd", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        const char* err = id.empty() ? "system/sd/format/<id>: the id of system/sd/info is needed" : Drivers::SD_Card::Format(id.c_str());
        if (err == nullptr) sbs.write_jsonString(F("info"), F("formatted and mounted at /sd"));
        else sbs.write_jsonString(F("error"), err);
        WriteSdState(sbs);
        sbs.write_json_object_end();
        return HALOperationResult::Success; // the answer says if it was formatted (an error result would drop it)
    }
#endif
#if !defined(DALHAL_PLATFORM_PC)
    HALOperationResult Exec_System_Heap(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "heap", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        sbs.write_jsonNumber(F("Heap"), Platform::FreeHeap());
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("Max block"), Platform::LargestFreeBlock());
        sbs.write_json_object_end();
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_System_Reset_Restart(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "reset", BlockStreamer::DataType::PlainText);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write(F("the system will now restart"));
        sbs.flush();

        Platform::Restart();
    }
#endif
#if defined(DALHAL_RECOVERY_UPDATER)
    HALOperationResult Exec_System_Update(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "update", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        if (!RecoveryUpdater::Request()) {
            sbs.write_jsonString(F("error"), F("no recovery updater on this device (ESP32: old partition layout, see targets/recovery; Teensy: targets/teensy-recovery)"));
            sbs.write_json_object_end();
            return HALOperationResult::ExecutionFailed;
        }
        sbs.write_jsonString(F("info"), F("restarting into the recovery updater: http://<this ip>/ or espota"));
        sbs.write_json_object_end();
        sbs.flush();
        Platform::Restart();
    }
#endif
    HALOperationResult Exec_System_HeartbeatLed(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "HeartbeatLed", BlockStreamer::DataType::PlainText);
        StringBuilderStreamer& sbs = bs.writer();
        HeartbeatLed::parseCmd(zcStr, sbs);
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_System_Build_Ver_Print(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "ver", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write(F("{\"build_version\":\"" BUILD_VER_STR "\"}"));
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_System_Serial_Framed(ZeroCopyString& zcStr, CommandCallback cb) {
        char msg[112];
#if DALHAL_SERIAL_FRAMED
        // system/serial/framed/<baud>: the UART speed of the framed mode (after the answer line), else it stays
        uint32_t baud = 0;
        bool baudOk = true;
        for (const char* p = zcStr.start; p != nullptr && p < zcStr.end; p++) {
            if (*p < '0' || *p > '9') { baudOk = false; break; }
            baud = baud * 10 + (uint32_t)(*p - '0');
            if (baud > 10000000) { baudOk = false; break; }
        }
        if (!baudOk || (baud != 0 && baud < 9600)) {
            snprintf(msg, sizeof(msg), "{\"error\":\"system/serial/framed/<baud>: baud 9600..10000000\"}");
        } else if (!SerialAPI::InTextCommand()) {
            snprintf(msg, sizeof(msg), "{\"error\":\"only as a text line on the serial port\"}");
        } else {
            SerialFramed::RequestStart(baud); // after this answer line (SerialAPI)
            snprintf(msg, sizeof(msg), "{\"framed\":1,\"max\":%u,\"baud\":%u}", (unsigned)DALHAL_SERIAL_FRAMED_MAX, (unsigned)baud);
        }
#else
        (void)zcStr;
        snprintf(msg, sizeof(msg), "{\"error\":\"no framed serial mode on this platform\"}");
#endif
        ZeroCopyString zc(msg);
        cb(zc, CmdCbType::Control);
        return HALOperationResult::Success;
    }
#if defined(DALHAL_HAS_WIFI) // Arduino WiFi API (arduino core or ports/esp-idf/WiFi)
    HALOperationResult Exec_WiFi_Scan(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "wifi/scan", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_array_begin();
        int n = WiFi.scanNetworks(false, true);
        for (int i = 0; i < n; i++) {
            if (i > 0) {
                sbs.write_json_value_separator();
            }
            std::string ssidB64 = b64urlEncode(WiFi.SSID(i).c_str());
            const char* enc;
            switch(WiFi.encryptionType(i)) {
#if defined(ESP32)
                case WIFI_AUTH_OPEN: enc = "OPEN"; break;
                case WIFI_AUTH_WEP: enc = "WEP"; break;
                case WIFI_AUTH_WPA_PSK: enc = "WPA"; break;
                case WIFI_AUTH_WPA2_PSK: enc = "WPA2"; break;
                case WIFI_AUTH_WPA_WPA2_PSK: enc = "WPA/WPA2"; break;
                case WIFI_AUTH_WPA2_ENTERPRISE: enc = "WPA2-E"; break;
#elif defined(ESP8266)
                case AUTH_OPEN: enc = "OPEN"; break;
                case AUTH_WEP: enc = "WEP"; break;
                case AUTH_WPA_PSK: enc = "WPA"; break;
                case AUTH_WPA2_PSK: enc = "WPA2"; break;
                case AUTH_WPA_WPA2_PSK: enc = "WPA/WPA2"; break;
                //case AUTH_WPA2_ENTERPRISE: enc = "WPA2-E"; break; // dont exist on esp8266

#endif
                default: enc = "UNK"; break;
            }
            sbs.write_json_object_begin();
            sbs.write_jsonString(F("ssid"), ssidB64.c_str());
            sbs.write_json_value_separator();
            sbs.write_jsonNumber(F("ch"), (uint32_t)WiFi.channel(i));
            sbs.write_json_value_separator();
            sbs.write_jsonNumber(F("freq"), (uint32_t)(WiFi.channel(i) <= 14 ? 2400 : 5000)); // crude 2.4/5 GHz
            sbs.write_json_value_separator();
            sbs.write_jsonNumber(F("rssi"), (int32_t)WiFi.RSSI(i));
            sbs.write_json_value_separator();
            sbs.write_jsonString(F("encryption"), enc);
            sbs.write_json_object_end();
        }
        sbs.write_json_array_end();
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_WiFi_Set_b64(ZeroCopyString& zcStr, CommandCallback cb) {
        if (zcStr.CountChar(':') == 0) {
            cb(F("wifi/set_b64/error/missingparams\r\n"), CmdCbType::Control);
            return HALOperationResult::ExecutionFailed;
        }
        DALHAL::ZeroCopyString zcSSID = zcStr.SplitOffHead(':');
        char ssid[33] = {0};
        char pass[65] = {0};

        int ssidLen = b64urlDecode((uint8_t*)ssid, sizeof(ssid) - 1, zcSSID);
        int passLen = b64urlDecode((uint8_t*)pass, sizeof(pass) - 1, zcStr);
        if (ssidLen <= 0 || passLen < 0) {
            if (ssidLen == 0) {
                cb(F("wifi/set_b64/error/ssid/empty\r\n"), CmdCbType::Control);
            } else if (ssidLen == -1) {
                cb(F("wifi/set_b64/error/ssid/invalidchar\r\n"), CmdCbType::Control);
            } else if (ssidLen == -2) {
                cb(F("wifi/set_b64/error/ssid/long\r\n"), CmdCbType::Control);
            }

            if (passLen == -1) {
                cb(F("wifi/set_b64/error/pass/invalidchar\r\n"), CmdCbType::Control);
            } else if (passLen == -2) {
                cb(F("wifi/set_b64/error/pass/long\r\n"), CmdCbType::Control);
            }
            return HALOperationResult::ExecutionFailed;
        }
        if (!ConnectToNewWiFi(ssid, pass)) {
            cb(F("wifi/set_b64/FAIL\r\n"), CmdCbType::Control);
            return HALOperationResult::ExecutionFailed;
        }
        cb(F("wifi/set_b64/OK\r\n"), CmdCbType::Control);
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_WiFi_Set_Json(ZeroCopyString& zcStr, CommandCallback cb) {
        DynamicJsonDocument doc(256);
        DeserializationError err = deserializeJson(doc, zcStr.start); // safe to use start here as that string is null terminated
        if(err) {
            cb(F("wifi/set_json/error/invalidjson\r\n"), CmdCbType::Control);
            return HALOperationResult::ExecutionFailed;
        }

        const char* ssid = doc["ssid"];
        const char* pass = doc["pass"];

        if(ssid == nullptr || ssid[0] == '\0') {
            cb(F("wifi/set_json/error/ssid/empty\r\n"), CmdCbType::Control);
            return HALOperationResult::ExecutionFailed;
        }

        if(pass == nullptr) pass = ""; // allow empty password if desired

        if (!ConnectToNewWiFi(ssid, pass)) {
            cb(F("wifi/set_json/FAIL\r\n"), CmdCbType::Control);
            return HALOperationResult::ExecutionFailed;
        }
        cb(F("wifi/set_json/OK\r\n"), CmdCbType::Control);
        return HALOperationResult::Success;
    }
#endif

    HALOperationResult Exec_Hal_Exec(ZeroCopyString& zcStr, CommandCallback cb) {
        CommandExecutor::ExecCmdParameters params(zcStr);
        // check if have uid given
        if (params.zcUid.IsEmpty()) {
            GlobalLogger.Error(F("uid path empty"));
            return HALOperationResult::InvalidArgument;
        }
        // first check if device exists
        UIDPath uidPath(params.zcUid);
        Device* outDevice = nullptr;
        DeviceFindResult devFindRes = DeviceManager::findDevice(uidPath, outDevice);
        if (devFindRes != DeviceFindResult::Success) {
            GlobalLogger.Error(F("device not found: "), params.zcUid);
            GlobalLogger.setLastEntrySource(DeviceFindResultToString(devFindRes));
            return HALOperationResult::DeviceNotFound;
        }

        HALOperationResult res = HALOperationResult::NotSet;

        auto fnRes = GetDeviceFunction<FunctionTypes::Exec>(outDevice, params.zcCmd);
        if (fnRes.result == HALOperationResult::Success) {
            res = fnRes.fn(outDevice);
        }

        if (res != HALOperationResult::Success) {
            std::string str = ToStdString(HALOperationResultToString(res));
            str += outDevice->Type;
            GlobalLogger.Error(F("HALOperationResult: "), str.c_str());
            return res;
        }
        BlockStreamer bs(cb, "hal/exec", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        sbs.write_jsonString(F("info"), F("OK"));
        sbs.write_json_object_end();
        return HALOperationResult::Success;
    }
    
    HALOperationResult Exec_Hal_Read_String(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "hal/read/string", BlockStreamer::DataType::Json);
        Device* device = nullptr;
        CommandExecutor::ReadWriteCmdParameters params(zcStr);
        HALOperationResult opres = ValidateDeviceExistence(params, bs, &device);
        if (opres != HALOperationResult::Success) {
            return opres;
        }
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();

        if (params.isHelpRequest == false) {
            auto fnRes = GetDeviceFunctionEntry<FunctionTypes::ReadString>(device, params.zcCmd);
            opres = fnRes.result;
            if (opres == HALOperationResult::Success) {
                opres = fnRes.entry->fn(device, params.zcParameters, sbs);
            }
        } else {
            sbs.write_jsonMemberStart(F("help"));
            if (params.cmdIsPresent == false) {
                opres = GetDeviceFunctions<FunctionTypes::ReadString>(device, sbs);
            } else {
                auto fnRes = GetDeviceFunctionEntry<FunctionTypes::ReadString>(device, params.zcCmd);
                opres = fnRes.result;
                if (opres == HALOperationResult::Success) {
                    fnRes.entry->help(sbs);
                }
            }
            if (opres != HALOperationResult::Success) {
                sbs.write_json_null(); // here we decide what to write on error
            }
        }
        sbs.write_json_object_end();
        return opres;
    }
    HALOperationResult Exec_Hal_Write_String(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "hal/write/string", BlockStreamer::DataType::Json);
        Device* device = nullptr;
        CommandExecutor::ReadWriteCmdParameters params(zcStr);
        HALOperationResult opres = ValidateDeviceExistence(params, bs, &device);
        if (opres != HALOperationResult::Success) {
            return opres;
        }
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();

        if (params.isHelpRequest == false) {
            auto fnRes = GetDeviceFunctionEntry<FunctionTypes::WriteString>(device, params.zcCmd);
            opres = fnRes.result;
            if (opres == HALOperationResult::Success) {
                opres = fnRes.entry->fn(device, params.zcParameters, sbs);
            }
        } else {
            sbs.write_jsonMemberStart(F("help"));
            if (params.cmdIsPresent == false) {
                opres = GetDeviceFunctions<FunctionTypes::WriteString>(device, sbs);
            } else {
                auto fnRes = GetDeviceFunctionEntry<FunctionTypes::WriteString>(device, params.zcCmd);
                opres = fnRes.result;
                if (opres == HALOperationResult::Success) {
                    fnRes.entry->help(sbs);
                }
            }
            if (opres != HALOperationResult::Success) {
                sbs.write_json_null(); // here we decide what to write on error
            }
        }
        sbs.write_json_object_end();
        return opres;
    }

    HALOperationResult ConvertToHALValue(const ZeroCopyString& zcStr, HALValue& outVal) {
        NumberResult numRes = zcStr.ConvertStringToNumber();

        if (numRes.type == NumberType::INVALID) {
            return HALOperationResult::WriteValueNaN;
        }

        if (numRes.type == NumberType::FLOAT) {
            outVal = numRes.f32;
        } else if (numRes.type == NumberType::UINT32) {
            outVal = numRes.u32;
        } else if (numRes.type == NumberType::INT32) {
            outVal = numRes.i32;
        }
        return HALOperationResult::Success;
    }

    HALOperationResult Exec_Hal_Read_Value(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "hal/read/value", BlockStreamer::DataType::Json);
        Device* device = nullptr;
        CommandExecutor::ReadWriteCmdParameters params(zcStr);
        HALOperationResult opres = ValidateDeviceExistence(params, bs, &device);
        if (opres != HALOperationResult::Success) {
            return opres;
        }
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();

        if (params.isHelpRequest == false) {
            HALValue val;
            if (params.isBracketOp == false) {
                auto fnRes = GetDeviceFunction<FunctionTypes::ReadToHALValue>(device, params.zcCmd);
                opres = fnRes.result;
                if (opres == HALOperationResult::Success) {
                    opres = fnRes.fn(device, val);
                }
            } else {
                HALValue bracketIndexValue;
                opres = ConvertToHALValue(params.zcBracketParameter, bracketIndexValue);
                if (opres != HALOperationResult::Success) {
                    sbs.write_jsonString(F("error"), F("Invalid bracket index value."));
                    sbs.write_json_object_end();
                    return HALOperationResult::InvalidArgument;
                }
                auto fnRes = GetDeviceFunctionEntry<FunctionTypes::BracketOpRead>(device, params.zcCmd);
                opres = fnRes.result;
                if (opres == HALOperationResult::Success) {
                    opres = fnRes.entry->fn(device, bracketIndexValue, val);
                }
            }
            if (opres == HALOperationResult::Success) {
                sbs.write_jsonNumber(F("value"), val);
                if ( val.getType() == HALValue::Type::UINT) {
                    sbs.write_json_value_separator();
                    sbs.write_jsonMemberStart(F("hex"));
                    sbs.write_doublequote(); // a JSON string: unquoted hex digits are not valid JSON
                    sbs.write_asHex(val.asRawUInt());
                    sbs.write_doublequote();
                }
            }
        } else {
            sbs.write_jsonMemberStart(F("help"));
            if (params.isBracketOp == false) {
                if (params.cmdIsPresent == false) {
                    opres = GetDeviceFunctions<FunctionTypes::ReadToHALValue>(device, sbs);
                } else {
                    auto fnRes = GetDeviceFunctionEntry<FunctionTypes::ReadToHALValue>(device, params.zcCmd);
                    opres = fnRes.result;
                    if (opres == HALOperationResult::Success) {
                        fnRes.entry->help(sbs);
                    }
                }
            } else {
                if (params.cmdIsPresent == false) {
                    opres = GetDeviceFunctions<FunctionTypes::BracketOpRead>(device, sbs);
                } else {
                    auto fnRes = GetDeviceFunctionEntry<FunctionTypes::BracketOpRead>(device, params.zcCmd);
                    opres = fnRes.result;
                    if (opres == HALOperationResult::Success) {
                        fnRes.entry->help(sbs);
                    }
                }
            }
            if (opres != HALOperationResult::Success) {
                sbs.write_json_null(); // here we decide what to write on error
            }
        }

        sbs.write_json_object_end();
        return opres;
    }
    HALOperationResult Exec_Hal_Write_Value(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "hal/write/value", BlockStreamer::DataType::Json);
        Device* device = nullptr;
        CommandExecutor::ReadWriteCmdParameters params(zcStr);
        HALOperationResult opres = ValidateDeviceExistence(params, bs, &device);
        if (opres != HALOperationResult::Success) {
            return opres;
        }
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();

        if (params.isHelpRequest == false) {
            HALValue halValue;
            opres = ConvertToHALValue(params.zcParameters, halValue);

            if (opres != HALOperationResult::Success) {
                bool bValue = 0;
                if (params.zcParameters.ConvertTo_bool(bValue) == false) {
                    sbs.write_jsonString(F("error"), F("Invalid value."));
                    sbs.write_json_object_end();
                    return HALOperationResult::InvalidArgument;
                }
                halValue.set(bValue);
            }
            if (params.isBracketOp == false) {
                auto fnRes = GetDeviceFunction<FunctionTypes::WriteHALValue>(device, params.zcCmd);
                opres = fnRes.result;
                if (opres == HALOperationResult::Success) {
                    opres = fnRes.fn(device, halValue);
                }
            } else {
                HALValue bracketIndexValue;
                opres = ConvertToHALValue(params.zcBracketParameter, bracketIndexValue);
                if (opres != HALOperationResult::Success) {
                    sbs.write_jsonString(F("error"), F("Invalid bracket index value."));
                    sbs.write_json_object_end();
                    return HALOperationResult::InvalidArgument;
                }
                auto fnRes = GetDeviceFunctionEntry<FunctionTypes::BracketOpWrite>(device, params.zcCmd);
                opres = fnRes.result;
                if (opres == HALOperationResult::Success) {
                    opres = fnRes.entry->fn(device, bracketIndexValue, halValue);
                }
            }
            if (opres == HALOperationResult::Success) {
                sbs.write_jsonString(F("info"), F("Value written"));
                sbs.write_json_value_separator();
                sbs.write_jsonNumber(F("value"), halValue);
                // the object is closed once after the if/else below (it was closed here too: "...}}")
            }
        }
        else {
            sbs.write_jsonMemberStart(F("help"));
            if (params.isBracketOp == false) {
                if (params.cmdIsPresent == false) {
                    opres = GetDeviceFunctions<FunctionTypes::WriteHALValue>(device, sbs);
                } else {
                    auto fnRes = GetDeviceFunctionEntry<FunctionTypes::WriteHALValue>(device, params.zcCmd);
                    opres = fnRes.result;
                    if (opres == HALOperationResult::Success) {
                        fnRes.entry->help(sbs);
                    }
                }
            } else {
                if (params.cmdIsPresent == false) {
                    opres = GetDeviceFunctions<FunctionTypes::BracketOpWrite>(device, sbs);
                } else {
                    auto fnRes = GetDeviceFunctionEntry<FunctionTypes::BracketOpWrite>(device, params.zcCmd);
                    opres = fnRes.result;
                    if (opres == HALOperationResult::Success) {
                        fnRes.entry->help(sbs);
                    }
                }
            }
            if (opres != HALOperationResult::Success) {
                sbs.write_json_null(); // here we decide what to write on error
            }
        }
        
        sbs.write_json_object_end();
        return opres;
    }

    HALOperationResult Exec_Hal_Config_Reload(ZeroCopyString& zcStr, CommandCallback cb) {
        bool anyErrors = reloadJSON(zcStr, cb) == false;

        if (anyErrors) { return HALOperationResult::ExecutionFailed; }
#if !defined(DALHAL_MINIMAL)
        anyErrors = (ScriptEngine::ValidateAndLoadAllActiveScripts() == false);
#endif
        if (anyErrors) { return HALOperationResult::ExecutionFailed; }
        
        return HALOperationResult::Success;
        
    }
    HALOperationResult Exec_Hal_Config_Unload(ZeroCopyString& zcStr, CommandCallback cb) {

        return HALOperationResult::TODO_UnsupportedCommand;
    }
#if !defined(DALHAL_MINIMAL)
    HALOperationResult Exec_Hal_Scripts_Reload(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "hal/scripts/reload", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        bool ok = ScriptEngine::ValidateAndLoadAllActiveScripts();
        if (ok) sbs.write_jsonString(F("info"), F("ok"));
        else sbs.write_jsonString(F("error"), F("could not ValidateAndLoadAllActiveScripts"));
        sbs.write_json_object_end();
        return ok ? HALOperationResult::Success : HALOperationResult::ExecutionFailed;
    }

    HALOperationResult Exec_Hal_Scripts_Validate(ZeroCopyString& zcStr, CommandCallback cb) {
        std::string fileName = zcStr.SplitOffHead('/').ToString();
        BlockStreamer bs(cb, "hal/scripts/validate", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        bool ok = ScriptEngine::ValidateScriptFile(fileName.c_str());
        if (ok) sbs.write_jsonString(F("info"), F("ok"));
        else sbs.write_jsonString(F("error"), F("the script is not valid, see the log"));
        sbs.write_json_object_end();
        return HALOperationResult::Success; // the check was done, the answer says if the script is valid
    }

    HALOperationResult Exec_Hal_Scripts_Check(ZeroCopyString& zcStr, CommandCallback cb) {
        std::string name = zcStr.SplitOffHead('/').ToString();
        // a copy of the text: the tokenizer changes it in place, and the command string is not ours
        size_t length = zcStr.Length();
        char* text = new char[length + 1];
        if (length) memcpy(text, zcStr.start, length);
        text[length] = '\0';
        bool ok = ScriptEngine::ValidateScriptText(text, name.c_str());
        delete[] text;

        BlockStreamer bs(cb, "hal/scripts/check", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = bs.writer();
        sbs.write_json_object_begin();
        if (ok) sbs.write_jsonString(F("info"), F("ok"));
        else sbs.write_jsonString(F("error"), F("the script is not valid, see the log"));
        sbs.write_json_object_end();
        // Success also when it is not valid: a failing command would echo the whole command (the script) as an error
        return HALOperationResult::Success;
    }

    HALOperationResult Exec_Hal_Scripts_Unload(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "hal/scripts/unload", BlockStreamer::DataType::Json);
        ScriptEngine::UnloadAllScripts();
        bs.writer().write_jsonString(F("info"), F("unloaded"));
        return HALOperationResult::Success;
    }
    
    HALOperationResult Exec_Hal_Scripts_Stop(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "hal/scripts/stop", BlockStreamer::DataType::Json);
        ScriptEngine::ScriptBlocks::running = false;
        bs.writer().write_jsonString(F("info"), F("stopped"));
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_Hal_Scripts_Start(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "hal/scripts/start", BlockStreamer::DataType::Json);
        ScriptEngine::ScriptBlocks::running = true;
        bs.writer().write_jsonString(F("info"), F("started"));
        return HALOperationResult::Success;
    }
#endif
    HALOperationResult Exec_Hal_GetAvailableGPIOs(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "getAvailableGPIOs", BlockStreamer::DataType::Json);
        GPIO_manager::GetList(zcStr, bs.writer());
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_Hal_PrintDevices(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "printDevices", BlockStreamer::DataType::Json);
        DeviceManager::PrintTo(bs.writer());
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_PrintLog(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "logs", BlockStreamer::DataType::PlainText);
        GlobalLogger.printAllLogs(bs.writer());
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_ClearLog(ZeroCopyString& zcStr, CommandCallback cb) {
        BlockStreamer bs(cb, "logs_clear", BlockStreamer::DataType::PlainText);
        GlobalLogger.ClearLog();
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_Hal_PrintRegistry_Types(ZeroCopyString& zcStr, CommandCallback cb) {
        DALHAL::BlockStreamer bs(cb, "registry", DALHAL::BlockStreamer::DataType::Json);
        Registry::PrintTo(RootDevicesRegistry, Registry::PrintMode::Types, bs.writer());
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_Hal_PrintRegistry_Functions(ZeroCopyString& zcStr, CommandCallback cb) {
        DALHAL::BlockStreamer bs(cb, "registry", DALHAL::BlockStreamer::DataType::Json);
        Registry::PrintTo(RootDevicesRegistry, Registry::PrintMode::Functions, bs.writer());
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_Hal_PrintRegistry_Events(ZeroCopyString& zcStr, CommandCallback cb) {
        DALHAL::BlockStreamer bs(cb, "registry", DALHAL::BlockStreamer::DataType::Json);
        Registry::PrintTo(RootDevicesRegistry, Registry::PrintMode::Events, bs.writer());
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_Hal_PrintJsonSchemas(ZeroCopyString& zcStr, CommandCallback cb) {
        DALHAL::BlockStreamer bs(cb, "schema", BlockStreamer::DataType::Json);
        JsonSchema::ToJsonString::buildCompleteJsonSchemasStartingFrom(RootDevicesRegistry, bs.writer());
        return HALOperationResult::Success;
    }
#if defined(DALHAL_SYSTEM_CONFIG)
    HALOperationResult Exec_Hal_PrintSysJsonSchemas(ZeroCopyString& zcStr, CommandCallback cb) {
        DALHAL::BlockStreamer bs(cb, "schema", BlockStreamer::DataType::Json); // same tag and format as cfgschema
        JsonSchema::ToJsonString::buildCompleteJsonSchemasStartingFrom(SystemRegistry, bs.writer());
        return HALOperationResult::Success;
    }
    HALOperationResult Exec_System_SysCfg(ZeroCopyString& zcStr, CommandCallback cb) {
        DALHAL::BlockStreamer bs(cb, "syscfg", BlockStreamer::DataType::Json);
        SystemConfig::PrintTo(bs.writer());
        return HALOperationResult::Success;
    }
#endif
    HALOperationResult Exec_Api_PrintVirtualFiles(ZeroCopyString& zcStr, CommandCallback cb) {
        DALHAL::BlockStreamer bs(cb, "api/vFiles", BlockStreamer::DataType::Json);
        GetVirtualFiles(bs.writer());
        return HALOperationResult::Success;
    }
}