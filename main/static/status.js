// Status JSON page (/status_view): shows /status formatted, with copy and
// download.

bindJsonDownload('dl-json', 'pool-controller-status');

fetch('/status')
  .then(r => r.json())
  .then(data => {
    document.getElementById('status-content').textContent = JSON.stringify(data, null, 2);
    let localTime = 'NTP not synced';
    if (data.current_time && data.current_time !== 'NTP not synced') {
      localTime = fmtDateTime(new Date(data.current_time.replace(' UTC', 'Z').replace(' ', 'T')));
    }
    const ti = document.getElementById('time-info');
    ti.textContent = 'Device time ' + localTime + ' · last bus update ' + data.time_since_last_update;
    ti.hidden = false;
  })
  .catch(e => {
    showAlert(document.getElementById('status-error'), 'Error loading status: ' + e, 'danger');
    document.getElementById('status-content').textContent = '';
  });

document.getElementById('copy-btn').addEventListener('click', function () {
  // navigator.clipboard needs a secure context, which a plain-http
  // device page isn't, so copy through a selection instead.
  const sel = getSelection(),
    rg = document.createRange();
  rg.selectNodeContents(document.getElementById('status-content'));
  sel.removeAllRanges();
  sel.addRange(rg);
  const ok = document.execCommand('copy');
  sel.removeAllRanges();
  const b = this.querySelector('span');
  b.textContent = ok ? 'Copied' : 'Copy failed';
  setTimeout(() => {
    b.textContent = 'Copy';
  }, 1500);
});
