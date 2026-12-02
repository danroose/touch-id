// Touch ID manager: talks to the fingerprint board over Web Serial.
// Protocol: send "@command args\n"; the board answers with one JSON object
// per line and ends every command with {"event":"ok"} or {"event":"error"}.

const ESPRESSIF_VID = 0x303a;
const DEMO = new URLSearchParams(location.search).has('demo');

// ---------- small helpers ----------

const $ = (sel, root = document) => root.querySelector(sel);
const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => (
  { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const PLAIN = /^[\x20-\x7E]*$/;
const plural = (n, word) => `${n} ${word}${n === 1 ? '' : 's'}`;

const ICONS = {
  fingerprint: `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
    <path d="M6.2 5.6A8 8 0 0 1 20 11.5"/><path d="M4.3 9A8 8 0 0 0 4 11.5c0 1.6.3 3.2 1 4.6"/>
    <path d="M7.6 19.2A11 11 0 0 1 7.5 12a4.5 4.5 0 0 1 9 0c0 .9 0 1.8-.1 2.7"/>
    <path d="M12 12c0 3.4-.6 6.4-1.9 8.8"/><path d="M15.9 17.6c-.3 1.2-.7 2.3-1.3 3.3"/>
    <path d="M19.7 14.6c-.1.9-.3 1.7-.5 2.5"/></svg>`,
  laptop: `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linejoin="round" aria-hidden="true">
    <rect x="4" y="5" width="16" height="11" rx="1.5"/><path d="M2 19h20"/></svg>`,
  plus: `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" aria-hidden="true">
    <path d="M12 5v14M5 12h14"/></svg>`,
};
function paintIcons(root = document) {
  root.querySelectorAll('[data-icon]').forEach((el) => { el.innerHTML = ICONS[el.dataset.icon] || ''; });
}

function toast(msg) {
  const t = $('#toast');
  t.textContent = msg;
  t.classList.add('show');
  clearTimeout(toast.timer);
  toast.timer = setTimeout(() => t.classList.remove('show'), 2800);
}

// ---------- transports ----------

class SerialTransport {
  constructor(onLine, onClose, port = null) {
    this.onLine = onLine;
    this.onClose = onClose;
    this.port = port;
    this.closed = false;
  }
  async open() {
    if (!this.port) {
      this.port = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF_VID }] });
    }
    await this.port.open({ baudRate: 115200 });
    // DTR on, RTS off: "terminal attached", and not the bootloader reset sequence.
    try { await this.port.setSignals({ dataTerminalReady: true, requestToSend: false }); } catch { /* optional */ }
    this.writer = this.port.writable.getWriter();
    this.readLoop();
  }
  async readLoop() {
    const reader = this.port.readable.getReader();
    this.reader = reader;
    const dec = new TextDecoder();
    let buf = '';
    try {
      for (;;) {
        const { value, done } = await reader.read();
        if (done) break;
        buf += dec.decode(value, { stream: true });
        let i;
        while ((i = buf.indexOf('\n')) >= 0) {
          const line = buf.slice(0, i).replace(/\r$/, '');
          buf = buf.slice(i + 1);
          this.onLine(line);
        }
      }
    } catch { /* device unplugged or switched away */ }
    try { reader.releaseLock(); } catch { /* ignore */ }
    this.finish();
  }
  async write(text) {
    await this.writer.write(new TextEncoder().encode(text));
  }
  async close() {
    try { await this.reader?.cancel(); } catch { /* ignore */ }
    try { this.writer?.releaseLock(); } catch { /* ignore */ }
    try { await this.port?.close(); } catch { /* ignore */ }
    this.finish();
  }
  finish() {
    if (this.closed) return;
    this.closed = true;
    this.onClose();
  }
}

