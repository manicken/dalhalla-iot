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

#include "DALHAL_SCRIPT_ENGINE.h"

#include <DALHAL/ScriptEngine/DALHAL_SCRIPT_ENGINE_Reports.h>
#include <DALHAL/Support/DALHAL_DeleterTemplate.h>

#include <DALHAL/ScriptEngine/Runtime/DALHAL_SCRIPT_ENGINE_StatementBlock.h>
#include <DALHAL/ScriptEngine/Runtime/DALHAL_SCRIPT_ENGINE_ScriptBlock.h>

#include <DALHAL/ScriptEngine/Parser/DALHAL_SCRIPT_ENGINE_Tokenizer.h>
#include <DALHAL/ScriptEngine/Parser/DALHAL_SCRIPT_ENGINE_Parser.h>
#include <DALHAL/ScriptEngine/Parser/DALHAL_SCRIPT_ENGINE_Script_Token.h>
#include <DALHAL/ScriptEngine/Parser/DALHAL_SCRIPT_ENGINE_Parser_Expressions.h>

#include <DALHAL/Support/DALHAL_Logger.h>

#include <LittleFS.h>
#include <cstring> // strchr, strstr

#if defined(ESP32) || defined(ESP8266)
#include <Support/LittleFS_ext.h>
#else
#include <LittleFS_ext.h>
#endif

namespace DALHAL {
    namespace ScriptEngine {

        bool ValidateAllActiveScripts(ScriptsToLoad& scriptsToLoad)
        {
            bool valid = true;
            int count = scriptsToLoad.scriptFileCount;
            ZeroCopyString* files = scriptsToLoad.scriptFileList;
            for (int i = 0;i<count;i++) {
                
                std::string path = DALHAL_SCRIPT_ENGINE_SCRIPTS_DIRECTORY + files[i].ToString();
                //printf("\nValidating script:%s\n",path.c_str());
                if (LittleFS.exists(path.c_str()) == false) {
                    GlobalLogger.Info(F("ValidateAllActiveScripts - script file do not exist:"), path.c_str());
                    continue;
                }
                valid = ScriptEngine::Parser::ReadAndParseScriptFile(path.c_str(), nullptr);
                if (valid == false) return false;
                //yield();
            }
            return true;
        }

        bool ValidateScriptFile(const char* fileName)
        {
            if (fileName == nullptr || *fileName == '\0' || strchr(fileName, '/') != nullptr || strstr(fileName, "..") != nullptr) {
                GlobalLogger.Error(F("ValidateScriptFile - not a file name in the scripts folder"));
                return false;
            }
            std::string path = DALHAL_SCRIPT_ENGINE_SCRIPTS_DIRECTORY;
            path += fileName;
            if (LittleFS.exists(path.c_str()) == false) {
                GlobalLogger.Error(F("ValidateScriptFile - script file do not exist:"), path.c_str());
                return false;
            }
            // validate only (no load callback): the stacks of the running scripts are not touched, it only
            // raises the stack size counters, which the next ValidateAndLoadAllActiveScripts starts again from 0
            return ScriptEngine::Parser::ReadAndParseScriptFile(path.c_str(), nullptr);
        }

        bool ValidateScriptText(char* text, const char* name)
        {
            if (text == nullptr || *text == '\0') {
                GlobalLogger.Error(F("ValidateScriptText - the script is empty"));
                return false;
            }
            // validate only, as ValidateScriptFile: the loaded scripts are not touched
            return ScriptEngine::Parser::ParseScriptText(text, name, nullptr);
        }

        bool ValidateAndLoadAllActiveScripts()
        {
            ScriptsToLoad scriptsToLoad; // Automatically loads the scripts list file (or defaults to script.txt) on construction
            if (scriptsToLoad.scriptFileCount == 0) {
                UnloadAllScripts(); // an empty list: no scripts, also none from before
                GlobalLogger.Info(F("No scripts to load."));
                return true;
            }

            const bool wasRunning = ScriptBlocks::running;
            ScriptBlocks::running = false;
            // validation only raises the stack size counters, the stacks of the loaded scripts are not touched
            ScriptEngine::Expressions::CalcStackSizesInit();
            if (ValidateAllActiveScripts(scriptsToLoad) == false) {
                // the scripts loaded before are still whole: they keep running (or stay stopped)
                ScriptBlocks::running = wasRunning;
                if (ScriptBlocks::scriptBlocksCount > 0) {
                    GlobalLogger.Error(F("ValidateAllActiveScripts fail! the scripts loaded before are kept"));
                } else {
                    GlobalLogger.Error(F("ValidateAllActiveScripts fail!"));
                }
                return false;
            }
            
            ScriptEngine::Expressions::InitStacks();
            if (ScriptBlocks::LoadAllActiveScripts(scriptsToLoad) == false) {
                GlobalLogger.Error(F("(SERIOUS ERROR) (SERIOUS ERROR) (SERIOUS ERROR) (SERIOUS ERROR) (SERIOUS ERROR) (SERIOUS ERROR) - could not load scripts!"));
                return false;
            }
            ScriptBlocks::running = true;
            return true;
        }

        void UnloadAllScripts()
        {
            ScriptBlocks::UnloadAll();
        }
    }
}