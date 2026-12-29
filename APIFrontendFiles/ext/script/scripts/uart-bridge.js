// UART_BRIDGE test: the WebSocket ws://<device>/uart/<uid>
// binary frames are the raw UART data both ways, text frames are commands (status, baud <n>, discard, help)
const uid = 'ser'; // the uid of your UART_BRIDGE

const s = api.ws('/uart/' + uid);
s.onClose(() => log('closed by the device (wrong uid, "ws": false or maxClients reached?)'));
await s.ready;
log('connected');

log('status:', await s.command('status'));

// what the UART receives (e.g. with rx and tx connected together: the echo of what is sent)
s.onBinary((b) => log('rx', b.length, 'bytes:', hex(b), JSON.stringify(text(b))));

s.send('hello from DALHAL\r\n');      // text as bytes
s.send([0x01, 0x03, 0x00, 0x00]);     // raw bytes

await sleep(2000);
log('status:', await s.command('status'));
// the socket stays open (Stop closes it): keep watching the UART
