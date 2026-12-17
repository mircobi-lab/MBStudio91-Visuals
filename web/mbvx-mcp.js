#!/usr/bin/env node
/*  mbvx-mcp.js — collega a MBVX i client MCP che lanciano il server da riga di comando (stdio), per esempio
    Claude Desktop. Non fa nulla da solo: gira ogni messaggio a bridge.js (http://127.0.0.1:17001/mcp),
    che deve essere già avviato con MBVX aperto. Nessuna dipendenza, Node.js 18 o più recente.

    Claude Desktop → Impostazioni → Sviluppatore → Modifica configurazione, poi in "mcpServers":
      "mbvx": { "command": "node", "args": ["/percorso/completo/di/mbvx-mcp.js"] }
    Opzione: --url http://127.0.0.1:17001/mcp                                                        */
'use strict';
const i = process.argv.indexOf('--url');
const URL_MCP = i > 0 ? process.argv[i + 1] : 'http://127.0.0.1:17001/mcp';
const out = obj => process.stdout.write(JSON.stringify(obj) + '\n');
let queue = Promise.resolve(), buf = '';

async function forward(line) {
  let m; try { m = JSON.parse(line); } catch (e) { out({ jsonrpc: '2.0', id: null, error: { code: -32700, message: 'JSON non valido' } }); return; }
  const meta = (m.params && m.params._meta) || {};
  const headers = { 'Content-Type': 'application/json', Accept: 'application/json, text/event-stream' };
  const v = meta['io.modelcontextprotocol/protocolVersion'];
  if (v) { headers['MCP-Protocol-Version'] = v; if (m.method) headers['Mcp-Method'] = m.method; }
  try {
    let r;
    for (let k = 0; ; k++) {                                              // bridge appena avviato: riprova un paio di volte
      try { r = await fetch(URL_MCP, { method: 'POST', headers, body: line }); break; }
      catch (e) { if (k >= 2) throw e; await new Promise(res => setTimeout(res, 1000)); }
    }
    const txt = await r.text();
    if (m.id === undefined) return;                                       // notifica: nessuna risposta
    if (txt) { process.stdout.write(txt.trim() + '\n'); return; }
    out({ jsonrpc: '2.0', id: m.id, error: { code: -32603, message: 'risposta vuota dal bridge (HTTP ' + r.status + ')' } });
  } catch (e) {
    if (m.id === undefined) return;
    out({ jsonrpc: '2.0', id: m.id, error: { code: -32603, message: 'bridge.js non raggiungibile su ' + URL_MCP + ': avvialo con "node bridge.js" e apri MBVX.' } });
  }
}
process.stdin.setEncoding('utf8');
process.stdin.on('data', chunk => {
  buf += chunk; let n;
  while ((n = buf.indexOf('\n')) >= 0) {
    const line = buf.slice(0, n).trim(); buf = buf.slice(n + 1);
    if (line) queue = queue.then(() => forward(line));                   // in ordine, una alla volta
  }
});
process.stdin.on('end', () => queue.then(() => process.exit(0)));
