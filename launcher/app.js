// The VI:MP window. It knows nothing about the game: it asks `host` for everything, the program that shows it
// (vimp.exe with a WebView). Without a host (opened in a browser) it uses sample data, for design work.
//
// Contract with the host (docs/IDENTITY.md):
//   host -> window:  window.vimp.state({ profile, game, client, vicehook, servers: [...] })
//                    window.vimp.server({ id, ...fields })        one server that changed (ping, players)
//                    window.vimp.notice({ kind: 'ok'|'bad'|'info', text })   a short notice, bottom left
//   window -> host:  { cmd: 'play', id } | { cmd: 'direct', addr } | { cmd: 'fav', id, on, name }
//                    { cmd: 'copy', text } | { cmd: 'win', what: 'min'|'max'|'close'|'drag' } | { cmd: 'host' }
//                    { cmd: 'refresh' } | { cmd: 'ready' } | { cmd: 'settings', name, larp, game, resolution, ... }
//                    { cmd: 'profile', name, remove } | { cmd: 'browse', what: 'larp'|'game' }
//   host -> window:  window.vimp.picked({ what, path })   the file picked after 'browse'
(() => {
  const $ = (s) => document.querySelector(s);
  const esc = (s) => String(s ?? '').replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
  const webview = window.chrome && window.chrome.webview;
  const send = (m) => (window.ipc ? window.ipc.postMessage(JSON.stringify(m)) : webview ? webview.postMessage(m) : console.log('to host:', m));

  const MODES = { rp: ['Roleplay', 'rp'], free: ['Freeroam', 'free'], races: ['Racing', 'races'] };
  const FILTERS = [
    ['all', 'All', () => true], ['rp', 'Roleplay', (s) => s.mode === 'rp'], ['free', 'Freeroam', (s) => s.mode === 'free'],
    ['races', 'Racing', (s) => s.mode === 'races'], ['room', 'Has room', (s) => s.players < s.slots],
    ['open', 'No password', (s) => !s.locked],
  ];
  const st = { servers: [], sel: null, view: 'all', filter: 'all', q: '', info: {} };

  const pingClass = (p) => (p == null ? '' : p < 80 ? 'p-ok' : p < 160 ? 'p-warn' : 'p-bad');
  const alive = (s) => s.ping != null;

  function visible() {
    const f = FILTERS.find((x) => x[0] === st.filter)[2];
    const q = st.q.trim().toLowerCase();
    return st.servers
      .filter((s) => (st.view === 'favorites' ? s.fav : st.view === 'recent' ? s.recent : st.view === 'mine' ? s.local : true))
      .filter(f)
      .filter((s) => !q || [s.name, s.sub, s.addr, ...(s.resources || [])].join(' ').toLowerCase().includes(q))
      .sort((a, b) => alive(b) - alive(a) || !!b.fav - !!a.fav || b.players - a.players);
  }

  function drawList() {
    const rows = visible();
    if (!rows.some((s) => s.id === st.sel)) st.sel = rows.length ? rows[0].id : null;
    $('#rows').innerHTML = rows.map((s) => {
      const m = MODES[s.mode] || [s.mode || '', ''];
      const full = s.players >= s.slots;
      return `<tr data-id="${esc(s.id)}" class="${s.id === st.sel ? 'sel' : ''} ${alive(s) ? '' : 'offline'}">
        <td><span class="fav ${s.fav ? 'on' : ''}" data-fav>${s.fav ? '★' : '☆'}</span></td>
        <td class="name"><b>${esc(s.name)}</b>${s.locked ? '<span class="lock">LOCKED</span>' : ''}<small>${esc(s.sub || s.addr)}</small></td>
        <td class="mode ${m[1]}">${esc(m[0])}</td>
        <td><div class="players"><span class="num">${alive(s) ? `${s.players}<em>/${s.slots}</em>` : '–'}</span>
          <div class="slots ${full ? 'full' : ''}"><i style="width:${alive(s) ? Math.round((100 * s.players) / Math.max(1, s.slots)) : 0}%"></i></div></div></td>
        <td class="r"><span class="ping ${pingClass(s.ping)}">${alive(s) ? `${s.ping}<small>ms</small>` : '–'}</span></td></tr>`;
    }).join('');
    $('#empty').hidden = rows.length > 0;
    const on = st.servers.filter(alive);
    $('#count').textContent = `${on.length} online · ${on.reduce((n, s) => n + s.players, 0)} playing`;
    $('#filters').innerHTML = FILTERS.map((f) => `<span data-f="${f[0]}" class="${f[0] === st.filter ? 'on' : ''}">${f[1]}</span>`).join('');
    drawDetail();
  }

  function drawDetail() {
    const s = st.servers.find((x) => x.id === st.sel);
    const d = $('#detail');
    if (!s) { d.innerHTML = ''; return; }
    const m = MODES[s.mode] || [s.mode || '', ''];
    const can = alive(s) && s.players < s.slots;
    const res = s.resources || [];
    const who = s.who || [];
    d.innerHTML = `
      <div class="photo" style="${s.photo ? `background-image:url('${esc(s.photo)}')` : ''}"><div class="over"><div class="mode">${esc([m[0], s.language].filter(Boolean).join(' · '))}</div><h2>${esc(s.name)}</h2></div></div>
      <div class="stripe"><i></i><i></i><i></i></div>
      <div class="body-pane">
        <div class="stats">
          <div><small>Players</small><b>${alive(s) ? `${s.players}<em>/${s.slots}</em>` : '–'}</b></div>
          <div><small>Ping</small><b class="${pingClass(s.ping)}">${alive(s) ? `${s.ping}<em> ms</em>` : '–'}</b></div>
          <div><small>Resources</small><b>${res.length}</b></div>
        </div>
        <p>${esc(s.description || (alive(s) ? 'This server has no description.' : 'No answer. It may be off or behind a firewall.'))}</p>
        ${res.length ? `<div><h3>Resources it downloads</h3><div class="resources">${res.slice(0, 5).map((r) => `<span>${esc(r)}</span>`).join('')}${res.length > 5 ? `<span>+${res.length - 5}</span>` : ''}</div></div>` : ''}
        ${who.length ? `<div><h3>Playing now</h3><div class="who">${who.slice(0, 5).map((p) => `<div>${esc(p.name)} <span>${p.ping} ms</span></div>`).join('')}${s.players > 5 ? `<div>and ${s.players - 5} more</div>` : ''}</div></div>` : ''}
      </div>
      <div class="enter">
        <div class="connect ${can ? '' : 'no'}" id="connect"><span>${!alive(s) ? 'No answer' : can ? 'Connect' : 'Full'}</span><small>${can ? 'ENTER' : ''}</small></div>
        <div class="btn2" id="copy">Copy IP</div>
      </div>`;
  }

  // ---- settings ----
  const OPTS = {
    resolution: [['', "larp's default"], ['1920x1080', '1920 × 1080'], ['2560x1440', '2560 × 1440'], ['3440x1440', '3440 × 1440'], ['3840x2160', '3840 × 2160']],
    upscaler: [['', "larp's default"], ['off', 'Off'], ['dlss', 'DLSS'], ['fsr', 'FSR'], ['dittosr', 'DittoSR']],
    quality: [['', "larp's default"], ['native', 'Native'], ['quality', 'Quality'], ['balanced', 'Balanced'], ['performance', 'Performance'], ['ultra-performance', 'Ultra performance']],
    fg: [['', "larp's default"], ['off', 'Off'], ['2x', '2×'], ['3x', '3×'], ['4x', '4×']],
    controls: [['', "larp's default"], ['mnk', 'Mouse and keyboard'], ['pad', 'Controller']],
  };
  // In game (the client's vimp.ini; the game's F2 menu has the same rows and picks a change up while playing).
  const ONOFF = [['1', 'On'], ['0', 'Off']];
  const PCT = (vs) => vs.map((v) => [String(v), Math.round(v * 100) + '%']);
  const GAME = [
    ['debug', 'Debug panel', ONOFF, 'The network and sync panel, top left.'],
    ['tags', 'Name tags', ONOFF],
    ['tag_range', 'Name tag distance', [50, 100, 150, 250, 500].map((v) => [String(v), v + ' m'])],
    ['players_list', 'Player list', ONOFF],
    ['notices', 'Notices', ONOFF],
    ['chat', 'Text chat', ONOFF],
    ['ui_scale', 'Interface size', PCT([0.75, 0.9, 1, 1.1, 1.25, 1.5])],
    ['voice', 'Voice chat', ONOFF],
    ['voice_mode', 'Talk', [['ptt', 'Push to talk'], ['open', 'Open microphone']]],
    ['voice_volume', 'Voice volume', PCT([0, 0.25, 0.5, 0.75, 1, 1.25, 1.5, 2])],
    ['mic_gain', 'Microphone gain', PCT([0.5, 0.75, 1, 1.5, 2, 3])],
  ];
  const gamePick = (g, [k, label, opts, hint]) => {
    const cur = g[k] ?? '';
    const list = opts.some(([val]) => val === cur) || cur === '' ? opts : [[cur, cur], ...opts];
    return `<div class="row"><label for="g-${k}">${label}</label>
      <select id="g-${k}" data-game>${list.map(([val, l]) => `<option value="${esc(val)}" ${cur === val ? 'selected' : ''}>${esc(l)}</option>`).join('')}</select><span></span>
      ${hint ? `<div class="hint">${hint}</div>` : ''}</div>`;
  };
  function drawSettings() {
    const v = st.info.settings || {};
    const text = (k, label, hint, browse) => `<div class="row"><label for="s-${k}">${label}</label>
      <label class="field"><input id="s-${k}" value="${esc(v[k])}" spellcheck="false"></label>${browse ? `<div class="btn2" data-browse="${k}">Browse</div>` : '<span></span>'}
      ${hint ? `<div class="hint">${hint}</div>` : ''}</div>`;
    const pick = (k, label, hint) => `<div class="row"><label for="s-${k}">${label}</label>
      <select id="s-${k}">${OPTS[k].map(([val, l]) => `<option value="${val}" ${(v[k] || '') === val ? 'selected' : ''}>${esc(l)}</option>`).join('')}</select><span></span>
      ${hint ? `<div class="hint">${hint}</div>` : ''}</div>`;
    $('#settings').innerHTML = `<h1>Settings</h1>
      <h2>Profile</h2>${text('name', 'Name', 'Shown over your head and in the player list.')}
      <h2>Game</h2>${text('larp', 'larp folder', 'The folder with bin\\larp.exe.', true)}${text('game', 'Game', 'game_scarlett_master.exe. Empty: the one larp knows (game-dir.txt).', true)}
      <h2>Graphics and controls</h2>${pick('resolution', 'Resolution')}${pick('upscaler', 'Upscaler')}${pick('quality', 'Upscaler quality')}
      ${pick('fg', 'Frame generation', 'Needs DLSS or FSR.')}${pick('controls', 'Controls')}
      <h2>In game</h2>${v.ingame ? '<div class="hint">Also in the game: F2. Saving here changes a running game within a second.</div>' + GAME.map((r) => gamePick(v.ingame, r)).join('') : '<div class="hint">Pick the larp folder first: these live in its mods\\vimp.ini.</div>'}
      <div class="save"><div class="connect" id="s-save"><span>Save</span></div></div>`;
  }
  const saveSettings = () => {
    const m = { cmd: 'settings' };
    ['name', 'larp', 'game', 'resolution', 'upscaler', 'quality', 'fg', 'controls'].forEach((k) => { m[k] = $(`#s-${k}`).value; });
    document.querySelectorAll('[data-game]').forEach((el) => { m[el.id.slice(2)] = el.value; });
    send(m);
  };

  // ---- profiles ----
  function drawProfiles() {
    const cur = st.info.profile;
    $('#profiles').innerHTML = (st.info.profiles || [cur]).map((p) => `<div class="who-row ${p === cur ? 'on' : ''}" data-profile="${esc(p)}">
      <div class="av">${esc(p.charAt(0).toUpperCase())}</div><b>${esc(p)}</b>${p === cur ? '' : '<span class="x" data-remove>✕</span>'}</div>`).join('')
      + '<label class="field"><input id="new-profile" placeholder="New profile, then Enter" spellcheck="false" maxlength="24"></label>';
  }

  function drawFooter() {
    const i = st.info;
    $('#profile').textContent = i.profile || 'Player';
    $('#av').textContent = (i.profile || '?').trim().charAt(0).toUpperCase();
    $('#footer').innerHTML = `
      <span><i class="p" style="${i.game ? '' : 'background:var(--danger)'}"></i>${i.game ? `Game found · <b>${esc(i.game)}</b>` : 'Game not found: pick the larp folder in Settings'}</span>
      ${i.client ? `<span>Client <b>${esc(i.client)}</b></span>` : ''}${i.vicehook ? `<span>ViceHook <b>${esc(i.vicehook)}</b></span>` : ''}
      <span class="end">Fan project, not affiliated with Rockstar Games or Take-Two</span>`;
  }

  const connect = () => { const s = st.servers.find((x) => x.id === st.sel); if (s && alive(s) && s.players < s.slots) send({ cmd: 'play', id: s.id }); };
  const direct = () => { const a = $('#direct').value.trim(); if (a) send({ cmd: 'direct', addr: a }); };

  document.addEventListener('click', (e) => {
    const t = e.target;
    const tr = t.closest('tr[data-id]');
    if (t.closest('[data-fav]') && tr) {
      const s = st.servers.find((x) => x.id === tr.dataset.id); s.fav = !s.fav; send({ cmd: 'fav', id: s.id, on: s.fav, name: s.name }); drawList(); return;
    }
    if (tr) { st.sel = tr.dataset.id; drawList(); return; }
    if (t.closest('[data-f]')) { st.filter = t.closest('[data-f]').dataset.f; drawList(); return; }
    const nav = t.closest('#nav a');
    if (nav) {
      st.view = nav.dataset.view;
      document.querySelectorAll('#nav a').forEach((a) => a.classList.toggle('on', a === nav));
      $('#title').textContent = nav.textContent;
      const set = st.view === 'settings';
      document.querySelector('main').classList.toggle('only-settings', set); $('#settings').hidden = !set;
      if (set) drawSettings(); else drawList();
      return;
    }
    if (t.closest('#s-save')) return saveSettings();
    const br = t.closest('[data-browse]'); if (br) return send({ cmd: 'browse', what: br.dataset.browse });
    const pr = t.closest('[data-profile]');
    if (pr) { send({ cmd: 'profile', name: pr.dataset.profile, remove: !!t.closest('[data-remove]') }); $('#profiles').hidden = true; return; }
    if (t.closest('#profiles')) return;
    if (t.closest('#profile-btn')) { drawProfiles(); $('#profiles').hidden = !$('#profiles').hidden; if (!$('#profiles').hidden) $('#new-profile').focus(); return; }
    $('#profiles').hidden = true;
    if (t.closest('#connect')) return connect();
    if (t.closest('#copy')) { const s = st.servers.find((x) => x.id === st.sel); if (s) send({ cmd: 'copy', text: s.addr }); return; }
    if (t.closest('#btn-direct')) return direct();
    if (t.closest('#btn-host')) return send({ cmd: 'host' });
    const w = t.closest('[data-win]'); if (w) send({ cmd: 'win', what: w.dataset.win });
  });
  document.addEventListener('dblclick', (e) => {
    if (e.target.closest('tr[data-id]')) return connect();
    if (e.target.closest('.titlebar') && !e.target.closest('nav, .profile, .win')) send({ cmd: 'win', what: 'max' });
  });
  // The title bar moves the window (the host has no frame of its own).
  document.addEventListener('mousedown', (e) => {
    if (e.button === 0 && e.detail === 1 && e.target.closest('.titlebar') && !e.target.closest('nav, .profile, .win')) send({ cmd: 'win', what: 'drag' });
  });
  $('#search').addEventListener('input', (e) => { st.q = e.target.value; drawList(); });
  document.addEventListener('keydown', (e) => {
    if (e.ctrlKey && e.key.toLowerCase() === 'k') { e.preventDefault(); $('#search').focus(); return; }
    if (e.target.id === 'direct') { if (e.key === 'Enter') direct(); return; }
    if (e.target.id === 'new-profile') {
      if (e.key === 'Enter' && e.target.value.trim()) { send({ cmd: 'profile', name: e.target.value.trim() }); $('#profiles').hidden = true; }
      if (e.key === 'Escape') $('#profiles').hidden = true;
      return;
    }
    if (st.view === 'settings') return;
    if (e.key === 'Enter') return connect();
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
      const v = visible(); const i = v.findIndex((s) => s.id === st.sel);
      const n = v[Math.min(v.length - 1, Math.max(0, i + (e.key === 'ArrowDown' ? 1 : -1)))];
      if (n) { st.sel = n.id; drawList(); e.preventDefault(); }
    }
  });

  window.vimp = {
    state(e) { st.info = e; st.servers = e.servers || []; drawFooter(); drawList(); },
    picked(p) { const i = $(`#s-${p.what}`); if (i) i.value = p.path; },
    notice(n) {
      const el = document.createElement('div');
      el.className = `toast ${n.kind || 'info'}`; el.textContent = n.text;
      $('#toasts').appendChild(el);
      setTimeout(() => { el.classList.add('gone'); setTimeout(() => el.remove(), 450); }, n.kind === 'bad' ? 9000 : 5000);
    },
    server(s) { const i = st.servers.findIndex((x) => x.id === s.id); if (i < 0) st.servers.push(s); else Object.assign(st.servers[i], s); drawList(); },
  };

  if (webview) { webview.addEventListener('message', (e) => { const m = e.data; if (m && window.vimp[m.fn]) window.vimp[m.fn](m.arg); }); send({ cmd: 'ready' }); }
  else {
    // Sample data.
    window.vimp.state({ profile: 'Alex', game: 'larp 1.3.0 · GTA VI 1.0.2.1', client: 'vimp.asi 0.1 installed', vicehook: '0.3.2', servers: [
      { id: 'home', name: 'Home', addr: '192.168.1.10:7788', sub: '192.168.1.10:7788 · local network', mode: 'free', players: 3, slots: 32, ping: 2, fav: true, recent: true },
      { id: 'leonida', name: 'Leonida Roleplay', addr: '203.0.113.7:7788', sub: 'pma-voice · economy · jobs', mode: 'rp', language: 'English', players: 48, slots: 64, ping: 38, fav: true, recent: true,
        description: 'Roleplay across all of Leonida. Proximity voice, radio and phone. Bring your character or make one when you arrive.',
        resources: ['pma-voice', 'chat', 'spawnmanager', 'economy', 'jobs', ...Array(18).fill('x')],
        who: [{ name: 'Lucia', ping: 12 }, { name: 'Mateo', ping: 44 }, { name: 'Sofia', ping: 31 }, { name: 'Tomas R.', ping: 58 }, { name: 'Vale', ping: 27 }] },
      { id: 'ocean', name: 'Ocean Beach Freeroam', addr: '203.0.113.9:7788', sub: 'no police · free cars · events every hour', mode: 'free', players: 31, slots: 48, ping: 61 },
      { id: 'drag', name: 'Port Gellhorn Drag Club', addr: '203.0.113.3:7788', sub: 'quarter-mile races · leaderboard', mode: 'races', players: 16, slots: 16, ping: 112, locked: true },
      { id: 'grass', name: 'Grassrivers Survival', addr: '198.51.100.2:7788', sub: 'swamp · survival', mode: 'Survival', players: 22, slots: 40, ping: 148 },
      { id: 'nights', name: 'Vice City Nights', addr: '198.51.100.1:7788', sub: 'serious roleplay · waiting list', mode: 'rp', players: 20, slots: 64, ping: 203 },
      { id: 'local', name: 'Test server', addr: '127.0.0.1:7799', sub: '127.0.0.1:7799 · this PC', mode: 'free', players: 3, slots: 8, ping: 0, recent: true },
      { id: 'keys', name: 'Keys Cruisers', addr: '198.51.100.22:7788', sub: 'no answer since yesterday', mode: 'free', players: 0, slots: 32, ping: null, fav: true },
    ] });
  }
})();