// A pretend board that speaks the same protocol, for ?demo.
class DemoTransport {
  constructor(onLine, onClose) {
    this.onLine = onLine;
    this.onClose = onClose;
    this.capacity = 200;
    this.max = 8;
    this.computers = [
      { n: 1, name: 'Work MacBook', pw: true, ble: 2 },
      { n: 2, name: 'Home MacBook', pw: false, ble: 0 },
    ];
    this.fingers = [
      { id: 1, computer: 1, name: 'Right index' },
      { id: 2, computer: 1, name: 'Left index' },
      { id: 3, computer: 2, name: 'Right middle' },
    ];
    this.authUntil = 0;
    this.awaitingPw = 0;
  }
  async open() {
    setTimeout(() => this.send({ event: 'unlock', id: 1, computer: 1, name: 'Right index', via: 'bluetooth' }), 1500);
  }
  async close() { this.onClose(); }
  send(obj) { this.onLine(JSON.stringify(obj)); }
  // Emit events one after another; `steps` is [[delayMs, obj], ...].
  play(steps) {
    let t = 0;
    for (const [d, obj] of steps) { t += d; setTimeout(() => this.send(obj), t); }
  }
  authSteps() {
    if (this.fingers.length === 0 || Date.now() < this.authUntil) return [];
    this.authUntil = Date.now() + 120000;
    return [[150, { event: 'auth' }], [1800, { event: 'auth_ok', id: this.fingers[0].id }]];
  }
  comp(n) { return this.computers.find((c) => c.n === n); }
  async write(text) {
    for (const line of text.split('\n')) if (line) this.handle(line);
  }
  handle(line) {
    if (this.awaitingPw) {
      this.comp(this.awaitingPw).pw = true;
      this.play([[400, { event: 'ok', computer: this.awaitingPw }]]);
      this.awaitingPw = 0;
      return;
    }
    if (!line.startsWith('@')) return;
    const body = line.slice(1);
    const [cmd, a = ''] = body.split(' ');
    const arg = body.slice(cmd.length + 1).trim();
    const n = parseInt(a, 10);
    const rest = arg.slice(a.length).trim();
    const ok = (extra = {}) => ({ event: 'ok', ...extra });
    const err = (msg) => ({ event: 'error', msg });
    const noComp = () => this.play([[80, err('No such computer.')]]);

    switch (cmd) {
      case 'hello': this.play([[80, ok({ fw: 'touch-id 4 (demo)', sensor: true, bleBuilt: true })]]); break;
      case 'info':
        this.play([[250, { event: 'info', capacity: this.capacity, count: this.fingers.length, max: this.max,
          locked: false, bleBuilt: true, usb: true, battery: 76, mv: 3960, sensorPower: true, sleep: true,
          computers: this.computers, fingers: this.fingers }], [10, ok()]]);
        break;
      case 'pair':
        if (!this.comp(n)) { noComp(); break; }
        this.play([...this.authSteps(), [200, { event: 'pairing', computer: n, seconds: 60 }], [4000, ok({ computer: n })]]);
        setTimeout(() => { this.comp(n).ble = 2; }, 4000);
        break;
      case 'unpair':
        if (!this.comp(n)) { noComp(); break; }
        this.comp(n).ble = 0;
        this.play([...this.authSteps(), [300, ok({ computer: n })]]);
        break;
      case 'add': {
        let c = 1;
        while (this.comp(c)) c++;
        if (c > this.max) { this.play([[80, err(`You can have up to ${this.max} computers.`)]]); break; }
        this.computers.push({ n: c, name: arg || `Computer ${c}`, pw: false, ble: 0 });
        this.computers.sort((x, y) => x.n - y.n);
        this.play([[150, ok({ computer: c })]]);
        break;
      }
      case 'rename':
        if (!this.comp(n)) { noComp(); break; }
        this.comp(n).name = rest || `Computer ${n}`;
        this.play([[150, ok({ computer: n })]]);
        break;
      case 'remove': {
        if (!this.comp(n)) { noComp(); break; }
        const steps = this.authSteps();
        const before = this.fingers.length;
        this.fingers = this.fingers.filter((f) => f.computer !== n);
        this.computers = this.computers.filter((c) => c.n !== n);
        this.play([...steps, [400, ok({ computer: n, fingers: before - this.fingers.length })]]);
        break;
      }
      case 'setpw':
        if (!this.comp(n)) { noComp(); break; }
        this.play([...this.authSteps(), [300, { event: 'password', computer: n }]]);
        this.awaitingPw = n;
        break;
      case 'name': {
        const f = this.fingers.find((x) => x.id === n);
        if (f) f.name = rest;
        this.play([[150, f ? ok({ id: n }) : err('No such finger.')]]);
        break;
      }
      case 'assign': {
        const f = this.fingers.find((x) => x.id === n);
        const c = parseInt(rest, 10);
        if (!f || !this.comp(c)) { this.play([[80, err('No such finger or computer.')]]); break; }
        const steps = this.authSteps();
        f.computer = c;
        this.play([...steps, [300, ok({ id: n, computer: c })]]);
        break;
      }
      case 'delete': {
        const steps = this.authSteps();
        this.fingers = this.fingers.filter((x) => x.id !== n);
        this.play([...steps, [400, ok({ id: n })]]);
        break;
      }
      case 'wipe': {
        const steps = this.authSteps();
        this.fingers = [];
        this.computers = [];
        this.play([...steps, [600, ok()]]);
        break;
      }
      case 'test': {
        const f = this.fingers[Math.floor(Math.random() * this.fingers.length)];
        this.play([[100, { event: 'touch' }],
          [2000, f ? ok({ id: f.id, computer: f.computer, name: f.name }) : err('No match.')]]);
        break;
      }
      case 'enroll': {
        if (!this.comp(n)) { noComp(); break; }
        const used = new Set(this.fingers.map((f) => f.id));
        let id = 1;
        while (used.has(id)) id++;
        const steps = this.authSteps();
        this.fingers.push({ id, computer: n, name: rest });
        this.play([...steps,
          [200, { event: 'enrolling', id, computer: n }],
          [100, { event: 'place', step: 1 }],
          [2200, { event: 'lift', step: 1 }],
          [1200, { event: 'place', step: 2 }],
          [2200, { event: 'lift', step: 2 }],
          [900, ok({ id, computer: n })]]);
        break;
      }
      default: this.play([[50, err('Unknown command.')]]);
    }
  }
}

