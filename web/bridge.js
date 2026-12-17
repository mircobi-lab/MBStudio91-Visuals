#!/usr/bin/env node
/*  MBVX bridge — collega MBVX (nel browser) a ciò che il browser da solo non può raggiungere.
    Nessuna dipendenza: basta Node.js 18 o più recente.   Avvio:  node bridge.js

    - http://localhost:17001/          serve mbvx.html da questa cartella (pagina "sicura": il microfono funziona)
    - /link   (Server-Sent Events)     Ableton Link tramite Carabiner (TCP 127.0.0.1:17000)
    - /dmx    (WebSocket)              Art-Net (UDP 6454) e sACN / E1.31 (UDP 5568) verso LED wall, barre, fari,
                                       QLC+ o qualsiasi nodo DMX; OSC (UDP) per QLC+, Resolume, ecc.
    - /mcp    (MCP, Streamable HTTP)   server MCP: Claude (Desktop o Code) comanda MBVX. Le richieste vanno alla
                                       pagina aperta tramite il WebSocket /ctl. Vedi anche mbvx-mcp.js (stdio).

    Opzioni:  --port 17001   --carabiner 17000   --bind 0.0.0.0 (per usarlo da un altro computer della rete)  */
'use strict';
const http = require('http'), net = require('net'), dgram = require('dgram'), crypto = require('crypto'),
      fs = require('fs'), path = require('path'), os = require('os');

const arg = (name, def) => { const i = process.argv.indexOf('--' + name); return i > 0 ? process.argv[i + 1] : def; };
const PORT = +arg('port', 17001), CARABINER = +arg('carabiner', 17000), BIND = arg('bind', '127.0.0.1');
const ROOT = __dirname;
const VERSION = '2.1';

/* ------------------------------------------------------------------ pacchetti */
const ARTNET_ID = Buffer.from('Art-Net\0', 'ascii');
let artSeq = 1;
function artDmx(universe, data) {                 // ArtDmx: ID, OpCode 0x5000 (LE), ProtVer 14, Seq, Physical, SubUni, Net, Length (BE), dati
  let len = Math.min(512, data.length); if (len & 1) len++; if (len < 2) len = 2;
  const b = Buffer.alloc(18 + len);
  ARTNET_ID.copy(b, 0); b.writeUInt16LE(0x5000, 8); b[10] = 0; b[11] = 14;
  b[12] = artSeq; b[13] = 0; b[14] = universe & 0xff; b[15] = (universe >> 8) & 0x7f; b.writeUInt16BE(len, 16);
  Buffer.from(data.buffer, data.byteOffset, Math.min(len, data.length)).copy(b, 18);
  return b;
}
const ACN_ID = Buffer.from([0x41, 0x53, 0x43, 0x2d, 0x45, 0x31, 0x2e, 0x31, 0x37, 0x00, 0x00, 0x00]);
const CID = crypto.randomBytes(16);
const sacnSeq = new Map();
function sacnDmx(universe, data) {                // ANSI E1.31: root layer, framing layer, DMP layer, 512 canali
  const b = Buffer.alloc(638);
  b.writeUInt16BE(0x0010, 0); b.writeUInt16BE(0, 2); ACN_ID.copy(b, 4);
  b.writeUInt16BE(0x7000 | (638 - 16), 16); b.writeUInt32BE(0x00000004, 18); CID.copy(b, 22);
  b.writeUInt16BE(0x7000 | (638 - 38), 38); b.writeUInt32BE(0x00000002, 40);
  b.write('MBVX', 44, 'ascii'); b[108] = 100; b.writeUInt16BE(0, 109);
  const s = ((sacnSeq.get(universe) || 0) + 1) & 0xff; sacnSeq.set(universe, s); b[111] = s; b[112] = 0;
  b.writeUInt16BE(universe, 113);
  b.writeUInt16BE(0x7000 | (638 - 115), 115); b[117] = 0x02; b[118] = 0xa1; b.writeUInt16BE(0, 119); b.writeUInt16BE(1, 121);
  b.writeUInt16BE(513, 123); b[125] = 0;
  Buffer.from(data.buffer, data.byteOffset, Math.min(512, data.length)).copy(b, 126);
  return b;
}
function oscMessage(addr, type, value) {          // OSC 1.0: indirizzo, type tag, argomento (float32 / int32 big endian)
  const pad = s => { const b = Buffer.from(s + '\0', 'ascii'); return Buffer.concat([b, Buffer.alloc((4 - (b.length % 4)) % 4)]); };
  const v = Buffer.alloc(4); if (type === 'i') v.writeInt32BE(value | 0, 0); else v.writeFloatBE(+value, 0);
  return Buffer.concat([pad(addr), pad(',' + (type === 'i' ? 'i' : 'f')), v]);
}

