// Runs inside the bridge's page after it loads. It leans only on what every version of the
// page has (ws, connect(), Escape, .sheet, #panel, #setSheet), and a page without them
// still works, just without the extras.
(() => {
  if (window.__hx) return;

  // One live connection at a time, and none while the app is in the background: the bridge
  // would keep sending to a phone that isn't listening, and coming back would show old values
  // until the dead connection timed out.
  let paused = false;
  const drop = () => {
    try { ws.onclose = ws.onmessage = ws.onopen = null; ws.close(); } catch (e) {}
  };
  const live = typeof connect == 'function' && connect;
  if (live) window.connect = () => { drop(); if (!paused) live(); };

  window.__hx = {
    pause() { paused = true; drop(); },
    resume() { if (paused) { paused = false; if (live) window.connect(); } },
    // Android's Back: close what is open, the way Escape does. False = nothing was open.
    back() {
      if (!document.querySelector('.sheet.open,#panel.open')) return false;
      document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true }));
      return true;
    },
  };

  // "App settings" in the page's own Settings: a menu row, or a section on the older page.
  const open = () => { location.href = 'hxapp://settings'; };
  const menu = document.getElementById('setMenu'), list = document.querySelector('#setSheet .set');
  if (menu) {
    const row = document.createElement('button');
    row.innerHTML = '<span><b>App settings</b><small>Bridge address, screen</small></span>' +
      (menu.querySelector('svg') || { outerHTML: '' }).outerHTML;
    row.onclick = open;
    menu.append(row);
  } else if (list) {
    const s = document.createElement('section');
    s.innerHTML = '<h3>This app</h3><p>Bridge address, screen</p><button class="btn sec">App settings</button>';
    s.querySelector('button').onclick = open;
    list.prepend(s);
  }
})();