// ---------- device ----------

class Device {
  constructor({ onEvent, onClose }) {
    this.onUnsolicited = onEvent;
    this.onClosed = onClose;
    this.pending = null;
    this.queue = Promise.resolve();
  }
  async connect(port) {
    const T = DEMO ? DemoTransport : SerialTransport;
    this.t = new T((l) => this.onLine(l), () => this.handleClose(), port);
    await this.t.open();
    await this.t.write('\n');  // flush anything half-typed on the board
  }
  disconnect() { return this.t?.close(); }
  handleClose() {
    if (this.pending) {
      clearTimeout(this.pending.timer);
      this.pending.reject(new Error('The board was disconnected.'));
      this.pending = null;
    }
    this.onClosed();
  }
  onLine(line) {
    if (!line.startsWith('{')) return;  // human-readable output from the board
    let ev;
    try { ev = JSON.parse(line); } catch { return; }
    const p = this.pending;
    if (!p) { this.onUnsolicited(ev); return; }
    p.events.push(ev);
    p.arm();  // any event counts as progress
    if (ev.event === 'ok') { this.pending = null; clearTimeout(p.timer); p.resolve({ last: ev, events: p.events }); }
    else if (ev.event === 'error') { this.pending = null; clearTimeout(p.timer); p.reject(new Error(ev.msg || 'The board reported an error.')); }
    else p.onEvent?.(ev);
  }
  // Runs one command at a time. `gap` is how long the board may stay silent.
  send(cmd, { onEvent, gap = 25000 } = {}) {
    const run = () => new Promise((resolve, reject) => {
      const p = { resolve, reject, onEvent, events: [] };
      p.arm = () => {
        clearTimeout(p.timer);
        p.timer = setTimeout(() => {
          if (this.pending !== p) return;
          this.pending = null;
          reject(new Error('The board stopped responding.'));
        }, gap);
      };
      this.pending = p;
      p.arm();
      this.t.write(`@${cmd}\n`).catch((e) => {
        clearTimeout(p.timer);
        this.pending = null;
        reject(e);
      });
    });
    const result = this.queue.then(run, run);
    this.queue = result.catch(() => {});
    return result;
  }
  writeRaw(text) { return this.t.write(text); }
}

// ---------- app state ----------

const state = { connected: false, connecting: false, info: null };
const dev = new Device({ onEvent: onBoardEvent, onClose: onDisconnected });

const computers = () => state.info?.computers ?? [];
const computer = (n) => computers().find((c) => c.n === n);
const computerName = (n) => computer(n)?.name || 'an unassigned computer';
const fingerLabel = (f) => f.name || `Finger #${f.id}`;

// ---------- rendering ----------

function fingerRow(f) {
  const moveBtn = computers().length > 1 || !computer(f.computer)
    ? `<button class="ghost sm" data-act="assign" data-id="${f.id}">Move</button>` : '';
  return `
    <li data-id="${f.id}">
      <span class="fp-ico" data-icon="fingerprint"></span>
      <span class="fname">${f.name ? esc(f.name) : '<span class="muted">Unnamed finger</span>'}</span>
      <span class="fid">#${f.id}</span>
      <button class="ghost sm" data-act="rename" data-id="${f.id}">Rename</button>
      ${moveBtn}
      <button class="ghost sm danger-text" data-act="delete" data-id="${f.id}">Remove</button>
    </li>`;
}

// Bluetooth link for one computer: 0 = not paired, 1 = paired, 2 = connected.
function bleRow(c) {
  const [cls, text] = [
    ['idle', 'Bluetooth: not paired. It unlocks over USB when the KVM switch selects it.'],
    ['ok', 'Bluetooth: paired, not connected right now'],
    ['ble', 'Bluetooth: connected'],
  ][c.ble ?? 0];
  const btn = c.ble
    ? `<button class="ghost sm" data-act="unpair" data-computer="${c.n}">Unpair</button>`
    : `<button class="sm" data-act="pair" data-computer="${c.n}">Pair</button>`;
  return `<div class="pw-row ${cls}"><span class="dot"></span><span class="text">${text}</span>${btn}</div>`;
}

function batteryText(info) {
  if (!info.bleBuilt || info.battery == null || info.battery < 0) return '';
  return ` · battery about <strong>${info.battery}%</strong>${info.usb ? ' (on USB)' : ''}`;
}