/* ------------------------------------------------------------------ uscita UDP */
const udp = dgram.createSocket({ type: 'udp4', reuseAddr: true });
udp.on('error', e => console.error('UDP:', e.message));
udp.bind(() => { try { udp.setBroadcast(true); udp.setMulticastTTL(4); } catch (e) {} });
const out = { artnetIp: '127.0.0.1', sacnIp: '', oscHost: '127.0.0.1', oscPort: 7700 };
const stats = { packets: 0, bytes: 0, universes: new Set(), t: Date.now() };
function send(buf, port, host) { udp.send(buf, port, host, err => { if (err) stats.err = err.message; }); stats.packets++; stats.bytes += buf.length; }

function handleDmxFrame(buf) {                    // [proto u8][universe u16 BE][len u16 BE][dati]... ripetuto
  let o = 0; let any = false;
  while (o + 5 <= buf.length) {
    const proto = buf[o], uni = buf.readUInt16BE(o + 1), len = buf.readUInt16BE(o + 3); o += 5;
    const data = buf.subarray(o, o + len); o += len;
    if (proto === 1) send(artDmx(uni, data), 6454, out.artnetIp);
    else if (proto === 2) send(sacnDmx(uni, data), 5568, out.sacnIp || `239.255.${(uni >> 8) & 0xff}.${uni & 0xff}`);
    stats.universes.add((proto === 1 ? 'A' : 'S') + uni); any = true;
  }
  if (any) artSeq = artSeq >= 255 ? 1 : artSeq + 1;
}

