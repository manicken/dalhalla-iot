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

#include "DALHAL_Sys_Network_JSON_Schema.h"
#include "DALHAL_Sys_Network.h"

#if defined(DALHAL_SYSTEM_CONFIG)

#include <DALHAL/Core/Types/DALHAL_DeviceCreateContext.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_Bool.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringSizeConstrained.h>
#include <System/Network/Network.h> // DALHAL_NET_HOSTNAME_MAX

namespace DALHAL {

    namespace JsonSchema {

        namespace Sys_Network {

            // {"type":"Network", "uid":"net", "hostname":"vaxthus", "mdns":true, "services":true}
            // hostname: letters, digits and '-' (checked when the item is created), missing = dalhal-<MAC digits>
            constexpr SchemaStringSizeConstrained hostnameField = {"hostname", FieldPolicy::Optional, "", (uint16_t)1, (uint16_t)DALHAL_NET_HOSTNAME_MAX};
            constexpr SchemaBool mdnsField = {"mdns", FieldPolicy::Optional, true}; // <hostname>.local
            // the mDNS services: _dalhal._tcp (TXT id, mcu, ver, env, ws) and the web server as _http._tcp; false =
            // only the name answers (not found by a service search)
            constexpr SchemaBool servicesField = {"services", FieldPolicy::Optional, true};
            // the HTTP file route /fs?op=... (for tools); false = 403, the frontend and the extensions use the fs/...
            // WebSocket commands (failsafe mode does not read /sys/cfg.json: on there)
            constexpr SchemaBool fsHttpField = {"fs_http", FieldPolicy::Optional, true};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &hostnameField, &mdnsField, &servicesField, &fsHttpField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {"Network", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};

            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::Sys_Network* out) {
                const JsonVariant& j = *context.jsonObjItem;
                out->uid = encodeUID(CommonBase::uidFieldRequired.ExtractFrom(j));
                out->hostname = hostnameField.ExtractFrom(j);
                out->mdns = mdnsField.ExtractFrom(j);
                out->services = servicesField.ExtractFrom(j);
                out->fsHttp = fsHttpField.ExtractFrom(j);
            }

        }

    }

}

#endif
