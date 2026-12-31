// Pool Controller web UI: helpers shared by several pages. Loaded without
// defer in <head>, so each page's own script (static/<page>.js, linked at the
// end of the page) can call these as it runs.

const $ = id => document.getElementById(id);

// A new <tag> element, with text `txt` and class `cls` if given.
function mkEl(tag, txt, cls) {
  const el = document.createElement(tag);
  if (txt !== undefined) el.textContent = txt;
  if (cls) el.className = cls;
  return el;
}

// fetch(url, init) resolving to the parsed JSON reply. It rejects on a
// network error and on an HTTP error status ("HTTP 403"): the device's error
// replies are plain text, so parsing them would only report a JSON syntax
// error. With `ms`, it also rejects ("Timed out") if the reply takes longer;
// leave it out where a slow reply must not count as a failure.
function fetchJson(url, init, ms) {
  let t;
  if (ms) {
    const ac = new AbortController();
    t = setTimeout(() => ac.abort(new Error('Timed out')), ms);
    init = Object.assign({}, init, { signal: ac.signal });
  }
  return fetch(url, init)
    .then(r => {
      if (!r.ok) throw new Error('HTTP ' + r.status);
      return r.json();
    })
    .finally(() => clearTimeout(t));
}

// Show `msg` in the alert box `el`; variant is 'success', 'warning', 'danger'
// or omitted for a neutral box.
function showAlert(el, msg, variant) {
  el.textContent = msg;
  if (variant) el.setAttribute('data-variant', variant);
  else el.removeAttribute('data-variant');
  el.hidden = false;
}

// Every action that restarts the device asks first with confirmRestart(),
// then shows restartReload() once the device has accepted it.

// Confirm an action that restarts the device: `question`, then a line saying
// so. Returns true to go ahead.
function confirmRestart(question) {
  return confirm(question + '\n\nThe device will restart.');
}

// Count down while the device restarts, then reload this page, or open `url`
// when the device comes back at a different address (after a WiFi change).
// `msg` says what was done, e.g. "Saved."; it may be omitted.
function restartReload(el, msg, url) {
  const lead = msg ? msg + ' ' : '';
  let n = 15;
  const show = () => showAlert(el, lead + 'The device is restarting; this page ' +
    (url ? 'opens ' + url : 'reloads') + ' in ' + n + ' s.', 'success');
  show();
  const timer = setInterval(() => {
    if (--n > 0) { show(); return; }
    clearInterval(timer);
    showAlert(el, lead + 'The device is restarting; ' + (url ? 'opening ' + url : 'reloading') + '\u2026', 'success');
    if (url) location.href = url; else location.reload();
  }, 1000);
}

// Shared by the settings switches: POST <url>?enabled=0|1 on change, then
// show the setting the device reports, or revert on failure. The status box
// is the element with id <id>Status.
function bindToggle(id, url) {
  const c = $(id);
  const s = $(id + 'Status');
  c.addEventListener('change', function () {
    const want = c.checked;
    c.disabled = true;
    s.hidden = true;
    fetchJson(url + '?enabled=' + (want ? 1 : 0), { method: 'POST' })
      .then(d => {
        if (!d.success) throw new Error();
        c.checked = d.enabled;
      })
      .catch(() => {
        c.checked = !want;
        showAlert(s, 'Could not save the setting.', 'danger');
      })
      .finally(() => { c.disabled = false; });
  });
}

function pad2(n) { return String(n).padStart(2, '0'); }

// A date and time for display, in local time with the zone, e.g.
// "22/11/2026, 13:00:54 GMT+11". Every page shows times this way.
function fmtDateTime(d) {
  return d.toLocaleString('en-GB', {
    day: '2-digit', month: '2-digit', year: 'numeric',
    hour: '2-digit', minute: '2-digit', second: '2-digit',
    hour12: false, timeZoneName: 'short'
  });
}

// File name for a download: <prefix>-YYYYMMDD-HHMMSS.<ext>, in local time
// at `d` (default now).
function stampedName(prefix, ext, d) {
  d = d || new Date();
  return prefix + '-' + d.getFullYear() + pad2(d.getMonth() + 1) + pad2(d.getDate()) + '-' +
    pad2(d.getHours()) + pad2(d.getMinutes()) + pad2(d.getSeconds()) + '.' + ext;
}

// Make the link `id` save its same-origin JSON target as a timestamped file
// rather than opening it. The name is set at click time, so it's current.
function bindJsonDownload(id, prefix) {
  const a = $(id);
  a.addEventListener('click', function () { a.download = stampedName(prefix, 'json'); });
}

// /status message_counts as text, e.g.
// "118,439 decoded, 4,136 unknown (96.6% decoded)".
function messageSummary(mc) {
  const tot = mc.decoded + mc.unknown;
  return mc.decoded.toLocaleString() + ' decoded, ' + mc.unknown.toLocaleString() + ' unknown' +
    (tot > 0 ? ' (' + (mc.decoded / tot * 100).toFixed(1) + '% decoded)' : '');
}

// /status resyncs as text: the total, then each non-zero reason, e.g.
// "44 (6 no-start, 38 header-checksum)".
function resyncSummary(rs) {
  const parts = Object.keys(rs).filter(k => k !== 'total' && rs[k])
    .map(k => rs[k] + ' ' + k.replace(/_/g, '-'));
  return (rs.total || 0) + (parts.length ? ' (' + parts.join(', ') + ')' : '');
}

// Opens and closes the sidebar on narrow screens. This was the only part of
// oat.min.js the pages used; Oat's CSS still lays out the sidebar from the
// data-sidebar-open attribute.
document.addEventListener('click', function (e) {
  const t = e.target.closest('[data-sidebar-toggle]');
  if (t) t.closest('[data-sidebar-layout]')?.toggleAttribute('data-sidebar-open');
});

// Every password box gets an eye button that shows what has been typed, to
// check it on a phone keyboard. Run once the page's HTML has been parsed.
function addPasswordToggles() {
  document.querySelectorAll('input[type=password]').forEach(input => {
    const box = mkEl('div', undefined, 'pw');
    const btn = mkEl('button', undefined, 'pw-toggle');
    const icon = mkEl('span', undefined, 'i i-eye');
    btn.type = 'button';
    btn.setAttribute('aria-label', 'Show password');
    btn.setAttribute('aria-pressed', 'false');
    btn.appendChild(icon);
    // Keep focus, and so the phone's keyboard, in the box
    btn.addEventListener('pointerdown', function (e) {
      e.preventDefault();
    });
    btn.addEventListener('click', function () {
      const show = input.type === 'password';
      input.type = show ? 'text' : 'password';
      btn.setAttribute('aria-pressed', String(show));
      icon.className = show ? 'i i-eye-off' : 'i i-eye';
    });
    // A phone keyboard must not "correct" a password while it is shown
    input.setAttribute('autocapitalize', 'none');
    input.setAttribute('autocorrect', 'off');
    input.spellcheck = false;
    input.replaceWith(box);
    box.append(input, btn);
  });
}

document.addEventListener('DOMContentLoaded', addPasswordToggles);