/* ------------------------------------------------------------------ WebSocket minimo (RFC 6455) */
function wsAccept(req, socket) {
  const key = req.headers['sec-websocket-key'];
  if (!key) { socket.destroy(); return null; }
  const acc = crypto.createHash('sha1').update(key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64');
  socket.write('HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ' + acc + '\r\n\r\n');
  socket.setNoDelay(true);
  return socket;
}
function wsSend(socket, text) {
  const p = Buffer.from(text); let h;
  if (p.length < 126) h = Buffer.from([0x81, p.length]);
  else if (p.length < 65536) { h = Buffer.alloc(4); h[0] = 0x81; h[1] = 126; h.writeUInt16BE(p.length, 2); }
  else { h = Buffer.alloc(10); h[0] = 0x81; h[1] = 127; h.writeBigUInt64BE(BigInt(p.length), 2); }   // shader lunghi
  try { socket.write(Buffer.concat([h, p])); } catch (e) {}
}
function wsReader(socket, onMessage) {
  let acc = Buffer.alloc(0), frag = [], fragOp = 0;
  socket.on('data', chunk => {
    acc = Buffer.concat([acc, chunk]);
    for (;;) {
      if (acc.length < 2) return;
      const fin = acc[0] & 0x80, op = acc[0] & 0x0f, masked = acc[1] & 0x80;
      let len = acc[1] & 0x7f, o = 2;
      if (len === 126) { if (acc.length < 4) return; len = acc.readUInt16BE(2); o = 4; }
      else if (len === 127) { if (acc.length < 10) return; len = Number(acc.readBigUInt64BE(2)); o = 10; }
      const mo = o; if (masked) o += 4;
      if (acc.length < o + len) return;
      const payload = Buffer.from(acc.subarray(o, o + len));
      if (masked) for (let i = 0; i < len; i++) payload[i] ^= acc[mo + (i & 3)];
      acc = acc.subarray(o + len);
      if (op === 0x8) { try { socket.end(Buffer.from([0x88, 0])); } catch (e) {} return; }
      if (op === 0x9) { try { socket.write(Buffer.concat([Buffer.from([0x8a, payload.length]), payload])); } catch (e) {} continue; }
      if (op === 0xa) continue;
      if (op !== 0) { fragOp = op; frag = [payload]; } else frag.push(payload);
      if (fin) { const msg = Buffer.concat(frag); frag = []; onMessage(fragOp === 1 ? msg.toString('utf8') : msg); }
    }
  });
}

/* ------------------------------------------------------------------ Ableton Link via Carabiner */
const linkClients = new Set();
let carabiner = null, carabinerOk = false, lastStatus = null;
function connectCarabiner() {
  if (carabiner) return;
  const s = net.connect(CARABINER, '127.0.0.1');
  carabiner = s; let buf = '';
  s.on('connect', () => { carabinerOk = true; console.log('Carabiner collegato sulla porta', CARABINER); });
  s.on('data', d => {
    buf += d.toString();
    let m;
    while ((m = buf.match(/status \{([^}]*)\}/))) {
      buf = buf.slice(m.index + m[0].length);
      const f = {}; m[1].replace(/:(\w+)\s+([-\d.]+)/g, (_, k, v) => { f[k] = +v; });
      lastStatus = { type: 'status', peers: f.peers | 0, bpm: f.bpm, beat: f.beat, start: f.start };
      const line = 'data: ' + JSON.stringify(lastStatus) + '\n\n';
      linkClients.forEach(r => r.write(line));
    }
    if (buf.length > 4096) buf = '';
  });
  const drop = () => { carabiner = null; carabinerOk = false; setTimeout(() => linkClients.size && connectCarabiner(), 1000); };
  s.on('error', drop); s.on('close', drop);
}
setInterval(() => {
  if (!linkClients.size) return;
  if (!carabiner) connectCarabiner();
  if (carabinerOk) carabiner.write('status\n');
  else linkClients.forEach(r => r.write('data: {"carabiner":false}\n\n'));
}, 100);


/* ------------------------------------------------------------------ controllo remoto: MCP → pagina MBVX
   Il bridge non conosce MBVX: passa la chiamata dello strumento alla pagina collegata a /ctl e restituisce
   la risposta. Accetta solo richieste da questo computer (o dalla pagina servita dal bridge stesso). */
