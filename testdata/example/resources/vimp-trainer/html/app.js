// vimp-trainer's menu. The client script (client.lua) sends `open`, `close`, `state` and `toast` messages;
// every choice goes back to its 'action' callback, whose answer brings the new state.
'use strict';

const $ = (id) => document.getElementById(id);
const RES = typeof GetParentResourceName === 'function' ? GetParentResourceName() : 'vimp-trainer';
const arr = (x) => (Array.isArray(x) ? x : []);
const pad = (n) => String(n).padStart(2, '0');
const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);

let S = null;                       // the state client.lua sent
let stack = [{ page: 'main', sel: 0 }];
let editing = false;                // a text field is open in the selected row
const pick = { hour: 12, minute: 0 }; // the time the World page is about to set
let rows = [];

function post(name, body) {
  return fetch(`https://${RES}/${name}`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body || {}) })
    .then((r) => r.text())
    .then((t) => { try { return JSON.parse(t); } catch (e) { return {}; } });
}

function act(id, value) {
  return post('action', { id, value }).then((r) => {
    if (r.state) S = r.state;
    if (r.text) toast(r.text, r.ok === false ? 'error' : 'info');
    render();
  });
}

function toast(text, kind) {
  const box = $('toasts');
  const t = document.createElement('div');
  t.className = 'toast ' + (kind || 'info');
  t.textContent = text;
  box.appendChild(t);
  while (box.children.length > 3) box.firstChild.remove();
  setTimeout(() => { t.classList.add('leaving'); setTimeout(() => t.remove(), 300); }, 3600);
}

// ---- pages ----------------------------------------------------------------------------------------
const link = (label, to, hint, detail) => ({ type: 'link', label, to, hint, detail });
const action = (label, run, hint, detail) => ({ type: 'action', label, run, hint, detail });
const toggle = (label, get, set, detail) => ({ type: 'toggle', label, get, set, detail });
const head = (label) => ({ type: 'head', label });
const input = (label, placeholder, submit, detail) => ({ type: 'input', label, placeholder, submit, detail });
const choice = (label, values, get, change, run, detail) => ({ type: 'choice', label, values, get, change, run, detail });

function worldLine() {
  const w = S.world;
  if (!w) return 'The server has not set the world: each game keeps its own clock and weather.';
  const weather = w.weather ? (S.weathers[arr(S.weatherIds).indexOf(w.weather)] || w.weather) : "the game's own";
  return `Now <b>${pad(w.hour)}:${pad(w.minute)}</b>, ${w.frozen ? 'frozen' : 'running'}, weather <b>${esc(weather)}</b>.`;
}

