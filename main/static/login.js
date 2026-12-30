// Login page (/login) and device password page (/password). The device shows
// the password page in place of the login page until a password is set.

(function () {
  const fallback = document.currentScript.dataset.next;

  // Where to go afterwards: the path in ?next=, on this device only
  function nextPath() {
    const next = new URLSearchParams(location.search).get('next');
    if (!next) return fallback;
    try {
      const u = new URL(next, location.origin);
      return u.origin === location.origin ? u.pathname : fallback;
    } catch (_) {
      return fallback;
    }
  }

  // Not fetchJson: here a 401 is a wrong password, and the reply says so
  function send(url, body) {
    const st = $('status');
    showAlert(st, 'Checking\u2026');
    fetch(url, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(body),
    })
      .then(r => r.json())
      .then(d => {
        if (!d.success) throw new Error(d.message);
        location.href = nextPath();
      })
      .catch(e => showAlert(st, e.message, 'danger'));
  }

  const login = $('loginForm'),
    change = $('passwordForm');
  if (login) {
    login.addEventListener('submit', function (e) {
      e.preventDefault();
      send('/login', { password: $('password').value });
    });
  }
  if (change) {
    change.addEventListener('submit', function (e) {
      e.preventDefault();
      const p = newPassword($('status'));
      if (!p) return;
      const cur = $('current');
      send('/password', { new: p, current: cur ? cur.value : undefined });
    });
  }
})();
