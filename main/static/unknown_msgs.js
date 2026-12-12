// Unknown messages page (/unknown_msgs_view): lists the frames the decoder
// captured, newest first.

(function () {
  // Values from config.h, passed in as data- attributes on this script's tag
  const cfg = document.currentScript.dataset;
  const RAW_MAX_BYTES = Number(cfg.rawMaxBytes);

  bindJsonDownload('dl-json', 'pool-controller-unknown-msgs');

  function fmtTime(ts) {
    return ts > 0 ? fmtDateTime(new Date(ts * 1000)) : 'Unknown';
  }

  function load() {
    fetchJson('/unknown_msgs')
      .then(data => {
        const count = data.count || 0;
        $('unk-count').textContent = count + ' unique frame' + (count !== 1 ? 's' : '') + '. ';
        const empty = $('unk-empty');
        const tbl = $('unk-table');
        const tbody = $('unk-tbody');
        tbody.innerHTML = '';
        empty.hidden = count !== 0;
        tbl.hidden = count === 0;
        const entries = [...(data.entries || [])];
        entries.sort((a, b) => b.last_seen - a.last_seen);
        entries.forEach(e => {
          const tr = mkEl('tr', undefined, 'row-toggle' + (e.is_error ? ' err' : ''));
          // From -> to: source name (+ reason tag) over both addresses
          const who = mkEl('td');
          who.appendChild(document.createTextNode((e.src_name || e.src) + ' \u2192 ' + (e.dst_name || e.dst)));
          if (e.reason !== 'unhandled')
            who.appendChild(mkEl('span', e.reason.replace(/_/g, ' '), 'tag' + (e.is_error ? ' err' : '')));
          who.appendChild(mkEl('div', e.src + ' \u2192 ' + e.dst, 'mono muted'));
          tr.appendChild(who);
          tr.appendChild(mkEl('td', e.cmd, 'mono'));
          tr.appendChild(mkEl('td', e.payload || '(empty)', 'mono'));
          tr.appendChild(mkEl('td', String(e.hits), 'num'));
          tr.appendChild(mkEl('td', fmtTime(e.last_seen), 'small muted'));
          // Detail row: the full raw frame and first-seen time, shown on click
          const det = mkEl('tr', undefined, 'detail');
          det.hidden = true;
          const dtd = mkEl('td');
          dtd.colSpan = 5;
          dtd.appendChild(document.createTextNode('Raw frame: '));
          dtd.appendChild(mkEl('code', e.raw || '(empty)'));
          if (e.raw_len > RAW_MAX_BYTES)
            dtd.appendChild(document.createTextNode(' (first ' + RAW_MAX_BYTES + ' bytes of ' + e.raw_len + ')'));
          dtd.appendChild(mkEl('div', 'First seen ' + fmtTime(e.first_seen), 'muted mt-2'));
          det.appendChild(dtd);
          tr.addEventListener('click', function () {
            det.hidden = !det.hidden;
          });
          tbody.appendChild(tr);
          tbody.appendChild(det);
        });
      })
      .catch(err => {
        showAlert($('unk-error'), 'Error loading data: ' + err.message, 'danger');
      });
  }

  load();

  $('clear-btn').addEventListener('click', function () {
    if (!confirm('Clear all unknown message records?')) return;
    fetchJson('/unknown_msgs/clear', { method: 'POST' })
      .then(() => load())
      .catch(err => {
        showAlert($('unk-error'), 'Clear failed: ' + err.message, 'danger');
      });
  });
})();
