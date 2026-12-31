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

  // Saved from the setup network. It goes away as the device joins the chosen
  // one, so the phone can't follow by itself: opening the new address from
  // here would only replace this page with a browser error. Say what to do
  // and stay put.
  function showPortalSaved(el, ssid, host, ap) {
    const url = 'http://' + host + '.local/';
    const link = mkEl('a', url);
    link.href = url;
    // One child: the alert box lays its children out side by side
    const text = mkEl('div', 'Saved. Reconnect this phone to \u201c' + ssid + '\u201d, then open ');
    text.append(link, '. If the ' + ap + ' setup network comes back, the device couldn\u2019t join: ' +
      'check the password. That takes about 2 minutes, or 15 if the network can\u2019t be found.');
    showAlert(el, '', 'success');
    el.append(text);
  }

  $('wifiForm').addEventListener('submit', function (e) {
    e.preventDefault();
    const ssid = $('ssid').value;
    const pass = $('password').value;
    if (!confirmRestart('Connect to ' + ssid + '?')) return;
    const st = $('status');
    showAlert(st, 'Saving\u2026');
    // The device comes back on the chosen network, likely at a new
    // address, so open it by its mDNS name rather than reloading here.
    const host = this.dataset.host;
    const portal = this.dataset.portal === '1';
    const ap = this.dataset.ap;
    fetchJson('/provision', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ ssid: ssid, password: pass }),
    })
      .then(data => {
        if (data.success && portal) {
          showPortalSaved(st, ssid, host, ap);
        } else if (data.success) {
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
