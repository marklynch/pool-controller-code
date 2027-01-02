// Debug log page (/log_view). Lines arrive over the /ws/log WebSocket (see
// web_log.c). The capture lives only in this page's memory and is downloaded
// as a Blob: nothing is stored on the device or in browser storage.

(function () {
  // Values from config.h, passed in as data- attributes on this script's tag
  const cfg = document.currentScript.dataset;
  const CAP = Number(cfg.browserMaxLines),
    SHOW = Number(cfg.displayMaxLines);
  const KEEPALIVE_MS = Number(cfg.keepaliveMs),
    RSSI_WEAK_DBM = Number(cfg.rssiWeakDbm);
  const RAW_MAX_BYTES = Number(cfg.rawMaxBytes),
    TX_PREFIX = cfg.txPrefix;

  const lines = [];
  let bytes = 0,
    trimmed = 0,
    partial = '',
    paused = false,
    filter = '',
    ws = null,
    everOpen = false,
    state = 'Connecting…';
  let captureStart = new Date(),
    gaps = 0,
    reconnects = 0,
    failures = 0;
  const logEl = $('log'),
    statEl = $('log-status'),
    txBtn = $('tx-btn'),
    txHex = $('tx-hex');

  function matches(l) {
    return !filter || l.toLowerCase().includes(filter);
  }

  function fmtSize(b) {
    return b < 1024 ? b + ' B' : b < 1048576 ? (b / 1024).toFixed(1) + ' KB' : (b / 1048576).toFixed(1) + ' MB';
  }

  function updateStatus() {
    let s = state + ' · ' + lines.length + ' lines · ' + fmtSize(bytes);
    if (trimmed) s += ' · ' + trimmed + ' oldest lines discarded (page keeps ' + CAP + ')';
    if (paused) s += ' · paused';
    statEl.textContent = s;
  }

  function lineEl(l) {
    const m = /^([EWIDV]) \(/.exec(l);
    return mkEl('span', l + '\n', m ? 'l' + m[1] : l.startsWith('--- ') ? 'lM' : '');
  }

  function render() {
    const out = [];
    for (let i = lines.length - 1; i >= 0 && out.length < SHOW; i--) {
      if (matches(lines[i])) out.push(lines[i]);
    }
    const f = document.createDocumentFragment();
    for (let i = out.length - 1; i >= 0; i--) f.appendChild(lineEl(out[i]));
    logEl.replaceChildren(f);
    logEl.scrollTop = logEl.scrollHeight;
  }

  function add(newLines) {
    for (const l of newLines) {
      lines.push(l);
      bytes += l.length + 1;
      if (/^--- \d+ lines dropped ---$/.test(l)) gaps++;
      else if (l === '--- reconnected ---') reconnects++;
    }
    if (lines.length > CAP + 1000) {
      const n = lines.length - CAP;
      for (let i = 0; i < n; i++) bytes -= lines[i].length + 1;
      lines.splice(0, n);
      trimmed += n;
    }
    if (!paused) {
      const show = newLines.filter(matches);
      if (show.length) {
        const atEnd = logEl.scrollHeight - logEl.scrollTop - logEl.clientHeight < 40;
        const f = document.createDocumentFragment();
        for (const l of show) f.appendChild(lineEl(l));
        logEl.appendChild(f);
        // Keep the rendered view bounded; when the user has scrolled up, shift
        // scrollTop by the height removed so the text they're reading stays put
        if (logEl.childNodes.length > SHOW) {
          const h = logEl.scrollHeight;
          while (logEl.childNodes.length > SHOW) logEl.firstChild.remove();
          if (!atEnd) logEl.scrollTop -= h - logEl.scrollHeight;
        }
        if (atEnd) logEl.scrollTop = logEl.scrollHeight;
      }
    }
    updateStatus();
  }

  function connect() {
    ws = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/ws/log');
    // The log arrives as binary frames that can split a character between
    // them, so decode each connection's frames as one stream
    ws.binaryType = 'arraybuffer';
    const decoder = new TextDecoder();
    ws.onopen = () => {
      if (everOpen) add(['--- reconnected ---']);
      everOpen = true;
      failures = 0;
      state = 'Live';
      txBtn.disabled = false;
      $('log-dot').className = 'dot ok';
      updateStatus();
    };
    ws.onmessage = e => {
      const parts = (partial + decoder.decode(e.data, { stream: true })).split('\n');
      partial = parts.pop();
      add(parts.map(l => l.replace(/\r$/, '')));
    };
    ws.onclose = () => {
      // A browser can't see why the device refused, and leaving this page
      // would lose the capture, so only suggest logging in
      state = 'Disconnected, retrying…' + (++failures > 3 ? ' You may need to log in again, in another tab.' : '');
      txBtn.disabled = true;
      $('log-dot').className = 'dot bad';
      updateStatus();
      ws = null;
      setTimeout(connect, 2000);
    };
    ws.onerror = () => {
      try {
        ws.close();
      } catch (_) {}
    };
  }

  setInterval(() => {
    if (ws && ws.readyState === 1) ws.send('k');
  }, KEEPALIVE_MS);

  // The device logs the send (and any parse/collision error); the frame's
  // echo then comes back decoded as an RX MSG line. The text is left in
  // the box so the same frame can be resent.
  $('tx-form').addEventListener('submit', function (e) {
    e.preventDefault();
    const v = txHex.value.trim();
    const ok = /^[0-9a-f]{2}(\s*[0-9a-f]{2})*$/i.test(v);
    if (ok) txHex.removeAttribute('aria-invalid');
    else txHex.setAttribute('aria-invalid', 'true');
    if (ok && ws && ws.readyState === 1) ws.send(TX_PREFIX + v);
  });

  $('pause-btn').addEventListener('click', function () {
    paused = !paused;
    this.querySelector('span').textContent = paused ? 'Resume' : 'Pause';
    $('pause-icon').className = 'i i-' + (paused ? 'play' : 'pause');
    if (!paused) render();
    updateStatus();
  });

  $('clear-btn').addEventListener('click', function () {
    if (lines.length && !confirm('Discard the ' + lines.length + ' captured lines?')) return;
    lines.length = 0;
    bytes = 0;
    trimmed = 0;
    gaps = 0;
    reconnects = 0;
    captureStart = new Date();
    render();
    updateStatus();
  });

  $('filter').addEventListener('input', function () {
    filter = this.value.toLowerCase();
    render();
  });

  // Download header: a '#'-commented summary from /status, fetched at
  // download time so it includes devices learned during the capture.
  // It sits above the log because the decoder replay test skips lines
  // before the first RX MSG but treats lines after one as its output.
  // SSID, IP addresses and serial numbers are left out on purpose, as
  // the file is meant to be attached to public bug reports.
  function fmtLocal(d) {
    return d.getFullYear() + '-' + pad2(d.getMonth() + 1) + '-' + pad2(d.getDate()) + ' ' +
      pad2(d.getHours()) + ':' + pad2(d.getMinutes()) + ':' + pad2(d.getSeconds());
  }

  // A UTC offset rather than the IANA zone name, which names a city.
  function fmtOff(d) {
    const o = -d.getTimezoneOffset(),
      a = Math.abs(o);
    return 'UTC' + (o < 0 ? '-' : '+') + pad2(Math.floor(a / 60)) + ':' + pad2(a % 60);
  }

  function fmtDur(ms) {
    const s = Math.floor(ms / 1000),
      d = Math.floor(s / 86400),
      h = Math.floor(s % 86400 / 3600),
      m = Math.floor(s % 3600 / 60);
    return (d ? d + 'd ' : '') + (d || h ? h + 'h ' : '') + m + 'm';
  }

  function known(v, f) {
    return v === null || v === undefined ? 'unknown' : f(v);
  }

  const yn = v => v ? 'yes' : 'no';

  function header(st, err, unk, end) {
    const h = ['Pool Controller debug log'];
    h.push('Captured:  ' + fmtLocal(captureStart) + ' to ' + fmtLocal(end) + ' (' + fmtOff(end) + ')');
    h.push('Lines:     ' + lines.length + ' (' + trimmed + ' oldest discarded by the page, ' + gaps +
      ' device gaps, ' + reconnects + ' reconnects)');
    if (!st) {
      h.push('Status:    unavailable (' + err + ')');
    } else {
      const f = st.firmware || {},
        m = st.memory || {};
      h.push('Firmware:  ' + f.version + ' (IDF ' + f.idf_version + '), built ' + f.compile_time);
      h.push('Uptime:    ' + fmtDur(st.current_ms || 0) + '   Free heap: ' + m.free_heap + ' (min ' + m.min_free_heap + ')' +
        '   WiFi RSSI: ' + known(st.wifi_rssi, v => v + ' dBm' + (v < RSSI_WEAK_DBM ? ' (weak)' : '')));
      h.push('System:    heaters ' + known(st.heaters_configured, String) + ', solar ' + known(st.has_solar, yn) +
        ', separate pool/spa modes ' + known(st.separate_pool_spa_modes, yn));
      const devs = st.devices || [];
      h.push('', 'Devices:');
      if (!devs.length) h.push('  (none seen yet)');
      const w = Math.max(4, ...devs.map(d => d.name.length));
      for (const d of devs) {
        const c = d.message_counts || {};
        h.push('  ' + d.address + '  ' + d.name.padEnd(w) + '  fw ' + String(d.firmware_version || '?').padEnd(6) +
          'decoded ' + String(c.decoded).padStart(7) + '  unknown ' + String(c.unknown).padStart(6));
      }
      h.push('', 'Message counts: ' + (st.message_counts ? messageSummary(st.message_counts) : 'unknown') +
        ', resyncs ' + resyncSummary(st.resyncs || {}));
    }
    // Unknown-message signatures, most hits first: already deduplicated,
    // so a capture arrives with its own summary of protocol gaps. Broken
    // frames are left out: this is for valid frames the decoder doesn't
    // handle yet, and resyncs are already counted above.
    h.push('');
    if (!unk.data) {
      h.push('Unknown signatures: unavailable (' + unk.err + ')');
    } else {
      const es = (unk.data.entries || []).filter(e => !e.is_error).sort((a, b) => b.hits - a.hits);
      const tot = es.reduce((s, e) => s + e.hits, 0);
      h.push('Unknown signatures (valid frames, most hits first): ' + es.length + ' held, ' + tot + ' hits');
      if (es.length) {
        const sw = Math.max(...es.map(e => e.src_name.length)),
          dw = Math.max(...es.map(e => e.dst_name.length));
        for (const e of es)
          h.push('  ' + String(e.hits).padStart(7) + '  ' + e.cmd + '  ' + e.src_name.padEnd(sw) + ' -> ' +
            e.dst_name.padEnd(dw) + '  ' + (e.payload || '(empty)') +
            (e.reason !== 'unhandled' ? '  [' + e.reason + ']' : '') +
            (e.raw_len > RAW_MAX_BYTES ? '  (truncated, ' + e.raw_len + ' bytes)' : ''));
      }
    }
    return h.map(l => l ? '# ' + l : '#').join('\n') + '\n# ---\n';
  }

  // Fetches JSON with a timeout, so a stalled request can't hold up the
  // download. Resolves to {data} or {err}, never rejects.
  function getJson(u) {
    return fetchJson(u, {}, 5000).then(data => ({ data }), e => ({ err: e.message || String(e) }));
  }

  $('dl-btn').addEventListener('click', async function () {
    const d = new Date();
    const [s, unk] = await Promise.all([getJson('/status'), getJson('/unknown_msgs')]);
    const name = stampedName('pool-controller-log', 'txt', d);
    const text = header(s.data || null, s.err, unk, d) + lines.join('\n') + (lines.length ? '\n' : '') + partial;
    const url = URL.createObjectURL(new Blob([text], { type: 'text/plain' }));
    const a = mkEl('a');
    a.href = url;
    a.download = name;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  });

  connect();
  updateStatus();
})();
