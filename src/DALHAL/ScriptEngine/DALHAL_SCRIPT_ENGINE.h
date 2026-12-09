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

#include <DALHAL/ScriptEngine/Runtime/DALHAL_SCRIPT_ENGINE_ScriptsToLoad.h>
#include <DALHAL/ScriptEngine/Runtime/DALHAL_SCRIPT_ENGINE_ScriptBlocks.h>

namespace DALHAL {
    namespace ScriptEngine {

        /** should be run before using LoadAllActiveScripts */
        bool ValidateAllActiveScripts(ScriptsToLoad& scriptsToLoad);
        /** begins with validating all scripts
         * and if all pass then it begins to load in the structures;
         * if any fails, the scripts loaded before are kept and keep their running state
         * (the caller must call UnloadAllScripts first when the devices they use are gone, see hal/config/reload)
         */
        bool ValidateAndLoadAllActiveScripts();
        /** stops and deletes all loaded scripts; needed when the devices they use are replaced (the scripts hold
         * pointers to them), before the scripts can run again. The destructors do not touch the devices, so it
         * can be done after the devices are deleted */
        void UnloadAllScripts();
        /** only parses one script file of the scripts folder (fileName without folder, e.g. "script1.txt"),
         * the errors go to the log; the loaded scripts and their running state are not touched,
         * so it can be used to check a script before it is activated (e.g. by the frontend script editor) */
        bool ValidateScriptFile(const char* fileName);
        /** the same for a script text in RAM (e.g. sent by the frontend before it is saved): nothing is written
         * to the flash; text is changed (tokenized in place), name is only used in the messages */
        bool ValidateScriptText(char* text, const char* name);
        
    }
}