const ctlPages = new Set();
let ctlLast = null, ctlSeq = 0;
const ctlWait = new Map();
function originOk(req) {
  const o = req.headers.origin;
  if (!o || o === 'null') return true;                   // client a riga di comando, pagina aperta da file
  try {
    const u = new URL(o), h = u.hostname;
    if (h === 'localhost' || h === '127.0.0.1' || h === '[::1]' || h === '::1') return true;
    return !!req.headers.host && u.host === req.headers.host;   // pagina servita da questo bridge (anche in rete)
  } catch (e) { return false; }
}
function pageCall(tool, args, ms = 8000) {
  return new Promise((resolve, reject) => {
    const ws = ctlLast && ctlPages.has(ctlLast) ? ctlLast : [...ctlPages].pop();
    if (!ws) { reject(new Error(`MBVX non è collegato. Apri http://localhost:${PORT} (oppure mbvx.html con "Collega Claude" nella barra comandi) e riprova.`)); return; }
    const id = ++ctlSeq;
    const t = setTimeout(() => { ctlWait.delete(id); reject(new Error('MBVX non ha risposto in tempo (la pagina è in background o bloccata?)')); }, ms);
    ctlWait.set(id, { resolve, reject, t });
    wsSend(ws, JSON.stringify({ type: 'call', id, tool, args }));
  });
}
const MCP_LEGACY = ['2025-11-25', '2025-06-18', '2025-03-26', '2024-11-05'];
const MCP_MODERN = ['2026-07-28'];
const MCP_INFO = { name: 'mbvx', title: 'MBVX visual mixer', version: VERSION };
const MCP_HINT = 'Controlla MBVX, il visual mixer a due deck di MBStudio91 che gira nel browser. Prima chiama mbvx_stato o mbvx_elenchi '
  + 'per sapere preset, effetti e controlli disponibili. Per i cambi veloci usa mbvx_comando con frasi in italiano. I cambi di preset sfumano '
  + 'sul deck che non si vede, quindi lo schermo non va mai al nero. Con mbvx_shader puoi scrivere un preset nuovo in GLSL (stile Shadertoy: '
  + 'mainImage, iTime, iResolution, più iBass, iMid, iHigh, iLevel, iBeat, iPhase, iBar, iBPM, iParam1, iParam2).';
