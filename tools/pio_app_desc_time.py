# The build date/time in the app description (esp_app_desc_t: what System Info shows for the recovery, and the
# recovery shows for DALHAL) is __DATE__/__TIME__ of ESP-IDF's esp_app_desc.c. That file is only compiled again
# when its component is rebuilt, so the date stayed at the first build. This pre: script removes its object file,
# so it is compiled (and the app linked) on every build.
Import("env")

import os

obj = os.path.join(env.subst("$BUILD_DIR"), "esp_app_format", "esp_app_desc.c.o")
if os.path.isfile(obj):
    os.remove(obj)
