# Extension zips

The zips here are the GUI extensions, ready to install: open the **Extensions** tab of the DALHAL GUI, drop a zip
on it (or *choose zip…*), *install* and reload the page.

Do not edit them: they are generated.

- The sources are in [`APIFrontendFiles/ext/<name>/`](../APIFrontendFiles/ext/), next to the GUI files but not built
  into the firmware.
- `python tools/pack_fs_zips.py` packs each source folder into `APIextensions/<name>.zip` (sorted entries and a fixed
  time stamp, so a zip only changes when its files do). A zip whose source folder is gone is removed; nothing
  else in this folder is touched.
- How an extension is written and what it may use: [docs/EXTENSIONS.md](../docs/EXTENSIONS.md).