function render() {
  const pill = $('#connState');
  pill.className = `pill ${state.connected ? 'on' : state.connecting ? 'busy' : 'off'}`;
  $('.label', pill).textContent = state.connected
    ? (DEMO ? 'Demo board' : 'Connected')
    : state.connecting ? 'Connecting…' : 'Not connected';
  const btn = $('#connectBtn');
  btn.textContent = state.connected ? 'Disconnect' : 'Connect';
  btn.className = state.connected ? '' : 'primary';
  btn.disabled = state.connecting;

  $('#welcome').hidden = state.connected;
  $('#dash').hidden = !state.connected;
  if (!state.connected || !state.info) return;

  const info = state.info;
  const comps = computers();
  const setCount = comps.filter((c) => c.pw).length;
  $('#summary').innerHTML = comps.length
    ? `<strong>${plural(comps.length, 'computer')}</strong> · <strong>${plural(info.count, 'finger')}</strong> · `
      + `<strong>${setCount} of ${comps.length}</strong> password${comps.length === 1 ? '' : 's'} saved`
      + batteryText(info)
      + (info.locked ? ' · <span class="muted">sensor locked for a moment after failed scans</span>' : '')
    : 'No computers yet';
  $('#testBtn').disabled = info.count === 0;

  const cards = comps.map((c) => {
    const fingers = info.fingers.filter((f) => f.computer === c.n);
    const rows = fingers.length
      ? fingers.map(fingerRow).join('')
      : '<li class="empty-row">No fingers yet. Add one to unlock this computer.</li>';
    return `
      <article class="card mac">
        <div class="mac-head">
          <span class="mac-icon" data-icon="laptop"></span>
          <div class="mac-title"><h2>${esc(c.name)}</h2><span class="muted">Computer ${c.n}</span></div>
          <button class="ghost sm" data-act="rename-computer" data-computer="${c.n}">Rename</button>
          <button class="ghost sm danger-text" data-act="remove-computer" data-computer="${c.n}">Remove</button>
        </div>
        <div class="pw-row ${c.pw ? 'ok' : 'missing'}">
          <span class="dot"></span>
          <span class="text">${c.pw ? 'Password saved' : 'No password saved yet'}</span>
          <button class="sm" data-act="setpw" data-computer="${c.n}">${c.pw ? 'Change' : 'Set password'}</button>
        </div>
        ${info.bleBuilt ? bleRow(c) : ''}
        <h3>Fingers <span class="count">${fingers.length}</span></h3>
        <ul class="fingers">${rows}</ul>
        <button class="primary wide" data-act="enroll" data-computer="${c.n}">Add a finger</button>
      </article>`;
  });

  // Fingers whose computer is missing (shouldn't normally happen).
  const orphans = info.fingers.filter((f) => !computer(f.computer));
  if (orphans.length) {
    cards.push(`
      <article class="card mac">
        <div class="mac-head">
          <span class="mac-icon" data-icon="fingerprint"></span>
          <div class="mac-title"><h2>Not assigned</h2><span class="muted">These fingers don't unlock anything yet</span></div>
        </div>
        <ul class="fingers">${orphans.map(fingerRow).join('')}</ul>
      </article>`);
  }

  const max = info.max ?? 8;
  cards.push(comps.length < max
    ? `<button class="card add-card" data-act="add-computer">
         <span class="add-icon" data-icon="plus"></span>
         <span class="add-title">${comps.length ? 'Add a computer' : 'Add your first computer'}</span>
         <span class="muted small">${comps.length
            ? `Each computer has its own password and fingers. Up to ${max}.`
            : 'Give it a name, then set its password and add a finger.'}</span>
       </button>`
    : `<div class="card add-card full"><span class="muted small">This board holds up to ${max} computers.</span></div>`);

  $('#macs').innerHTML = cards.join('');
  paintIcons($('#macs'));
}

function addLog(html, cls = '') {
  const log = $('#log');
  log.querySelector('.empty-row')?.remove();
  const li = document.createElement('li');
  const now = new Date().toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });
  li.innerHTML = `<time>${now}</time><span class="${cls}">${html}</span>`;
  log.prepend(li);
  while (log.children.length > 50) log.lastChild.remove();
}

function flashFinger(id) {
  const li = document.querySelector(`.fingers li[data-id="${id}"]`);
  if (!li) return;
  li.classList.remove('flash');
  void li.offsetWidth;
  li.classList.add('flash');
}

// ---------- board events that arrive on their own ----------

function onBoardEvent(ev) {
  switch (ev.event) {
    case 'unlock':
      addLog(`Unlocked <strong>${esc(computerName(ev.computer))}</strong> with ${esc(ev.name || `finger #${ev.id}`)}`
        + (ev.via === 'bluetooth' ? ' over Bluetooth' : ''), 'ok');
      flashFinger(ev.id);
      break;
    case 'denied':
      addLog(ev.locked ? 'Finger not recognised. Sensor locked for 30 seconds.' : 'Finger not recognised', 'bad');
      break;
    case 'lockout': addLog('Touch ignored: sensor is locked after failed scans', 'bad'); break;
    case 'offline':
      addLog(`Recognised a finger for <strong>${esc(computerName(ev.computer))}</strong>, but couldn't reach it over USB or Bluetooth`, 'bad');
      break;
    case 'nopw':
      addLog(ev.computer
        ? `Recognised a finger for <strong>${esc(computerName(ev.computer))}</strong>, but no password is saved`
        : 'Recognised a finger that isn\'t assigned to a computer', 'bad');
      break;
    case 'sensor_missing': addLog('The board can\'t see the fingerprint sensor. Check the wiring.', 'bad'); break;
    case 'sensor_ok': addLog('Fingerprint sensor connected', 'ok'); refresh(); break;
    default: break;
  }
}

