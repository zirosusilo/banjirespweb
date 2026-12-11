import { createSocket } from 'node:dgram';
import { constantEqual } from './security.js';

const REPLY = 'SIAGA-SERVER';

export function createDiscovery(config) {
  const port = config.discoveryPort ?? config.port;
  const request = `SIAGA-DISCOVER:${config.apiKey}`;
  const socket = createSocket({ type: 'udp4', reuseAddr: true });
  let listening = false;
  let reportedError = false;

  socket.on('message', (message, rinfo) => {
    if (message.length !== request.length) return;
    if (!constantEqual(message.toString('utf8'), request)) return;
    socket.send(REPLY, rinfo.port, rinfo.address, () => {});
  });
  socket.on('error', error => {
    if (listening && !reportedError) {
      reportedError = true;
      console.error('Deteksi server UDP bermasalah:', error.message);
    }
  });

  return {
    port,
    listen: () => new Promise((resolve, reject) => {
      if (listening) return resolve();
      const onError = error => {
        socket.off('listening', onListening);
        reject(error);
      };
      const onListening = () => {
        socket.off('error', onError);
        socket.unref();
        listening = true;
        resolve();
      };
      socket.once('error', onError);
      socket.once('listening', onListening);
      socket.bind(port, '0.0.0.0');
    }),
    close: () => new Promise(resolve => {
      if (!listening) return resolve();
      listening = false;
      try { socket.close(() => resolve()); } catch { resolve(); }
    })
  };
}
