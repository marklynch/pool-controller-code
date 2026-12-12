// MQTT page (/mqtt_config): saves the broker settings.

(function () {
  $('mqttForm').addEventListener('submit', function (e) {
    e.preventDefault();
    if (!confirmRestart('Save the MQTT settings?')) return;
    const data = {
      enabled: $('enabled').checked,
      broker: $('broker').value,
      port: parseInt($('port').value) || 1883,
      username: $('username').value,
      password: $('password').value,
    };
    fetchJson('/mqtt_config', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(data),
    })
      .then(d => {
        const s = $('status');
        if (d.success) restartReload(s, 'Saved.');
        else showAlert(s, d.message, 'danger');
      })
      .catch(() => {
        showAlert($('status'), 'Failed to save configuration', 'danger');
      });
  });
})();