// ---------- connection ----------

async function connect(port) {
  if (state.connected || state.connecting) return;
  state.connecting = true;
  render();
  try {
    await dev.connect(port);
    const hello = await dev.send('hello', { gap: 4000 }).catch(() => null);
    if (!hello) throw new Error('This device didn\'t answer. Is the touch-id firmware flashed on it?');
    state.connected = true;
    if (!hello.last.sensor) toast('Connected, but the board can\'t see the fingerprint sensor.');
    await refresh();
  } catch (e) {
    if (e?.name !== 'NotFoundError') toast(e.message || 'Couldn\'t connect.');  // NotFoundError = picker cancelled
    await dev.disconnect();
    state.connected = false;
  } finally {
    state.connecting = false;
    render();
  }
}

function onDisconnected() {
  const was = state.connected;
  state.connected = false;
  state.info = null;
  closeDialog();
  render();
  if (was) toast('Board disconnected');
}

async function refresh() {
  try {
    const r = await dev.send('info', { gap: 15000 });
    state.info = r.events.find((e) => e.event === 'info') || state.info;
  } catch (e) {
    toast(e.message);
  }
  render();
}

// ---------- dialogs ----------

const dlg = $('#dlg');
let dialogBusy = false;

function openDialog(html) {
  dlg.innerHTML = html;
  paintIcons(dlg);
  if (!dlg.open) dlg.showModal();
  return dlg;
}
function closeDialog() {
  dialogBusy = false;
  if (dlg.open) dlg.close();
}
dlg.addEventListener('cancel', (e) => { if (dialogBusy) e.preventDefault(); });
dlg.addEventListener('click', (e) => {
  if (e.target.closest('[data-close]') && !dialogBusy) closeDialog();
});

const sensorHtml = (stateName = 'idle') =>
  `<div class="sensor" data-state="${stateName}"><span data-icon="fingerprint"></span></div>`;

function setSensor(stateName, text, sub = '') {
  const s = $('.sensor', dlg);
  if (s) s.dataset.state = stateName;
  const line = $('.status-line', dlg);
  if (line) line.textContent = text;
  const subEl = $('.status-sub', dlg);
  if (subEl) subEl.textContent = sub;
}

// Shared handling for the "touch an enrolled finger to confirm" step.
function authHandler(ev) {
  if (ev.event === 'auth') setSensor('reading', 'Touch a finger you\'ve already enrolled', 'This confirms it\'s you. One touch covers changes for the next 2 minutes.');
  if (ev.event === 'auth_ok') setSensor('ok', 'Confirmed');
}

function finishDialog(ok, title, sub = '') {
  dialogBusy = false;
  setSensor(ok ? 'done' : 'fail', title, sub);
  const actions = $('.actions', dlg);
  if (actions) actions.innerHTML = '<button class="primary" data-close>Done</button>';
}

// A dialog with one text field. `onSave(value)` runs the board command.
function textDialog({ title, intro = '', label, current = '', placeholder = '', hint, saveLabel = 'Save', onSave }) {
  openDialog(`
    <form class="dlg" method="dialog">
      <h2>${esc(title)}</h2>
      ${intro ? `<p class="muted small">${intro}</p>` : ''}
      <div class="field">
        <label for="nameInput">${esc(label)}</label>
        <input id="nameInput" maxlength="24" value="${esc(current)}" placeholder="${esc(placeholder)}" autocomplete="off">
        <span class="hint">${esc(hint ?? 'Up to 24 plain characters.')}</span>
      </div>
      <div class="error" id="err"></div>
      <div class="actions">
        <button type="button" class="ghost" data-close>Cancel</button>
        <button type="submit" class="primary">${esc(saveLabel)}</button>
      </div>
    </form>`);
  const input = $('#nameInput', dlg);
  input.select();
  input.addEventListener('input', () => { $('#err', dlg).textContent = ''; });
  $('form', dlg).addEventListener('submit', async (e) => {
    e.preventDefault();
    const value = input.value.trim();
    if (!PLAIN.test(value)) { $('#err', dlg).textContent = 'Use plain letters, numbers and punctuation only.'; return; }
    try {
      await onSave(value);
    } catch (err) {
      $('#err', dlg).textContent = err.message;
    }
  });
}

function addComputerDialog() {
  textDialog({
    title: 'Add a computer',
    intro: 'Add one for each computer on your KVM switch. You\'ll set its password and add fingers next.',
    label: 'Name',
    placeholder: `e.g. ${computers().length ? 'Home MacBook' : 'Work MacBook'}`,
    hint: 'Up to 24 plain characters. You can change it later.',
    saveLabel: 'Add computer',
    onSave: async (name) => {
      const r = await dev.send(`add ${name}`.trim());
      closeDialog();
      await refresh();
      toast(`Added ${computerName(r.last.computer)}`);
    },
  });
}

