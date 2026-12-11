// WiFi page (/wifi): scans for networks and saves the chosen one.

// Values from config.h, passed in as data- attributes on this script's tag
const cfg = document.currentScript.dataset;
const SCAN_POLL_MS = Number(cfg.scanPollMs),
  RSSI_WEAK_DBM = Number(cfg.rssiWeakDbm);

function showStatus(msg, isError) {
  showAlert(document.getElementById('status'), msg, isError ? 'danger' : 'success');
}

// /scan answers 202 while the scan is still running; poll until the list arrives.
function scanWiFi() {
  const s = document.getElementById('ssid');
  s.innerHTML = '<option value="">Scanning...</option>';
  document.getElementById('retryScan').hidden = true;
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
        const o = document.createElement('option');
        o.value = n.ssid;
        o.text = n.ssid + ' (' + n.rssi + ' dBm' + (n.rssi < RSSI_WEAK_DBM ? ', weak' : '') + ')' +
          (n.current ? ' \u2713' : '');
        if (n.current) o.selected = true;
        s.appendChild(o);
      });
    })
    .catch(e => {
      s.innerHTML = '<option value="">No networks found</option>';
      showStatus(e.message, true);
      document.getElementById('retryScan').hidden = false;
    });
}

document.getElementById('wifiForm').onsubmit = function (e) {
  e.preventDefault();
  const ssid = document.getElementById('ssid').value;
  const pass = document.getElementById('password').value;
  if (!confirmRestart('Connect to ' + ssid + '?')) return false;
  const st = document.getElementById('status');
  showAlert(st, 'Saving\u2026');
  // The device comes back on the chosen network, likely at a new
  // address, so open it by its mDNS name rather than reloading here.
  const host = this.dataset.host;
  fetch('/provision', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ ssid: ssid, password: pass }),
  })
    .then(r => r.json())
    .then(data => {
      if (data.success) {
        restartReload(st, 'Saved.', host ? 'http://' + host + '.local/' : '');
      } else {
        showStatus('Failed: ' + data.message, true);
      }
    })
    .catch(e => {
      showStatus('Error: ' + e, true);
    });
  return false;
};

scanWiFi();
