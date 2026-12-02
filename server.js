const http = require('http');
const fs = require('fs');
const path = require('path');

const PORT = 3000;

const DEVICE_KEYS = {
  "MC-01": "key-mc01-secret-2026",
  "MC-02": "key-mc02-secret-2026",
  "MC-03": "key-mc03-secret-2026",
  "MC-04": "key-mc04-secret-2026"
};

const machines = {
  "MC-01": {
    machine_id: "MC-01",
    name: "Mesin Produksi 01",
    state: "IDLE",
    reason: null,
    output: 0,
    reject: 0,
    temp_c: 42.0,
    rh_pct: 55.0,
    last_seen: null,
    last_boot_id: null,
    last_seq: 0
  },
  "MC-02": {
    machine_id: "MC-02",
    name: "Mesin Produksi 02",
    state: "RUNNING",
    reason: null,
    output: 120,
    reject: 2,
    temp_c: 48.5,
    rh_pct: 52.0,
    last_seen: Date.now(),
    is_dummy: true
  },
  "MC-03": {
    machine_id: "MC-03",
    name: "Mesin Produksi 03",
    state: "DOWN",
    reason: "OVERHEAT",
    output: 85,
    reject: 5,
    temp_c: 74.2,
    rh_pct: 45.0,
    last_seen: Date.now(),
    is_dummy: true
  },
  "MC-04": {
    machine_id: "MC-04",
    name: "Mesin Produksi 04",
    state: "OFFLINE",
    reason: null,
    output: 64,
    reject: 1,
    temp_c: null,
    rh_pct: null,
    last_seen: null,
    is_offline_demo: true
  }
};

const server = http.createServer((req, res) => {
  res.setHeader('Access-Control-Allow-Origin', '*');
  res.setHeader('Access-Control-Allow-Methods', 'GET, POST, OPTIONS');
  res.setHeader('Access-Control-Allow-Headers', 'Content-Type, X-Device-Key, ngrok-skip-browser-warning');

  if (req.method === 'OPTIONS') {
    res.writeHead(204);
    return res.end();
  }

  // GET /api/machines
  if (req.method === 'GET' && req.url === '/api/machines') {
    const now = Date.now();
    const list = Object.values(machines).map(m => {
      if (m.is_offline_demo) {
        return {
          machine_id: m.machine_id,
          name: m.name,
          status: "OFFLINE",
          reason: null,
          temperature_c: null,
          today_output: m.output,
          today_reject: m.reject,
          last_seen_at: null
        };
      }

      const activeTime = m.is_dummy ? now : m.last_seen;
      const isOffline = Boolean(activeTime && (now - activeTime > 15000));
      const effectiveStatus = isOffline ? "OFFLINE" : m.state;
      const isoTime = activeTime ? new Date(activeTime).toISOString() : null;

      return {
        machine_id: m.machine_id,
        name: m.name,
        status: effectiveStatus,
        reason: m.reason,
        temperature_c: m.temp_c,
        today_output: m.output,
        today_reject: m.reject,
        last_seen_at: isoTime
      };
    });

    res.writeHead(200, { 'Content-Type': 'application/json' });
    return res.end(JSON.stringify(list));
  }

  // POST /api/ingest
  if (req.method === 'POST' && req.url === '/api/ingest') {
    let body = '';
    req.on('data', chunk => { body += chunk.toString(); });
    req.on('end', () => {
      try {
        const data = JSON.parse(body);
        const apiKey = req.headers['x-device-key'];
        const { machine_id, boot_id, seq, state, reason, output_delta, reject_delta, temp_c, rh_pct } = data;

        if (!machine_id || !machines[machine_id]) {
          res.writeHead(404, { 'Content-Type': 'application/json' });
          return res.end(JSON.stringify({ error: "Machine not found" }));
        }
        if (DEVICE_KEYS[machine_id] !== apiKey) {
          res.writeHead(401, { 'Content-Type': 'application/json' });
          return res.end(JSON.stringify({ error: "Invalid Device Key" }));
        }

        const m = machines[machine_id];
        if (m.last_boot_id === boot_id && seq <= m.last_seq) {
          res.writeHead(200, { 'Content-Type': 'application/json' });
          return res.end(JSON.stringify({ status: "duplicate_ignored", seq }));
        }

        m.last_boot_id = boot_id;
        m.last_seq = seq;
        m.state = state || "IDLE";
        m.reason = reason || null;
        m.output += Number(output_delta || 0);
        m.reject += Number(reject_delta || 0);
        if (temp_c !== null && temp_c !== undefined) m.temp_c = temp_c;
        if (rh_pct !== null && rh_pct !== undefined) m.rh_pct = rh_pct;
        m.last_seen = Date.now();

        console.log(`[INGEST] ${machine_id} | state=${m.state} | out=${m.output} | rej=${m.reject} | temp=${m.temp_c}°C`);
        res.writeHead(201, { 'Content-Type': 'application/json' });
        return res.end(JSON.stringify({ status: "ok", machine: m }));
      } catch (err) {
        res.writeHead(400, { 'Content-Type': 'application/json' });
        return res.end(JSON.stringify({ error: "Invalid JSON" }));
      }
    });
    return;
  }

  // Sajikan index.html
  if (req.method === 'GET' && (req.url === '/' || req.url === '/index.html')) {
    const filePath = path.join(__dirname, 'index.html');
    fs.readFile(filePath, (err, content) => {
      if (err) {
        res.writeHead(500);
        return res.end('Error loading index.html');
      }
      res.writeHead(200, { 'Content-Type': 'text/html' });
      return res.end(content);
    });
    return;
  }

  res.writeHead(404);
  res.end('Not Found');
});

server.listen(PORT, () => {
  console.log(`Server berjalan di http://localhost:${PORT}`);
});