function removeComputerDialog(n) {
  const c = computer(n);
  if (!c) return;
  const fingers = state.info.fingers.filter((f) => f.computer === n);
  openDialog(`
    <div class="dlg">
      <h2>Remove ${esc(c.name)}?</h2>
      <p class="muted">${[
        c.pw ? 'Its saved password will be deleted.' : '',
        fingers.length
          ? `${fingers.length === 1 ? 'This finger is' : 'These fingers are'} removed too: ${fingers.map((f) => esc(fingerLabel(f))).join(', ')}. To keep one, move it to another computer first.`
          : '',
      ].filter(Boolean).join(' ') || 'It has no password or fingers yet.'}</p>
      <div class="actions">
        <button class="ghost" data-close>Cancel</button>
        <button class="danger" id="go">Remove computer</button>
      </div>
    </div>`);
  $('#go', dlg).addEventListener('click', () => runWithSensor(`remove ${n}`, 'Removing…', `${c.name} removed`));
}

function assignDialog(id) {
  const f = state.info.fingers.find((x) => x.id === id);
  if (!f) return;
  const options = computers().filter((c) => c.n !== f.computer);
  if (!options.length) { toast('Add another computer first.'); return; }
  openDialog(`
    <form class="dlg" method="dialog">
      <h2>Move ${esc(fingerLabel(f))}</h2>
      <p class="muted small">Choose which computer this finger should unlock. You don't need to scan it again.</p>
      <div class="choices">
        ${options.map((c, i) => `
          <label class="choice">
            <input type="radio" name="target" value="${c.n}" ${i === 0 ? 'checked' : ''}>
            <span class="mac-icon sm" data-icon="laptop"></span>
            <span>${esc(c.name)}</span>
          </label>`).join('')}
      </div>
      <div class="error" id="err"></div>
      <div class="actions">
        <button type="button" class="ghost" data-close>Cancel</button>
        <button type="submit" class="primary">Move</button>
      </div>
    </form>`);
  $('form', dlg).addEventListener('submit', (e) => {
    e.preventDefault();
    const target = Number(new FormData(e.target).get('target'));
    runWithSensor(`assign ${id} ${target}`, 'Moving…', `${fingerLabel(f)} now unlocks ${computerName(target)}`);
  });
}

function setPasswordDialog(n) {
  openDialog(`
    <form class="dlg" method="dialog" autocomplete="off">
      <h2>Password for ${esc(computerName(n))}</h2>
      <p class="muted small">This is the login password the board types when one of this computer's fingers matches. It goes straight to the board and isn't kept in this page.</p>
      <div class="field">
        <label for="pw1">Password</label>
        <input id="pw1" type="password" maxlength="64" autocomplete="new-password">
      </div>
      <div class="field">
        <label for="pw2">Type it again</label>
        <input id="pw2" type="password" maxlength="64" autocomplete="new-password">
      </div>
      <div class="error" id="err"></div>
      <div class="actions">
        <button type="button" class="ghost" data-close>Cancel</button>
        <button type="submit" class="primary">Save to board</button>
      </div>
    </form>`);
  const pw1 = $('#pw1', dlg);
  const pw2 = $('#pw2', dlg);
  pw1.focus();
  dlg.querySelectorAll('input').forEach((i) => i.addEventListener('input', () => { $('#err', dlg).textContent = ''; }));

  $('form', dlg).addEventListener('submit', async (e) => {
    e.preventDefault();
    const a = pw1.value;
    const b = pw2.value;
    const err = $('#err', dlg);
    if (!a) { err.textContent = 'Enter the password.'; return; }
    if (a !== b) { err.textContent = 'The two passwords don\'t match.'; return; }
    if (!PLAIN.test(a)) { err.textContent = 'Only standard US-keyboard characters can be typed by the board.'; return; }
    pw1.value = '';
    pw2.value = '';

    openDialog(`
      <div class="dlg center">
        ${sensorHtml('idle')}
        <div class="status-line">Sending to the board…</div>
        <p class="status-sub muted small"></p>
        <div class="actions"></div>
      </div>`);
    dialogBusy = true;
    let secret = a;
    try {
      await dev.send(`setpw ${n}`, {
        onEvent: (ev) => {
          authHandler(ev);
          if (ev.event === 'password' && secret !== null) {
            dev.writeRaw(`${secret}\n`);
            secret = null;
            setSensor('ok', 'Saving…');
          }
        },
      });
      finishDialog(true, 'Password saved', `${computerName(n)} will unlock with its fingers.`);
    } catch (ex) {
      finishDialog(false, 'Password not saved', ex.message);
    } finally {
      secret = null;
      await refresh();
    }
  });
}

function enrollDialog(n) {
  textDialog({
    title: `Add a finger for ${computerName(n)}`,
    intro: 'Use a different finger for each computer. For example, your index finger for one and your middle finger for another.',
    label: 'Which finger? (optional)',
    placeholder: 'e.g. Right index',
    saveLabel: 'Start',
    onSave: async (name) => runEnroll(n, name),
  });
}