const PAGES = {
  main: () => ({ title: 'Main', rows: [
    link('Player', 'player', '', 'Health, god mode, noclip.'),
    link('Vehicles', 'vehicles', '', 'Make a vehicle and drive it; everyone sees it.'),
    link('Teleport', 'teleport', '', 'Waypoint, places, coordinates.'),
    link('Weapons', 'weapons', '', 'Weapon sets and ammo.'),
    link('World', 'world', S.rights.world ? '' : 'admins', 'Time and weather for the whole server.'),
  ] }),

  player: () => ({ title: 'Player', rows: [
    action('Heal', () => act('heal'), '', 'Full health and vitals.'),
    toggle('God mode', () => S.opts.god, (v) => act('god', v), 'Nothing hurts you.'),
    toggle('Noclip', () => S.opts.noclip, (v) => act('noclip', v), 'Fly through walls: <b>W</b>/<b>S</b> along the view, <b>Space</b>/<b>Ctrl</b> up and down, <b>Shift</b> faster. Close the menu to fly.'),
    action('Clear wanted level', () => act('wanted')),
  ] }),

  vehicles: () => {
    const r = [head('Make one')];
    arr(S.vehicles).forEach((c, i) => r.push(link(c.name, 'cat:' + i, String(arr(c.models).length))));
    r.push(input('By model key', '0xAB8A9425D879B1C4', (t) => act('spawnKey', t), 'GTA VI names models by 64-bit keys. Your last trainer vehicle goes when you make another.'));
    r.push(head('This vehicle'));
    r.push(action('Repair', () => act('repair'), '', 'Engine, body, tyres and dirt.'));
    r.push(action('Put back on its wheels', () => act('flip')));
    r.push(toggle('Vehicle god mode', () => S.opts.vehGod, (v) => act('vehGod', v)));
    r.push(action('Delete the trainer vehicle', () => act('deleteCar')));
    if (S.vehicleModel) r.push(action("This vehicle's model", () => toast(S.vehicleModel), '', `Model key <code>${esc(S.vehicleModel)}</code>: add it to <b>config.lua</b> to list it.`));
    return { title: 'Vehicles', rows: r };
  },

  teleport: () => {
    const r = [action('To the waypoint', () => act('waypoint'), '', 'Set a waypoint on the map first.')];
    if (arr(S.places).length) r.push(head('Places'));
    arr(S.places).forEach((p, i) => r.push(action(p.name, () => act('place', i + 1))));
    r.push(head('My places'));
    arr(S.myPlaces).forEach((p, i) => r.push(Object.assign(action(p.name, () => act('myPlace', i + 1), '',
      `${p.x.toFixed(1)}, ${p.y.toFixed(1)}, ${p.z.toFixed(1)} · <b>Delete</b> forgets it.`), { forget: () => act('forgetPlace', i + 1) })));
    r.push(input('Save this position', 'Name', (t) => act('savePlace', t), 'Kept on this PC, for every server.'));
    r.push(input('Go to coordinates', 'x, y, z', (t) => act('coords', t), 'Leave z out to land on the ground.'));
    return { title: 'Teleport', rows: r };
  },

  weapons: () => ({ title: 'Weapons', rows: [
    head('Weapon sets'),
    ...arr(S.loadouts).map((n, i) => action(n, () => act('loadout', i + 1), 'give')),
    head('Ammo'),
    action('Refill this weapon', () => act('ammo')),
    toggle('Infinite ammo', () => S.opts.infAmmo, (v) => act('infAmmo', v), 'No reloading either.'),
  ] }),

  world: () => {
    if (!S.rights.world) {
      return { title: 'World', rows: [action('Locked on this server', () => {}, '', 'Time and weather are for everyone, so they need <code>vimp.trainer.world</code>. ' + worldLine())] };
    }
    const w = S.world || {};
    const setPick = () => act('time', { hour: pick.hour, minute: pick.minute });
    const hours = [...Array(24).keys()];
    const minutes = [0, 15, 30, 45];
    const r = [
      head('Time'),
      choice('Hour', hours.map(pad), () => pick.hour, (d) => { pick.hour = (pick.hour + d + 24) % 24; }, setPick, '<b>← →</b> choose, <b>Enter</b> sets it for everyone. ' + worldLine()),
      choice('Minute', minutes.map(pad), () => minutes.indexOf(pick.minute), (d) => { pick.minute = minutes[(minutes.indexOf(pick.minute) + d + 4) % 4]; }, setPick, '<b>Enter</b> sets the time for everyone.'),
      action('Morning', () => act('time', { hour: 7, minute: 0 }), '07:00'),
      action('Noon', () => act('time', { hour: 12, minute: 0 }), '12:00'),
      action('Sunset', () => act('time', { hour: 19, minute: 30 }), '19:30'),
      action('Midnight', () => act('time', { hour: 0, minute: 0 }), '00:00'),
      toggle('Freeze time', () => !!w.frozen, (v) => act('freeze', v), worldLine()),
      head('Weather'),
    ];
    arr(S.weathers).forEach((n, i) => r.push(action(n, () => act('weather', i + 1), w.weather && arr(S.weatherIds)[i] === w.weather ? 'now' : '', worldLine())));
    r.push(action("The game's own weather", () => act('weatherReset'), w.weather ? '' : 'now'));
    return { title: 'World', rows: r };
  },
};

function pageOf(name) {
  if (name.startsWith('cat:')) {
    const i = Number(name.slice(4));
    const c = arr(S.vehicles)[i] || { name: '?', models: [] };
    return { title: c.name, rows: arr(c.models).map((m, j) => action(m.name, () => act('spawn', { cat: i + 1, i: j + 1 }), '', `Model key <code>${esc(m.key)}</code>.`)) };
  }
  return (PAGES[name] || PAGES.main)();
}

const selectable = (r) => r && r.type !== 'head';

