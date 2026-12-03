/* Zeal Engine Scene Collab browser WebRTC transport (PeerJS bundled separately under MIT). */
(async () => {
  'use strict';
  const token = new URLSearchParams(location.search).get('token') || '';
  const query = '?token=' + encodeURIComponent(token);
  const cfg = await (await fetch('/config' + query)).json();
  const s = cfg.settings;

  let state = 'opening', message = '', closing = false, peer, connection, retryTimer, active = 0, lastSeen = Date.now();
  const status = document.querySelector('#status');
  const detail = document.querySelector('#detail');

  const report = async () => {
    try {
      const response = await fetch('/report' + query, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ status: state, error: message })
      });
      if (response.ok) lastSeen = Date.now();
    } catch {
      if (Date.now() - lastSeen > 10000) {
        closing = true;
        peer?.destroy();
        clearInterval(heartbeat);
        state = 'closed';
        status.textContent = 'Zeal Engine session ended / Sesión de Zeal Engine finalizada';
      }
    }
  };

  const update = (value, error = '') => {
    state = value;
    message = String(error).slice(0, 1000);
    status.className = value === 'error' ? 'error' : '';
    status.textContent = ({
      opening: 'Connecting… / Conectando…',
      ready: 'Session ready — share code / Sesión lista — comparte el código',
      connected: 'Connected to Zeal Engine / Conectado con Zeal Engine',
      reconnecting: 'Reconnecting… / Reconectando…',
      error: 'Connection problem / Problema de conexión',
      closed: 'Session closed / Sesión cerrada'
    })[value] || value;
    if (error) detail.textContent = message;
    void report();
  };

  const heartbeat = setInterval(report, 2000);
  document.querySelector('#code').textContent = cfg.host ? cfg.code : '';
  const copy = document.querySelector('#copy');
  copy.hidden = !cfg.host;
  copy.onclick = () => navigator.clipboard.writeText(cfg.code).then(() => {
    copy.textContent = 'Copied / Copiado';
  });

  const iceServers = [];
  if (s.stunUrl) iceServers.push({ urls: s.stunUrl });
  if (s.turnUrl) {
    iceServers.push({
      urls: s.turnUrl.split(',').map(x => x.trim()).filter(Boolean),
      username: s.turnUsername,
      credential: s.turnCredential
    });
  }

  peer = new Peer(cfg.peerId, {
    host: s.signalingHost,
    port: s.signalingPort,
    path: s.signalingPath,
    secure: s.secure,
    config: { iceServers, iceTransportPolicy: s.relayOnly ? 'relay' : 'all' }
  });

  const connect = () => {
    if (closing || !peer.open || connection?.open) return;
    try {
      connection = peer.connect(cfg.targetId, { serialization: 'raw', reliable: true });
      attach(connection);
    } catch (e) {
      update('error', e.message);
    }
  };

  const scheduleConnect = () => {
    if (cfg.host || closing) return;
    clearTimeout(retryTimer);
    retryTimer = setTimeout(connect, 1500);
  };

  // Binary packet 0 carries raw TCP stream bytes; packet 1 returns a flow-control credit.
  function attach(c) {
    let ws, ended = false, peerQueue = [], nativeQueue = [], peerBytes = 0, nativeBytes = 0;
    let peerBusy = false, nativeBusy = false, localOpen = false;
    const ack = new Uint8Array([1]).buffer;

    const end = () => {
      if (ended) return;
      ended = true;
      active = Math.max(0, active - (localOpen ? 1 : 0));
      try { ws?.close(); } catch {}
      try { c.close(); } catch {}
      if (!closing) {
        update(cfg.host ? 'ready' : 'reconnecting');
        scheduleConnect();
      }
    };

    const fail = e => {
      if (!closing) detail.textContent = String(e);
      end();
    };

    async function flushPeer() {
      if (peerBusy) return;
      peerBusy = true;
      try {
        while (peerQueue.length && !ended) {
          if (ended || !c.open || c.dataChannel.bufferedAmount > 262144) break;
          const packet = peerQueue.shift();
          peerBytes -= packet.byteLength;
          c.send(packet);
        }
      } catch (e) { fail(e); }
      finally { peerBusy = false; }
    }

    async function flushNative() {
      if (nativeBusy) return;
      nativeBusy = true;
      try {
        while (nativeQueue.length && !ended) {
          if (ended || !ws || ws.readyState !== 1 || ws.bufferedAmount > 262144) break;
          const packet = nativeQueue.shift();
          nativeBytes -= packet.byteLength;
          ws.send(packet);
        }
      } catch (e) { fail(e); }
      finally { nativeBusy = false; }
    }

    c.on('open', () => {
      c.dataChannel.bufferedAmountLowThreshold = 65536;
      c.dataChannel.addEventListener('bufferedamountlow', () => void flushPeer());
      if (!cfg.host && c !== connection) { end(); return; }
      ws = new WebSocket('ws://' + location.host + '/tunnel' + query);
      ws.binaryType = 'arraybuffer';
      ws.onopen = () => { localOpen = true; active++; update('connected'); void flushNative(); };
      ws.onmessage = e => {
        const bytes = new Uint8Array(e.data);
        if (bytes[0] === 0) {
          peerQueue.push(e.data);
          peerBytes += bytes.length;
          if (peerBytes > 1048576) { fail('Peer connection is too slow'); return; }
          void flushPeer();
        } else if (bytes.length === 1 && bytes[0] === 1) {
          peerQueue.push(ack);
          peerBytes++;
          void flushPeer();
        } else {
          fail('Invalid local packet');
        }
        void flushNative();
      };
      ws.onclose = end;
      ws.onerror = () => fail('Zeal Engine bridge disconnected');
    });

    c.on('data', data => {
      if (!(data instanceof ArrayBuffer)) { fail('Incompatible connection data'); return; }
      const bytes = new Uint8Array(data);
      if (bytes.length > 12289 || bytes.length < 1 || bytes[0] > 1 || (bytes[0] === 1 && bytes.length !== 1)) {
        fail('Invalid peer packet');
        return;
      }
      nativeQueue.push(data);
      nativeBytes += bytes.length;
      if (nativeBytes > 1048576) { fail('Zeal Engine is not receiving data'); return; }
      void flushNative();
    });

    c.on('close', end);
    c.on('error', fail);
  }

  peer.on('open', () => {
    update(cfg.host ? 'ready' : 'opening');
    if (!cfg.host) connect();
  });

  peer.on('connection', c => {
    if (!cfg.host) { c.close(); return; }
    if (active >= 32) { c.close(); return; }
    attach(c);
  });

  peer.on('disconnected', () => {
    if (closing) return;
    update('reconnecting');
    setTimeout(() => {
      if (!closing && peer.disconnected) {
        try { peer.reconnect(); } catch (e) { update('error', e.message); }
      }
    }, 1500);
  });

  peer.on('error', e => {
    const help = e.type === 'peer-unavailable'
      ? 'Host not found. Check the full code and keep the host helper tab open. / Comprueba el código y la pestaña del anfitrión.'
      : e.type === 'unavailable-id'
      ? 'This code is already open in another tab. Close duplicates. / Cierra pestañas duplicadas.'
      : e.message;
    if (e.type === 'peer-unavailable') { update('reconnecting', help); scheduleConnect(); }
    else update('error', help);
  });

  window.addEventListener('beforeunload', () => {
    closing = true;
    clearInterval(heartbeat);
    peer.destroy();
    navigator.sendBeacon('/report' + query, JSON.stringify({
      status: 'closed',
      error: 'Browser helper closed. / Se ha cerrado la pestaña auxiliar.'
    }));
  });
})().catch(e => {
  document.querySelector('#status').textContent = String(e);
  document.querySelector('#status').className = 'error';
});