async function runEnroll(n, name) {
  openDialog(`
    <div class="dlg center">
      <h2>Add a finger for ${esc(computerName(n))}</h2>
      ${sensorHtml('idle')}
      <div class="progress"><span></span><span></span><span></span><span></span></div>
      <div class="status-line">Getting ready…</div>
      <p class="status-sub muted small"></p>
      <div class="actions"></div>
    </div>`);
  dialogBusy = true;
  const bars = [...dlg.querySelectorAll('.progress span')];
  const progress = (k) => bars.forEach((b, i) => { b.className = i < k ? 'done' : i === k ? 'on' : ''; });
  progress(0);
  try {
    const r = await dev.send(`enroll ${n} ${name}`.trim(), {
      onEvent: (ev) => {
        authHandler(ev);
        if (ev.event === 'place' && ev.step === 1) {
          progress(0);
          setSensor('enroll', name ? `Place your ${name.toLowerCase()} on the sensor` : 'Place the new finger on the sensor', 'Press flat and hold still.');
        }
        if (ev.event === 'lift' && ev.step === 1) { progress(1); setSensor('lift', 'Lift your finger'); }
        if (ev.event === 'place' && ev.step === 2) {
          progress(2);
          setSensor('enroll', 'Place the same finger again', 'Shift it slightly so the sensor sees more of it.');
        }
        if (ev.event === 'lift' && ev.step === 2) { progress(3); setSensor('lift', 'Lift your finger', 'Saving…'); }
      },
    });
    progress(4);
    finishDialog(true, 'Finger added', `It will unlock ${computerName(n)}.`);
    await refresh();
    flashFinger(r.last.id);
  } catch (ex) {
    finishDialog(false, 'Finger not added', ex.message);
    const actions = $('.actions', dlg);
    actions.innerHTML = '<button class="ghost" data-close>Close</button><button class="primary" id="retry">Try again</button>';
    $('#retry', dlg).addEventListener('click', () => runEnroll(n, name));
    await refresh();
  }
}

function pairDialog(n) {
  openDialog(`
    <div class="dlg">
      <h2>Pair ${esc(computerName(n))} over Bluetooth</h2>
      <p class="muted small">Once paired, this computer's fingers unlock it over Bluetooth, even when the KVM switch has another computer selected.</p>
      <ol class="muted small">
        <li>Have ${esc(computerName(n))} nearby and unlocked.</li>
        <li>Click <strong>Start</strong>, then confirm with an enrolled finger if asked.</li>
        <li>On ${esc(computerName(n))}, open <strong>System Settings › Bluetooth</strong> and click <strong>Connect</strong> next to <em>Fingerprint Unlock</em>.</li>
      </ol>
      <div class="actions">
        <button class="ghost" data-close>Cancel</button>
        <button class="primary" id="go">Start</button>
      </div>
    </div>`);
  $('#go', dlg).addEventListener('click', async () => {
    openDialog(`
      <div class="dlg center">
        ${sensorHtml('idle')}
        <div class="status-line">Starting…</div>
        <p class="status-sub muted small"></p>
        <div class="actions"></div>
      </div>`);
    dialogBusy = true;
    try {
      await dev.send(`pair ${n}`, {
        gap: 70000,
        onEvent: (ev) => {
          authHandler(ev);
          if (ev.event === 'pairing') {
            setSensor('reading', 'Waiting for the computer…',
              `On ${computerName(n)}: System Settings › Bluetooth › Connect next to Fingerprint Unlock. You have ${ev.seconds} seconds.`);
          }
        },
      });
      finishDialog(true, 'Paired', `${computerName(n)} now unlocks over Bluetooth.`);
    } catch (ex) {
      finishDialog(false, 'Not paired', ex.message);
    }
    await refresh();
  });
}

function unpairDialog(n) {
  openDialog(`
    <div class="dlg">
      <h2>Unpair ${esc(computerName(n))}?</h2>
      <p class="muted">The board forgets this computer's Bluetooth pairing. Its fingers still unlock it over USB through the KVM switch. Also remove <em>Fingerprint Unlock</em> from the computer's Bluetooth settings.</p>
      <div class="actions">
        <button class="ghost" data-close>Cancel</button>
        <button class="danger" id="go">Unpair</button>
      </div>
    </div>`);
  $('#go', dlg).addEventListener('click', () => runWithSensor(`unpair ${n}`, 'Unpairing…', `${computerName(n)} unpaired`));
}

function deleteDialog(id) {
  const f = state.info.fingers.find((x) => x.id === id);
  if (!f) return;
  openDialog(`
    <div class="dlg">
      <h2>Remove ${esc(fingerLabel(f))}?</h2>
      <p class="muted">It will no longer unlock ${esc(computerName(f.computer))}. You can add it again later.</p>
      <div class="actions">
        <button class="ghost" data-close>Cancel</button>
        <button class="danger" id="go">Remove</button>
      </div>
    </div>`);
  $('#go', dlg).addEventListener('click', () => runWithSensor(`delete ${id}`, 'Removing…', 'Finger removed'));
}

