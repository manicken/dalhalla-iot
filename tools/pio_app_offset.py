# Upload offset of the app for ESP-IDF envs with the recovery updater layout (post-script).
# The espidf builder sets ESP32_APP_OFFSET to the default boot partition of the table, which is "factory" (the
# updater at 0x10000) when there is one, and it ignores board_upload.offset_address. Without this a serial upload
# of DALHAL would overwrite the updater. custom_app_offset = 0xD0000 in the env sets the app partition instead.
Import("env")

offset = env.GetProjectOption("custom_app_offset", "")
if offset:
    env.Replace(ESP32_APP_OFFSET=offset)
    print("app upload offset: %s" % env.subst("$ESP32_APP_OFFSET"))
    # what a serial upload writes (offset image), to see that the updater at 0x10000 is not among them
    images = ["%s %s" % (o, env.subst(f).split("\\")[-1].split("/")[-1]) for o, f in env.get("FLASH_EXTRA_IMAGES", [])]
    images.append("%s firmware.bin" % env.subst("$ESP32_APP_OFFSET"))
    print("serial upload writes: " + ", ".join(images))