const S = (props, req) => ({ type: 'object', properties: props, required: req || [] });
const MCP_TOOLS = [
  { name: 'mbvx_stato', title: 'Stato di MBVX', description: 'BPM, deck A e B (preset e parametri), crossfader, effetti del mix, rete effetti e scaletta in questo momento.',
    inputSchema: S({}), annotations: { readOnlyHint: true }, page: 'stato' },
  { name: 'mbvx_elenchi', title: 'Preset, effetti e comandi', description: 'Elenco dei preset caricabili, dei tipi di nodo della rete effetti, delle palette, dei controlli (data-ctl) e degli esempi di comando.',
    inputSchema: S({}), annotations: { readOnlyHint: true }, page: 'elenchi' },
  { name: 'mbvx_comando', title: 'Comando in italiano', description: 'Esegue uno o più comandi della barra comandi, separati da virgola. Esempi: "tunnel", "a plasma, b frattale julia", "palette ambra, strobo sul 4", "scia 40%, fx eco 60%", "vai a b", "bpm 128", "scena 3", "scaletta play". Restituisce cosa è stato fatto e cosa no.',
    inputSchema: S({ testo: { type: 'string', description: 'I comandi, in italiano' } }, ['testo']), page: 'comando' },
  { name: 'mbvx_preset', title: 'Carica un preset', description: 'Carica un preset su un deck. Senza deck lo carica su quello che non si vede e sfuma il crossfader (consigliato dal vivo).',
    inputSchema: S({ nome: { type: 'string', description: 'Nome del preset (basta una parte, es. "julia")' }, deck: { type: 'string', enum: ['A', 'B'], description: 'Deck; se manca, quello nascosto' }, sfuma: { type: 'boolean', description: 'Sfuma verso il deck (solo senza deck), predefinito sì' } }, ['nome']), page: 'preset' },
  { name: 'mbvx_controllo', title: 'Imposta un controllo', description: 'Imposta un controllo per nome, come il MIDI: es. mix.feedback 0.4, mix.hue 120, mix.xf 1, d0.p1 0.3, d1.speed 2, mix.mode "Somma", mix.palette 7, mix.strobe true. I cursori accettano anche "40%". Elenco in mbvx_elenchi.',
    inputSchema: S({ nome: { type: 'string', description: 'Nome del controllo (data-ctl)' }, valore: { type: ['number', 'string', 'boolean'], description: 'Valore; per i pulsanti senza valore equivale a un clic' } }, ['nome']), page: 'controllo' },
  { name: 'mbvx_rete', title: 'Imposta la rete effetti', description: 'Sostituisce la catena di effetti dopo il mix, in ordine. Tipi: eco, sfocatura, bagliore, rgb, glitch, onda, contorni, poster, crt, pixel, quattro, gira. Elenco vuoto = rete svuotata.',
    inputSchema: S({ nodi: { type: 'array', items: S({ tipo: { type: 'string' }, quantita: { type: 'number', minimum: 0, maximum: 1 }, param: { type: 'number', minimum: 0, maximum: 1 }, modula: { type: 'string', enum: ['none', 'beat', 'bass', 'mid', 'high', 'level'] }, acceso: { type: 'boolean' } }, ['tipo']) } }, ['nodi']), page: 'rete' },
  { name: 'mbvx_scaletta', title: 'Scaletta', description: 'Gestisce la scaletta di scene a battute. azione: imposta (con scene), play, stop, avanti, vai (con indice da 1), cattura (scena da ciò che si vede).',
    inputSchema: S({ azione: { type: 'string', enum: ['imposta', 'play', 'stop', 'avanti', 'vai', 'cattura'] }, indice: { type: 'integer', minimum: 1 }, nome: { type: 'string' }, loop: { type: 'boolean' }, avvia: { type: 'boolean' },
      scene: { type: 'array', items: S({ nome: { type: 'string' }, preset: { type: 'string' }, battute: { type: 'integer', enum: [1, 2, 4, 8, 16, 32, 64] }, passaggio: { type: 'string', enum: ['cut', 'b1', 'b4', 'b8', 'b16'] }, palette: { type: ['string', 'integer'] }, param1: { type: 'number' }, param2: { type: 'number' }, velocita: { type: 'number' }, reattivita: { type: 'number' }, tinta: { type: 'number' }, caleido: { type: 'number' }, scia: { type: 'number' }, zoom: { type: 'number' }, specchio: { type: 'boolean' }, rete: { type: 'array', items: { type: 'object' } } }, ['preset']) } }, ['azione']), page: 'scaletta' },
  { name: 'mbvx_shader', title: 'Scrivi uno shader', description: 'Compila un fragment shader GLSL ES 3.00 (stile Shadertoy, funzione mainImage) su un deck. Se non compila il deck resta com\'era e ricevi l\'errore con la riga. Con nome lo salva nei preset dell\'utente.',
    inputSchema: S({ codice: { type: 'string' }, deck: { type: 'string', enum: ['A', 'B'] }, nome: { type: 'string' }, sfuma: { type: 'boolean', description: 'Dopo la compilazione sfuma verso questo deck' } }, ['codice']), page: 'shader' }
];
function mcpReply(res, status, body) {
  const txt = body == null ? '' : JSON.stringify(body);
  res.writeHead(status, body == null ? {} : { 'Content-Type': 'application/json', 'Cache-Control': 'no-cache' });
  res.end(txt);
}
async function mcpHandle(req, res) {
  if (!originOk(req)) { mcpReply(res, 403, { jsonrpc: '2.0', error: { code: -32600, message: 'Origin non consentito' } }); return; }
  if (req.method !== 'POST') { res.writeHead(405, { Allow: 'POST' }); res.end(); return; }
  let raw = '';
  for await (const c of req) { raw += c; if (raw.length > 1e6) { mcpReply(res, 413, null); return; } }
  let m; try { m = JSON.parse(raw); } catch (e) { mcpReply(res, 400, { jsonrpc: '2.0', error: { code: -32700, message: 'JSON non valido' } }); return; }
  if (!m || typeof m !== 'object' || Array.isArray(m) || m.jsonrpc !== '2.0') { mcpReply(res, 400, { jsonrpc: '2.0', error: { code: -32600, message: 'richiesta non valida' } }); return; }
  if (m.id === undefined) { mcpReply(res, 202, null); return; }          // notifiche: accettate, niente da rispondere
  const id = m.id, params = m.params || {};
  const meta = params._meta || {}, want = meta['io.modelcontextprotocol/protocolVersion'];
  const modern = typeof want === 'string';
  const hdr = req.headers['mcp-protocol-version'];
  const err = (status, code, message, data) => mcpReply(res, status, { jsonrpc: '2.0', id, error: data ? { code, message, data } : { code, message } });
  const ok = result => mcpReply(res, 200, { jsonrpc: '2.0', id, result: modern ? { resultType: 'complete', ...result } : result });
  if (modern) {
    if (!MCP_MODERN.includes(want)) return err(400, -32022, 'Unsupported protocol version', { supported: MCP_MODERN.concat(MCP_LEGACY), requested: want });
    if (hdr && hdr !== want) return err(400, -32020, `Header mismatch: MCP-Protocol-Version ${hdr} non corrisponde a ${want}`);
    const hm = req.headers['mcp-method'];
    if (hm && hm !== m.method) return err(400, -32020, `Header mismatch: Mcp-Method ${hm} non corrisponde a ${m.method}`);
  }
  try {
    switch (m.method) {
      case 'initialize': {
        const v = MCP_LEGACY.includes(params.protocolVersion) ? params.protocolVersion : MCP_LEGACY[0];
        return ok({ protocolVersion: v, capabilities: { tools: {} }, serverInfo: MCP_INFO, instructions: MCP_HINT });
      }
      case 'server/discover':
        return ok({ supportedVersions: MCP_MODERN.concat(MCP_LEGACY), capabilities: { tools: {} }, _meta: { 'io.modelcontextprotocol/serverInfo': MCP_INFO }, instructions: MCP_HINT });
      case 'ping': return ok({});
      case 'tools/list': return ok({ tools: MCP_TOOLS.map(({ page, ...t }) => t) });
      case 'tools/call': {
        const t = MCP_TOOLS.find(x => x.name === params.name);
        if (!t) return err(modern ? 404 : 200, -32602, 'Strumento sconosciuto: ' + params.name);
        let r;
        try { r = await pageCall(t.page, params.arguments || {}, t.page === 'shader' ? 20000 : 8000); }
        catch (e) { return ok({ content: [{ type: 'text', text: e.message }], isError: true }); }
        const text = (r.text || '') + (r.data ? '\n' + JSON.stringify(r.data, null, 1) : '');
        return ok({ content: [{ type: 'text', text: text || (r.ok ? 'fatto' : 'errore') }], isError: !r.ok, ...(r.data ? { structuredContent: r.data } : {}) });
      }
      default: return err(modern ? 404 : 200, -32601, 'Method not found: ' + m.method);
    }
  } catch (e) { return err(500, -32603, e.message); }
}

