// Device page (/device): message, resync and memory figures from /status,
// and the Danger zone buttons.

fetch('/status')
  .then(r => r.json())
  .then(d => {
    if (d.message_counts) document.getElementById('msgs').textContent = messageSummary(d.message_counts);
    if (d.resyncs) document.getElementById('resyncs').textContent = resyncSummary(d.resyncs);
    const m = d.memory;
    if (m) document.getElementById('mem').textContent = m.free_heap + ' free (min ' + m.min_free_heap + ')';
    const devs = d.devices || [];
    if (devs.length) {
      const tb = document.getElementById('devMsgsBody');
      for (const v of devs) {
        const c = v.message_counts || {},
          tr = tb.insertRow();
        const n = tr.insertCell();
        n.textContent = v.name + ' ';
        const a = document.createElement('span');
        a.className = 'muted mono';
        a.textContent = v.address;
        n.appendChild(a);
        for (const k of ['decoded', 'unknown']) {
          const td = tr.insertCell();
          td.className = 'num';
          td.textContent = (c[k] || 0).toLocaleString();
        }
      }
      document.getElementById('devMsgs').hidden = false;
    }
  })
  .catch(() => {
    ['msgs', 'resyncs', 'mem'].forEach(id => document.getElementById(id).textContent = 'Unavailable');
  });

(function () {
  const s = document.getElementById('dangerStatus');
  document.getElementById('rebootBtn').addEventListener('click', function () {
    if (!confirm('Restart the device now?')) return;
    // A network error means the device restarted before the response
    // arrived, so treat it the same as success.
    fetch('/reboot', { method: 'POST' })
      .then(r => r.json())
      .then(function () {
        restartReload(s);
      })
      .catch(function () {
        restartReload(s);
      });
  });
  document.getElementById('haResetBtn').addEventListener('click', function () {
    if (!confirmRestart('Delete and re-create the Home Assistant entities? Their entity IDs will change.')) return;
    showAlert(s, 'Clearing entities...');
    // The device restarts once the entities are cleared, so a failed
    // request means the same thing here as it does for a reboot.
    fetch('/ha-reset', { method: 'POST' })
      .then(r => r.json())
      .then(function (d) {
        if (d.success) {
          restartReload(s, 'Entities cleared.');
        } else {
          showAlert(s, 'Error: ' + d.message, 'danger');
        }
      })
      .catch(function () {
        restartReload(s, 'Entities cleared.');
      });
  });
})();
