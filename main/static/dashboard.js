// Dashboard page (/): renders /status as cards, re-fetched every REFRESH_MS
// while the tab is visible, plus the firmware update chip.

(function () {
  // Values from config.h, passed in as data- attributes on this script's tag
  const cfg = document.currentScript.dataset;
  const REFRESH_MS = Number(cfg.refreshMs);

  const esc = s => {
    const e = document.createElement('i');
    e.textContent = s;
    return e.innerHTML;
  };
  const pill = s =>
    '<span class="pill ' + (s === 'Off' ? 'off' : /^Auto/.test(s) ? 'auto' : '') + '">' + esc(s) + '</span>';
  // k is escaped here; v is HTML the caller has built (escaping any device strings)
  const row = (k, v, sub, mono) =>
    '<li><span>' + esc(k) +
    (sub ? '<span class="sub' + (mono ? ' mono' : '') + '">' + esc(sub) + '</span>' : '') +
    '</span><span>' + v + '</span></li>';
  const rows = r => r ? '<ul class="rows">' + r + '</ul>' : '';
  const card = (icon, title, body) =>
    '<section class="card"><h2><i class="i i-' + icon + '" aria-hidden="true"></i>' + title + '</h2>' +
    body + '</section>';

  function render(d) {
    // Readings are always °C on the bus; the scale only sets how the
    // Touchscreen displays them, so convert to match it.
    const F = d.temperature.scale === 'Fahrenheit';
    const t = v => F ? Math.round(v * 9 / 5 + 32) + '°F' : v + '°C';
    const out = [];

    // Temperature: the first connected sensor large, the rest and the heaters as rows
    const temps = [];
    d.devices.forEach(dv => {
      if (!('temperature1' in dv)) return;
      const multi = 'temperature2' in dv;
      [1, 2].forEach(n => {
        if (n === 2 && !multi) return;
        temps.push({
          name: dv.name + (multi ? ' sensor ' + n : ''),
          on: dv['temperature' + n + '_connected'],
          v: dv['temperature' + n],
        });
      });
    });
    const main = temps.find(x => x.on);
    let h = '',
      r = '';
    if (main) h += '<div class="big">' + t(main.v) + '</div><p class="muted small">' + esc(main.name) + '</p>';
    temps.forEach(x => {
      if (x !== main) r += row(x.name, x.on ? t(x.v) : '<span class="muted">Not connected</span>');
    });
    d.heaters.forEach(ht => {
      const sp = 'pool_setpoint' in ht
        ? (F
          ? 'Pool ' + ht.pool_setpoint_f + '°F · Spa ' + ht.spa_setpoint_f + '°F'
          : 'Pool ' + ht.pool_setpoint + '°C · Spa ' + ht.spa_setpoint + '°C')
        : '';
      // While On, whether the heater is heating now or holding at the setpoint
      const run = ht.state === 'On' && 'heating' in ht
        ? ' <span class="muted small">' + (ht.heating ? 'Heating' : 'Idle') + '</span>'
        : '';
      r += row('Heater ' + (ht.index + 1), (ht.state ? pill(ht.state) : '') + run, sp);
    });
    h += rows(r);
    if (h) out.push(card('temp', 'Temperature', h));

    // Water chemistry
    const c = d.chlorinator;
    h = '';
    r = '';
    const met = (v, u, lbl, sp) =>
      '<div class="metric"><b>' + (v != null ? v + (u ? '<small> ' + u + '</small>' : '') : '—') + '</b>' +
      '<span class="muted small">' + lbl + (sp != null ? ' · target ' + sp : '') + '</span></div>';
    const ph = v => v != null ? v.toFixed(1) : v;
    if (c.ph_reading != null || c.ph_setpoint != null || c.orp_reading != null || c.orp_setpoint != null)
      h += '<div class="metrics">' + met(ph(c.ph_reading), '', 'pH', ph(c.ph_setpoint)) +
        met(c.orp_reading, 'mV', 'ORP', c.orp_setpoint) + '</div>';
    const rng = (lo, hi, u) => (lo != null ? lo + u : '—') + ' – ' + (hi != null ? hi + u : '—');
    if (c.ph_lowest != null || c.ph_highest != null)
      r += row('pH range measured', rng(c.ph_lowest, c.ph_highest, ''));
    if (c.orp_lowest != null || c.orp_highest != null)
      r += row('ORP range measured', rng(c.orp_lowest, c.orp_highest, ' mV'));
    if (c.cell_running_time != null) r += row('Cell running time', c.cell_running_time + ' h');
    if (c.low_salt_cell_running_time != null)
      r += row('Low salt cell running time', c.low_salt_cell_running_time + ' h');
    if (c.previous_day_cell_load != null) r += row('Previous day cell load', c.previous_day_cell_load + '%');
    if (c.chlor_output_level != null) r += row('Chlorine output level', c.chlor_output_level);
    h += rows(r);
    if (h) out.push(card('droplet', 'Water chemistry', h));

    // Equipment
    r = '';
    const p = d.pump || {};
    d.channels.forEach(x => r += row(x.name || x.type, pill(x.state)));
    (d.valves || []).forEach(x => r += row(x.name, pill(x.state)));
    if (p.speed_rpm != null) r += row('Pump speed', p.speed_rpm + ' rpm');
    if (p.power_watts != null) r += row('Pump power', p.power_watts + ' W');
    if (r) out.push(card('fan', 'Equipment', rows(r)));

    // Lighting
    r = '';
    d.lighting.forEach(z => {
      let s = z.state;
      if (z.active && z.color) s += ' · ' + z.color;
      r += row(z.name || 'Zone ' + z.zone, pill(s));
    });
    if (d.multicolor_light_type) r += row('Multicolor light type', esc(d.multicolor_light_type));
    if (r) out.push(card('bulb', 'Lighting', rows(r)));

    // Timers
    r = '';
    (d.timers || []).forEach(x =>
      r += row(x.start + ' – ' + x.stop, '<span class="mono small muted">' + esc(x.days) + '</span>', 'Timer ' + x.num));
    if (r) out.push(card('clock', 'Timers', rows(r)));

    // Devices seen on the bus, this bridge included
    r = '';
    d.devices.forEach(dv =>
      r += row(dv.name, dv.firmware_version ? 'v' + esc(dv.firmware_version) : '<span class="muted">—</span>',
        dv.address, true));
    if (r) out.push(card('cpu', 'Devices', rows(r)));

    $('cards').innerHTML = out.length
      ? out.join('')
      : '<p class="muted">No pool data yet. Readings appear here as the controller reports them on the bus.</p>';
    $('mode').innerHTML =
      (d.mode ? '<span class="pill auto">' + esc(d.mode) + ' mode</span>' : '') +
      (d.service_mode ? ' <span class="pill warn">Service mode</span>' : '');
    const age = d.time_since_last_update;
    $('updated').textContent = !age || age === 'Never' ? 'No bus data yet' : 'Bus updated ' + age;
  }

  let busy = false;
  function load() {
    if (busy || document.hidden) return;
    busy = true;
    fetchJson('/status')
      .then(d => {
        render(d);
        $('err').hidden = true;
      })
      .catch(e => showAlert($('err'), "Couldn't load pool status: " + e.message, 'danger'))
      .finally(() => {
        busy = false;
      });
  }
  load();
  setInterval(load, REFRESH_MS);
  document.addEventListener('visibilitychange', load);

  fetchJson('/update/check')
    .then(u => {
      const c = $('fw-chip');
      if (u.update_available) c.innerHTML = '<span class="dot warn"></span>Update available: ' + esc(u.latest);
      else if (u.checked) c.innerHTML = '<span class="dot ok"></span>Firmware up to date';
      else return;
      c.hidden = false;
    })
    .catch(() => {});
})();