function wipeDialog() {
  openDialog(`
    <form class="dlg" method="dialog">
      <h2>Erase the board?</h2>
      <p class="muted">This removes every computer, finger, name and password. It can't be undone.</p>
      <div class="field">
        <label for="confirmInput">Type <strong>erase</strong> to confirm</label>
        <input id="confirmInput" autocomplete="off">
      </div>
      <div class="actions">
        <button type="button" class="ghost" data-close>Cancel</button>
        <button type="submit" class="danger" id="go" disabled>Erase everything</button>
      </div>
    </form>`);
  const input = $('#confirmInput', dlg);
  input.focus();
  input.addEventListener('input', () => { $('#go', dlg).disabled = input.value.trim().toLowerCase() !== 'erase'; });
  $('form', dlg).addEventListener('submit', (e) => {
    e.preventDefault();
    if (input.value.trim().toLowerCase() === 'erase') runWithSensor('wipe', 'Erasing…', 'Board erased');
  });
}

// For commands whose only interaction is the confirming touch.
async function runWithSensor(cmd, working, done) {
  openDialog(`
    <div class="dlg center">
      ${sensorHtml('idle')}
      <div class="status-line">${esc(working)}</div>
      <p class="status-sub muted small"></p>
      <div class="actions"></div>
    </div>`);
  dialogBusy = true;
  try {
    await dev.send(cmd, { onEvent: authHandler });
    finishDialog(true, done);
  } catch (ex) {
    finishDialog(false, 'Not done', ex.message);
  }
  await refresh();
}

async function testDialog() {
  openDialog(`
    <div class="dlg center">
      <h2>Test a finger</h2>
      ${sensorHtml('reading')}
      <div class="status-line">Touch the sensor</div>
      <p class="status-sub muted small">This only checks which computer a finger unlocks. Nothing is typed.</p>
      <div class="actions"></div>
    </div>`);
  dialogBusy = true;
  try {
    const r = await dev.send('test');
    const { id, name } = r.last;
    finishDialog(true, name || `Finger #${id}`,
      computer(r.last.computer) ? `Unlocks ${computerName(r.last.computer)}` : 'Not assigned to a computer yet');
    flashFinger(id);
  } catch (ex) {
    finishDialog(false, 'Not recognised', ex.message === 'No match.' ? 'That finger isn\'t enrolled.' : ex.message);
  }
}

// ---------- wiring up ----------

$('#macs').addEventListener('click', (e) => {
  const b = e.target.closest('[data-act]');
  if (!b || !state.info) return;
  const n = Number(b.dataset.computer);
  const id = Number(b.dataset.id);
  switch (b.dataset.act) {
    case 'add-computer': addComputerDialog(); break;
    case 'remove-computer': removeComputerDialog(n); break;
    case 'rename-computer':
      textDialog({
        title: 'Rename this computer', label: 'Name', current: computerName(n), placeholder: `Computer ${n}`,
        onSave: async (name) => { await dev.send(`rename ${n} ${name}`.trim()); closeDialog(); await refresh(); },
      });
      break;
    case 'enroll': enrollDialog(n); break;
    case 'setpw': setPasswordDialog(n); break;
    case 'pair': pairDialog(n); break;
    case 'unpair': unpairDialog(n); break;
    case 'assign': assignDialog(id); break;
    case 'delete': deleteDialog(id); break;
    case 'rename': {
      const f = state.info.fingers.find((x) => x.id === id);
      textDialog({
        title: `Rename finger #${id}`, label: 'Name', current: f?.name || '', placeholder: 'e.g. Right index',
        hint: 'Up to 24 plain characters. Leave empty to clear.',
        onSave: async (name) => { await dev.send(`name ${id} ${name}`.trim()); closeDialog(); await refresh(); },
      });
      break;
    }
    default: break;
  }
});

$('#connectBtn').addEventListener('click', () => {
  if (state.connected) dev.disconnect();
  else connect();
});
$('#refreshBtn').addEventListener('click', refresh);
$('#testBtn').addEventListener('click', testDialog);
$('#wipeBtn').addEventListener('click', wipeDialog);

async function init() {
  paintIcons();
  $('#demoBanner').hidden = !DEMO;
  if (DEMO) {
    render();
    connect();
    return;
  }
  if (!('serial' in navigator)) {
    $('#unsupported').hidden = false;
    $('#connectBtn').disabled = true;
    return;
  }
  render();
  // Reconnect on its own to a board this page was allowed to use before,
  // including when the KVM switch brings it back to this computer.
  navigator.serial.addEventListener('connect', (e) => {
    if (e.target?.getInfo?.().usbVendorId === ESPRESSIF_VID) setTimeout(() => connect(e.target), 800);
  });
  const ports = (await navigator.serial.getPorts()).filter((p) => p.getInfo().usbVendorId === ESPRESSIF_VID);
  if (ports.length === 1) connect(ports[0]);
}

init();