/* ------------------------------------------------------------------ server HTTP */
const TYPES = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.json': 'application/json', '.png': 'image/png', '.css': 'text/css' };
const server = http.createServer((req, res) => {
  const url = new URL(req.url, 'http://x');
  if (url.pathname === '/link') {
    res.writeHead(200, { 'Content-Type': 'text/event-stream', 'Cache-Control': 'no-cache', 'Access-Control-Allow-Origin': '*', Connection: 'keep-alive' });
    res.write('retry: 1000\n\n');
    linkClients.add(res); connectCarabiner();
    req.on('close', () => linkClients.delete(res));
    return;
  }
  if (url.pathname === '/mcp') { mcpHandle(req, res).catch(e => { try { mcpReply(res, 500, null); } catch (x) {} }); return; }
  if (url.pathname === '/status') {
    res.writeHead(200, { 'Content-Type': 'application/json', 'Access-Control-Allow-Origin': '*' });
    res.end(JSON.stringify({ app: 'MBVX bridge', version: VERSION, carabiner: carabinerOk, out, pagine: ctlPages.size }));
    return;
  }
  let file = url.pathname === '/' ? '/mbvx.html' : decodeURIComponent(url.pathname);
  file = path.join(ROOT, path.normalize(file).replace(/^(\.\.[/\\])+/, ''));
  if (!file.startsWith(ROOT) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) { res.writeHead(404); res.end('Non trovato'); return; }
  res.writeHead(200, { 'Content-Type': TYPES[path.extname(file)] || 'application/octet-stream', 'Cache-Control': 'no-cache' });
  fs.createReadStream(file).pipe(res);
});
server.on('upgrade', (req, socket) => {
  if (req.url.startsWith('/ctl')) {                        // la pagina MBVX riceve da qui i comandi di Claude
    if (!originOk(req) || !wsAccept(req, socket)) { socket.destroy(); return; }
    ctlPages.add(socket); ctlLast = socket;
    console.log('MBVX collegato al controllo remoto (MCP su http://localhost:' + PORT + '/mcp)');
    wsReader(socket, msg => {
      if (typeof msg !== 'string') return;
      let m; try { m = JSON.parse(msg); } catch (e) { return; }
      if (m.type === 'hello') ctlLast = socket;
      if (m.type === 'result' && ctlWait.has(m.id)) { const w = ctlWait.get(m.id); ctlWait.delete(m.id); clearTimeout(w.t); w.resolve(m); }
    });
    const bye = () => { ctlPages.delete(socket); if (ctlLast === socket) ctlLast = null; };
    socket.on('close', bye); socket.on('error', bye);
    return;
  }
  if (!req.url.startsWith('/dmx')) { socket.destroy(); return; }
  if (!wsAccept(req, socket)) return;
  console.log('MBVX collegato all\'uscita luci');
  wsSend(socket, JSON.stringify({ type: 'hello', version: VERSION }));
  const timer = setInterval(() => {
    const dt = (Date.now() - stats.t) / 1000;
    wsSend(socket, JSON.stringify({ type: 'stats', pps: Math.round(stats.packets / dt), kbps: Math.round(stats.bytes / dt / 1024), universes: stats.universes.size, err: stats.err || null }));
    stats.packets = 0; stats.bytes = 0; stats.universes.clear(); stats.t = Date.now(); stats.err = null;
  }, 1000);
  wsReader(socket, msg => {
    if (typeof msg === 'string') {
      let m; try { m = JSON.parse(msg); } catch (e) { return; }
      if (m.type === 'cfg') {
        if (typeof m.artnetIp === 'string' && m.artnetIp) out.artnetIp = m.artnetIp;
        if (typeof m.sacnIp === 'string') out.sacnIp = m.sacnIp;
        if (typeof m.oscHost === 'string' && m.oscHost) out.oscHost = m.oscHost;
        if (m.oscPort) out.oscPort = +m.oscPort;
      } else if (m.type === 'osc' && Array.isArray(m.msgs)) {
        m.msgs.forEach(([a, t, v]) => send(oscMessage(String(a), t, v), out.oscPort, out.oscHost));
      }
    } else handleDmxFrame(msg);
  });
  const end = () => { clearInterval(timer); };
  socket.on('close', end); socket.on('error', end);
});
server.listen(PORT, BIND, () => {
  const ifs = Object.values(os.networkInterfaces()).flat().filter(i => i && i.family === 'IPv4' && !i.internal).map(i => i.address);
  console.log(`MBVX bridge ${VERSION} — apri http://localhost:${PORT}`);
  console.log('Uscita luci: Art-Net UDP 6454, sACN UDP 5568, OSC UDP. Interfacce di rete: ' + (ifs.join(', ') || 'nessuna'));
  console.log('Link: avvia Carabiner (porta ' + CARABINER + ') e premi Link in MBVX.');
  console.log(`Claude: server MCP su http://localhost:${PORT}/mcp (Claude Code: claude mcp add --transport http mbvx http://localhost:${PORT}/mcp)`);
});
