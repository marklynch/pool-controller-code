// MQTT page (/mqtt_config): saves the broker settings.

document.getElementById('mqttForm').addEventListener('submit', function (e) {
  e.preventDefault();
  if (!confirmRestart('Save the MQTT settings?')) return;
  const data = {
    enabled: document.getElementById('enabled').checked,
    broker: document.getElementById('broker').value,
    port: parseInt(document.getElementById('port').value) || 1883,
    username: document.getElementById('username').value,
    password: document.getElementById('password').value,
  };
  fetch('/mqtt_config', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(data),
  })
    .then(r => r.json())
    .then(d => {
      const s = document.getElementById('status');
      if (d.success) restartReload(s, 'Saved.');
      else showAlert(s, d.message, 'danger');
    })
    .catch(() => {
      showAlert(document.getElementById('status'), 'Failed to save configuration', 'danger');
    });
});
