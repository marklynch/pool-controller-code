// WiFi page (/wifi): scans for networks and saves the chosen one.

(function () {
  // Values from config.h, passed in as data- attributes on this script's tag
  const cfg = document.currentScript.dataset;
  const SCAN_POLL_MS = Number(cfg.scanPollMs),
    RSSI_WEAK_DBM = Number(cfg.rssiWeakDbm);

  function showStatus(msg, isError) {
    showAlert($('status'), msg, isError ? 'danger' : 'success');
  }

  // /scan answers 202 while the scan is still running; poll until the list arrives.
  function scanWiFi() {
    const s = $('ssid');
    s.innerHTML = '<option value="">Scanning...</option>';
    $('retryScan').hidden = true;
    const poll = () =>
      fetch('/scan').then(r => {
        if (r.status === 202) return new Promise(ok => setTimeout(ok, SCAN_POLL_MS)).then(poll);
        if (r.status === 401) goLogin();
        if (!r.ok) throw new Error('Scan failed (' + r.status + ')');
        return r.json();
      });
    poll()
      .then(data => {
        s.innerHTML = '';
        data.forEach(n => {
          const o = mkEl('option', n.ssid + ' (' + n.rssi + ' dBm' + (n.rssi < RSSI_WEAK_DBM ? ', weak' : '') + ')' +
            (n.current ? ' \u2713' : ''));
          o.value = n.ssid;
          if (n.current) o.selected = true;
          s.appendChild(o);
        });
      })
      .catch(e => {
        s.innerHTML = '<option value="">No networks found</option>';
        showStatus(e.message, true);
        $('retryScan').hidden = false;
      });
  }

  $('wifiForm').addEventListener('submit', function (e) {
    e.preventDefault();
    const ssid = $('ssid').value;
    const pass = $('password').value;
    const st = $('status');
    const body = { ssid: ssid, password: pass };
    // Only there during first setup
    if ($('newPassword')) {
      body.device_password = newPassword(st);
      if (!body.device_password) return;
    }
    if (!confirmRestart('Connect to ' + ssid + '?')) return;
    showAlert(st, 'Saving\u2026');
    // The device comes back on the chosen network, likely at a new
    // address, so open it by its mDNS name rather than reloading here.
    const host = this.dataset.host;
    fetchJson('/provision', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(body),
    })
      .then(data => {
        if (data.success) {
          restartReload(st, 'Saved.', host ? 'http://' + host + '.local/' : '');
        } else {
          showStatus('Failed: ' + data.message, true);
        }
      })
      .catch(e => {
        showStatus('Error: ' + e.message, true);
      });
  });

  $('retryScan').addEventListener('click', scanWiFi);
  scanWiFi();
})();
