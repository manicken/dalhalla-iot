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

#include "DALHAL_SystemDevices.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_ArrayOfPrimitives.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <Support/NTP.h>

namespace DALHAL {

    namespace JsonSchema {
        namespace Sys_NTP {
            // {"type":"NTP", "uid":"ntp", "tz":"CET-1CEST,M3.5.0,M10.5.0/3", "servers":["pool.ntp.org","time.nist.gov"], "refreshtimesec":86400}
            constexpr SchemaString tzField = {"tz", FieldPolicy::Optional}; // a POSIX TZ string, missing = NTP_DEFAULT_TZ (Support/NTP.h)
            constexpr SchemaArrayOfPrimitives serversField = {"servers", FieldPolicy::Optional, PrimitiveTypeFlags::AllowString}; // 1-2 servers
            constexpr SchemaUInt refreshField = {"refreshtimesec", FieldPolicy::Optional, (uint32_t)15, (uint32_t)0, (uint32_t)86400}; // the sync interval (min 15 s, default a day)

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &tzField, &serversField, &refreshField,
                nullptr,
            };
            constexpr JsonObjectSchema Root = {"NTP", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};
        }
    }

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_NTP::RegistryDefine = { Create, &JsonSchema::Sys_NTP::Root };

    Device* Sys_NTP::Create(DeviceCreateContext& context) { return new Sys_NTP(context); }

    Sys_NTP::Sys_NTP(DeviceCreateContext& context) : Device(context.deviceType) {
        const JsonVariant& j = *context.jsonObjItem;
        uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
        const char* tz = JsonSchema::Sys_NTP::tzField.ExtractFrom(j);
        const char* server1 = nullptr;
        const char* server2 = nullptr;
        if (j.containsKey(JsonSchema::Sys_NTP::serversField.name)) {
            JsonArray servers = j[JsonSchema::Sys_NTP::serversField.name].as<JsonArray>();
            if (servers.size() > 0) server1 = servers[0].as<const char*>();
            if (servers.size() > 1) server2 = servers[1].as<const char*>();
            if (servers.size() > 2) GlobalLogger.Warn(F("sys cfg NTP - only the first two servers are used"));
        }
        // the TZ is set at once (also before the network), the servers and the interval when NTP starts
        NTP::Configure(tz, server1, server2, JsonSchema::Sys_NTP::refreshField.ExtractFrom(j));
    }

    void Sys_NTP::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("tz"), NTP::TimeZone());
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("servers"));
        sbs.write_json_array_begin();
        sbs.write_jsonQuoted(NTP::Server(0));
        sbs.write_json_value_separator();
        sbs.write_jsonQuoted(NTP::Server(1));
        sbs.write_json_array_end();
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("refreshtimesec"), NTP::RefreshSec());
    }
}

#endif