// ---- drawing --------------------------------------------------------------------------------------
function render() {
  if (!S || $('menu').hidden) return;
  const top = stack[stack.length - 1];
  const page = pageOf(top.page);
  rows = page.rows;
  if (!selectable(rows[top.sel])) top.sel = rows.findIndex(selectable);
  if (top.sel >= rows.length) top.sel = Math.max(0, rows.length - 1);

  $('crumbs').innerHTML = stack.map((s) => `<span>${esc(pageOf(s.page).title)}</span>`).join('');
  const list = $('items');
  list.innerHTML = '';
  rows.forEach((r, i) => {
    const li = document.createElement('li');
    li.className = 'item' + (r.type === 'head' ? ' head-row' : '') + (i === top.sel ? ' sel' : '');
    if (r.type === 'head') {
      li.textContent = r.label;
    } else if (r.type === 'input' && editing && i === top.sel) {
      li.innerHTML = `<input class="field" placeholder="${esc(r.placeholder || '')}" spellcheck="false">`;
    } else {
      let right = '';
      if (r.type === 'link') right = (r.hint ? `<span class="hint">${esc(r.hint)}</span>` : '') + '<i class="go"></i>';
      else if (r.type === 'toggle') right = `<span class="tog${r.get() ? ' on' : ''}">${r.get() ? 'ON' : 'OFF'}</span>`;
      else if (r.type === 'choice') right = `<span class="choice"><span class="arr" data-d="-1">◀</span>${esc(r.values[r.get()] ?? '')}<span class="arr" data-d="1">▶</span></span>`;
      else if (r.type === 'input') right = '<span class="hint">type</span>';
      else if (r.hint) right = `<span class="hint">${esc(r.hint)}</span>`;
      li.innerHTML = `<span class="label">${esc(r.label)}</span>${right}`;
    }
    li.addEventListener('mousemove', () => { if (selectable(r) && top.sel !== i && !editing) { top.sel = i; render(); } });
    li.addEventListener('click', (e) => {
      if (!selectable(r) || editing) return;
      top.sel = i;
      const d = e.target.dataset && e.target.dataset.d;
      if (d && r.type === 'choice') { r.change(Number(d)); render(); } else activate();
    });
    list.appendChild(li);
  });
  const sel = list.children[top.sel];
  if (sel) sel.scrollIntoView({ block: 'nearest' });
  const r = rows[top.sel];
  $('detail').innerHTML = (r && r.detail) || '&nbsp;';
  $('keys').innerHTML = '<span><kbd>↑↓</kbd>move</span><span><kbd>Enter</kbd>select</span><span><kbd>←→</kbd>change</span>' +
    `<span><kbd>Backspace</kbd>back</span><span><kbd>${esc(S.key || 'F1')}</kbd>close</span>`;
  const f = list.querySelector('.field');
  if (f) {
    f.focus();
    f.addEventListener('keydown', (e) => {
      if (e.key === 'Enter') { e.preventDefault(); e.stopPropagation(); const t = f.value; editing = false; render(); r.submit(t); }
      else if (e.key === 'Escape') { e.preventDefault(); e.stopPropagation(); editing = false; render(); }
      else e.stopPropagation();
    });
  }
}

function move(d) {
  const top = stack[stack.length - 1];
  if (!rows.some(selectable)) return;
  let i = top.sel;
  do { i = (i + d + rows.length) % rows.length; } while (!selectable(rows[i]));
  top.sel = i;
  render();
}

function activate() {
  const r = rows[stack[stack.length - 1].sel];
  if (!r) return;
  if (r.type === 'link') { stack.push({ page: r.to, sel: 0 }); render(); }
  else if (r.type === 'action') r.run();
  else if (r.type === 'toggle') r.set(!r.get());
  else if (r.type === 'choice') r.run();
  else if (r.type === 'input') { editing = true; render(); }
}

// Keys that close the menu do it when let go: closing on the press gives the game back the keyboard with the key
// still down, and the game takes the release (Esc opened its pause menu).
let closeOnUp = null;

function back(key) {
  if (stack.length > 1) { stack.pop(); render(); } else closeOnUp = key || 'Backspace';
}

function close() {
  $('menu').hidden = true;
  editing = false;
  post('close');
}

window.addEventListener('keydown', (e) => {
  if ($('menu').hidden || editing) return;
  const r = rows[stack[stack.length - 1].sel];
  switch (e.key) {
    case 'ArrowUp': move(-1); break;
    case 'ArrowDown': move(1); break;
    case 'ArrowLeft':
    case 'ArrowRight': {
      const d = e.key === 'ArrowLeft' ? -1 : 1;
      if (r && r.type === 'choice') { r.change(d); render(); }
      else if (r && r.type === 'toggle' && r.get() !== d > 0) r.set(d > 0);
      else if (d < 0) back(e.key);
      else if (r && r.type === 'link') activate();
      break;
    }
    case 'Enter':
    case ' ': activate(); break;
    case 'Backspace': back(e.key); break;
    case 'Escape': closeOnUp = e.key; break;
    case 'Delete': if (r && r.forget) r.forget(); break;
    default:
      if (S && e.key === (S.key || 'F1')) closeOnUp = e.key;
      else return;
  }
  e.preventDefault();
});

window.addEventListener('keyup', (e) => {
  if (closeOnUp && e.key === closeOnUp) {
    closeOnUp = null;
    e.preventDefault();
    if (!$('menu').hidden) close();
  }
});

window.addEventListener('message', (e) => {
  const m = e.data || {};
  if (m.type === 'open') {
    S = m.state;
    stack = [{ page: 'main', sel: 0 }];
    if (S.world) { pick.hour = S.world.hour; pick.minute = [0, 15, 30, 45].reduce((a, b) => (Math.abs(b - S.world.minute) < Math.abs(a - S.world.minute) ? b : a)); }
    $('menu').hidden = false;
    render();
  } else if (m.type === 'close') {
    $('menu').hidden = true;
    editing = false;
  } else if (m.type === 'state') {
    S = m.state;
    render();
  } else if (m.type === 'toast') {
    toast(m.text, m.kind);
  }
});
