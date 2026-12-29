// the DALHAL API from a script: device info, the running devices, a value, a WebSocket of its own
const info = await api.cmd('system/info');
log('device', info.build.env, info.build.version, 'mac', info.mac);

const devices = await api.devices();
log(devices.length, 'devices:', devices.map((d) => `${d.type}:${d.uid}`).join(', '));

// a value (change the uid to one of yours), errors such as DataNotReady are thrown
try { log('value of led:', await api.read('led')); } catch (e) { log('read failed:', e.message); }

// the WebSocket of the GUI itself, as an own connection (any ws path works the same, e.g. /uart/<uid>)
const ws = api.ws('/ws');
await ws.ready;
log('own /ws connection open, the first text frame:', await ws.command('system/ver'));
ws.close();

// the device log while the script runs (Stop ends it)
api.onLog((e) => log('log', e.level, e.source || '', e.msg));
await sleep(3000);
log('3 s of log done');
