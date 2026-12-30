// Firmware page (/update): update from a GitHub release, or upload a file.

(function () {
  // ---- Update from GitHub ----
  const s = $('ghStatus');
  const p = $('ghProgress');
  const vs = $('ghVersion');
  const bC = $('ghCheck');
  const bI = $('ghInstall');
  let polling = false;
  let last = '';
  let rebooting = false;

  // Populate the version dropdown (newest first) only when the list
  // changes, so an in-progress user selection isn't reset by polling.
  // "(latest)" marks the release offered as the update, which skips
  // release candidates (unless one is installed), so it need not be the
  // first entry.
  function fill(list, pre, latest) {
    const sig = (list || []).join(',') + '|' + latest;
    if (vs.dataset.sig === sig) return;
    vs.dataset.sig = sig;
    vs.innerHTML = '';
    (list || []).forEach((v, i) => {
      const t = [];
      if (v === latest) t.push('latest');
      if (pre && pre[i]) t.push('pre-release');
      const o = mkEl('option', v + (t.length ? ' (' + t.join(', ') + ')' : ''));
      o.value = v;
      if (v === latest) o.selected = true;
      vs.appendChild(o);
    });
  }

  function render(d) {
    if (d.state === 'downloading') {
      p.hidden = false;
      p.value = d.progress || 0;
      showAlert(s, 'Downloading update ' + (d.progress || 0) + '%… do not power off.');
      vs.hidden = bC.hidden = bI.hidden = true;
      return;
    }
    if (d.state === 'success') {
      p.hidden = false;
      p.value = 100;
      vs.hidden = bC.hidden = bI.hidden = true;
      if (!rebooting) {
        rebooting = true;
        restartReload(s, 'Update installed.');
      }
      return;
    }
    p.hidden = true;
    // Hidden while a check runs, so a second click can't start a second poll loop.
    bC.hidden = d.state === 'checking';
    const have = !!(d.versions && d.versions.length);
    if (have) fill(d.versions, d.prerelease, d.latest);
    vs.hidden = bI.hidden = !have;
    if (d.state === 'checking') {
      showAlert(s, 'Checking for the latest release…');
    } else if (d.state === 'error' && d.error) {
      showAlert(s, 'Error: ' + d.error, 'danger');
    } else if (d.update_available) {
      showAlert(s, 'Update available: ' + d.latest + ' (installed ' + d.installed + '). ', 'warning');
      if (d.release_url) {
        const a = mkEl('a', 'Release notes');
        a.href = d.release_url;
        a.target = '_blank';
        s.appendChild(a);
      }
    } else if (d.checked) {
      showAlert(s, 'Up to date (' + d.installed + '). You can reinstall or roll back below.', 'success');
    } else {
      showAlert(s, 'Latest release not yet checked.');
    }
  }

  // q='?refresh=1' asks the device to start a check; the reply then reads
  // 'checking' and polling carries on until the result arrives.
  function poll(q) {
    fetchJson('/update/check' + (q || ''))
      .then(d => {
        last = d.state;
        render(d);
        if (d.state === 'downloading' || d.state === 'checking') {
          polling = true;
          setTimeout(poll, 2000);
        } else {
          polling = false;
        }
        // A failed poll right after a download means the device rebooted
        // before we saw the 'success' state — treat it as success.
      })
      .catch(() => {
        polling = false;
        if (last === 'downloading') render({ state: 'success' });
        else if (q) {
          showAlert(s, 'Check failed.', 'danger');
        }
      });
  }

  bC.addEventListener('click', function () {
    if (polling) return;
    polling = true;
    showAlert(s, 'Checking for the latest release…');
    poll('?refresh=1');
  });
  bI.addEventListener('click', function () {
    const v = vs.value;
    if (!v) return;
    if (!confirmRestart('Download and install firmware ' + v + ' from GitHub?')) return;
    fetchJson('/update/github?version=' + encodeURIComponent(v), { method: 'POST' })
      .then(d => {
        if (d.success) {
          if (!polling) poll();
        } else {
          showAlert(s, 'Error: ' + (d.message || 'could not start'), 'danger');
        }
      })
      .catch(e => {
        showAlert(s, 'Could not start the update: ' + e.message, 'danger');
      });
  });
  poll();

  // ---- Upload a file ----
  const input = $('firmware');
  const dz = $('dropzone');
  input.addEventListener('change', function () {
    $('dropText').textContent = input.files[0]
      ? input.files[0].name
      : 'Drop a firmware .bin here or choose a file';
  });
  ['dragenter', 'dragover'].forEach(t => dz.addEventListener(t, function () { dz.classList.add('over'); }));
  ['dragleave', 'drop'].forEach(t => dz.addEventListener(t, function () { dz.classList.remove('over'); }));

  $('updateForm').addEventListener('submit', function (e) {
    e.preventDefault();
    // The input is required, so the form can't be submitted without a file.
    const file = input.files[0];
    if (!confirmRestart('Install ' + file.name + '?')) return;
    const status = $('status');
    const progressBar = $('progressBar');
    const progressText = $('progressText');
    showAlert(status, 'Uploading firmware (' + Math.round(file.size / 1024) + 'KB)...');
    progressBar.value = 0;
    progressBar.hidden = false;
    progressText.hidden = false;
    const xhr = new XMLHttpRequest();
    xhr.upload.addEventListener('progress', function (e) {
      if (e.lengthComputable) {
        const percent = Math.round((e.loaded / e.total) * 100);
        progressBar.value = percent;
        progressText.textContent =
          percent + '% (' + Math.round(e.loaded / 1024) + 'KB / ' + Math.round(e.total / 1024) + 'KB)';
      }
    });
    xhr.addEventListener('load', function () {
      if (xhr.status === 200) {
        const resp = JSON.parse(xhr.responseText);
        if (resp.success) {
          progressBar.hidden = true;
          progressText.hidden = true;
          restartReload(status, 'Update installed.');
        } else {
          showAlert(status, 'Error: ' + resp.message, 'danger');
        }
      } else if (xhr.status === 401) {
        goLogin();
      } else {
        showAlert(status, 'Upload failed (HTTP ' + xhr.status + ')', 'danger');
      }
    });
    xhr.addEventListener('error', function () {
      showAlert(status, 'Upload interrupted. Check that this is an update .bin (not the full one). The device may also be busy with another update or release check - try again in a minute.', 'danger');
    });
    xhr.addEventListener('timeout', function () {
      showAlert(status, 'Upload timeout - try again', 'danger');
    });
    xhr.open('POST', '/update', true);
    xhr.timeout = 120000;
    xhr.setRequestHeader('Content-Type', 'application/octet-stream');
    xhr.send(file);
  });
})();
