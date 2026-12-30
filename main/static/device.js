// Device page (/device): message, resync and memory figures from /status,
// and the sign-out and Danger zone buttons.

(function () {
  fetchJson('/status')
    .then(d => {
      if (d.message_counts) $('msgs').textContent = messageSummary(d.message_counts);
      if (d.resyncs) $('resyncs').textContent = resyncSummary(d.resyncs);
      const m = d.memory;
      if (m) $('mem').textContent = m.free_heap + ' free (min ' + m.min_free_heap + ')';
      const devs = d.devices || [];
      if (devs.length) {
        const tb = $('devMsgsBody');
        for (const v of devs) {
          const c = v.message_counts || {},
            tr = tb.insertRow();
          const n = tr.insertCell();
          n.textContent = v.name + ' ';
          n.appendChild(mkEl('span', v.address, 'muted mono'));
          for (const k of ['decoded', 'unknown']) {
            const td = tr.insertCell();
            td.className = 'num';
            td.textContent = (c[k] || 0).toLocaleString();
          }
        }
        $('devMsgs').hidden = false;
      }
    })
    .catch(() => {
      ['msgs', 'resyncs', 'mem'].forEach(id => $(id).textContent = 'Unavailable');
    });

  function signOut(url) {
    fetchJson(url, { method: 'POST' })
      .then(() => { location.href = '/'; })
      .catch(e => showAlert($('signOutStatus'), 'Error: ' + e.message, 'danger'));
  }
  $('signOutBtn').addEventListener('click', () => signOut('/logout'));
  $('signOutAllBtn').addEventListener('click', () => signOut('/logout?all=1'));

  const s = $('dangerStatus');
  $('rebootBtn').addEventListener('click', function () {
    if (!confirm('Restart the device now?')) return;
    fetchJson('/reboot', { method: 'POST' })
      .then(() => {
        restartReload(s);
      })
      .catch(e => {
        // A network error (fetch's TypeError) means the device restarted
        // before replying. An HTTP error came from a device that is still
        // running and didn't restart.
        if (e instanceof TypeError) restartReload(s);
        else showAlert(s, 'Error: ' + e.message, 'danger');
      });
  });
  $('haResetBtn').addEventListener('click', function () {
    if (!confirmRestart('Delete and re-create the Home Assistant entities? Their entity IDs will change.')) return;
    showAlert(s, 'Clearing entities...');
    fetchJson('/ha-reset', { method: 'POST' })
      .then(d => {
        if (d.success) {
          restartReload(s, 'Entities cleared.');
        } else {
          showAlert(s, 'Error: ' + d.message, 'danger');
        }
      })
      .catch(e => {
        // The device restarts once the entities are cleared, so a network
        // error (fetch's TypeError) means it restarted before replying, as
        // for a reboot. An HTTP error or a reply that isn't JSON came from a
        // device that is still running and didn't clear them.
        if (e instanceof TypeError) restartReload(s, 'Entities cleared.');
        else showAlert(s, 'Error: ' + e.message, 'danger');
      });
  });
})();
