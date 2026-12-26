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

#include "DALHAL_Sys_NTP_JSON_Schema.h"
#include "DALHAL_Sys_NTP.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <DALHAL/Core/Types/DALHAL_DeviceCreateContext.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_ArrayOfPrimitives.h>
#include <DALHAL/Support/DALHAL_Logger.h>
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

            // the values are not stored in the item but in Support/NTP (they are only valid while the JSON
            // document exists), so they are handed over here
            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::Sys_NTP* out) {
                const JsonVariant& j = *context.jsonObjItem;
                out->uid = encodeUID(CommonBase::uidFieldRequired.ExtractFrom(j));
                const char* tz = tzField.ExtractFrom(j);
                const char* server1 = nullptr;
                const char* server2 = nullptr;
                if (j.containsKey(serversField.name)) {
                    JsonArray servers = j[serversField.name].as<JsonArray>();
                    if (servers.size() > 0) server1 = servers[0].as<const char*>();
                    if (servers.size() > 1) server2 = servers[1].as<const char*>();
                    if (servers.size() > 2) GlobalLogger.Warn(F("sys cfg NTP - only the first two servers are used"));
                }
                // the TZ is set at once (also before the network), the servers and the interval when NTP starts
                NTP::Configure(tz, server1, server2, refreshField.ExtractFrom(j));
            }

        }

    }

}

#endif
