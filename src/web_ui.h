#pragma once

#include <pgmspace.h>

static const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32-CAM Dashcam</title>
<style>
  :root {
    --bg: #0f1318;
    --panel: #171d26;
    --panel-alt: #1e2632;
    --border: #2a3444;
    --text: #e6edf5;
    --muted: #8b98a9;
    --accent: #3b82f6;
    --danger: #ef4444;
    --ok: #22c55e;
    --warn: #f59e0b;
  }
  * { box-sizing: border-box; }
  body {
    margin: 0;
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
    background: var(--bg);
    color: var(--text);
    line-height: 1.4;
  }
  header {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 10px;
    padding: 12px 18px;
    background: var(--panel);
    border-bottom: 1px solid var(--border);
  }
  .brand { font-size: 1.1rem; font-weight: 700; letter-spacing: .3px; }
  .badges { display: flex; flex-wrap: wrap; gap: 8px; align-items: center; }
  .badge {
    display: inline-flex; align-items: center; gap: 6px;
    padding: 4px 10px; border-radius: 999px;
    font-size: 0.78rem; font-weight: 600;
    background: var(--panel-alt); border: 1px solid var(--border);
  }
  .badge.rec { background: rgba(239,68,68,.18); border-color: var(--danger); color: #fecaca; }
  .badge.ok  { background: rgba(34,197,94,.14); border-color: var(--ok); color: #bbf7d0; }
  .badge.err { background: rgba(245,158,11,.15); border-color: var(--warn); color: #fde68a; }
  .dot { width: 8px; height: 8px; border-radius: 50%; background: currentColor; }
  .rec .dot { animation: pulse 1s infinite; background: var(--danger); }
  @keyframes pulse { 0%,100% { opacity: 1; } 50% { opacity: .25; } }

  .wrap { max-width: 1120px; margin: 0 auto; padding: 16px; display: grid; gap: 16px; }
  .banner {
    display: none; align-items: center; justify-content: space-between; gap: 12px;
    padding: 12px 16px; border-radius: 10px;
    background: rgba(239,68,68,.14); border: 1px solid var(--danger); color: #fecaca;
  }
  .banner.show { display: flex; flex-wrap: wrap; }
  .grid { display: grid; grid-template-columns: 1.2fr 1fr; gap: 16px; }
  @media (max-width: 860px) { .grid { grid-template-columns: 1fr; } }

  .card {
    background: var(--panel); border: 1px solid var(--border);
    border-radius: 12px; overflow: hidden;
  }
  .card-h {
    display: flex; align-items: center; justify-content: space-between; gap: 8px;
    padding: 12px 16px; border-bottom: 1px solid var(--border); font-weight: 600;
  }
  .card-b { padding: 14px 16px; }

  .stream-box {
    position: relative; background: #07090c; border-radius: 8px;
    overflow: hidden; aspect-ratio: 4 / 3;
    display: flex; align-items: center; justify-content: center;
  }
  .stream-box img { width: 100%; height: 100%; object-fit: contain; display: block; }
  .stream-placeholder {
    position: absolute; inset: 0; display: none;
    align-items: center; justify-content: center; text-align: center;
    padding: 20px; color: var(--muted); font-size: .95rem;
  }
  .stream-placeholder.show { display: flex; }
  .overlay-bar {
    margin-top: 10px; padding: 8px 12px; border-radius: 8px;
    background: var(--panel-alt); border: 1px solid var(--border);
    display: flex; flex-wrap: wrap; gap: 12px; font-size: .84rem; color: var(--muted);
  }
  .overlay-bar b { color: var(--text); }

  .btn-row { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 12px; }
  button, .btn {
    appearance: none; border: 1px solid var(--border); border-radius: 8px;
    padding: 8px 13px; font-size: .86rem; font-weight: 600; cursor: pointer;
    background: var(--panel-alt); color: var(--text); text-decoration: none;
    display: inline-flex; align-items: center; gap: 6px;
  }
  button:hover, .btn:hover { filter: brightness(1.15); }
  button:disabled { opacity: .45; cursor: not-allowed; }
  .btn-primary { background: var(--accent); border-color: var(--accent); color: #fff; }
  .btn-danger  { background: var(--danger); border-color: var(--danger); color: #fff; }
  .btn-warn    { background: var(--warn); border-color: var(--warn); color: #111; }
  .btn-ok      { background: var(--ok); border-color: var(--ok); color: #052e16; }
  .btn-sm      { padding: 5px 9px; font-size: .78rem; }

  .sd-bar { height: 8px; border-radius: 4px; background: var(--panel-alt); overflow: hidden; margin-bottom: 10px; }
  .sd-fill { height: 100%; background: var(--accent); width: 0%; transition: width .3s; }
  .file-list { max-height: 410px; overflow-y: auto; display: flex; flex-direction: column; gap: 8px; }
  .file-item {
    display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between;
    gap: 8px; padding: 9px 11px; border-radius: 8px;
    background: var(--panel-alt); border: 1px solid var(--border);
  }
  .file-meta { min-width: 0; }
  .file-name { font-family: ui-monospace, monospace; font-size: .83rem; word-break: break-all; }
  .file-sub  { font-size: .76rem; color: var(--muted); margin-top: 2px; }
  .tag {
    display: inline-block; padding: 1px 6px; border-radius: 4px;
    font-size: .7rem; font-weight: 700; margin-left: 5px;
  }
  .tag-lock { background: rgba(245,158,11,.2); color: #fcd34d; }
  .tag-rec  { background: rgba(239,68,68,.22); color: #fca5a5; }
  .file-acts { display: flex; flex-wrap: wrap; gap: 5px; }

  form.settings-grid {
    display: grid; grid-template-columns: repeat(auto-fit, minmax(190px, 1fr));
    gap: 12px;
  }
  label.fld { display: flex; flex-direction: column; gap: 4px; font-size: .82rem; color: var(--muted); }
  input[type=text], input[type=password], input[type=number], select {
    width: 100%; padding: 8px 10px; border-radius: 8px;
    background: var(--panel-alt); color: var(--text); border: 1px solid var(--border);
    font-size: .88rem;
  }
  label.chk {
    display: flex; align-items: center; gap: 8px;
    padding: 8px 10px; border-radius: 8px; background: var(--panel-alt);
    border: 1px solid var(--border); font-size: .84rem; cursor: pointer;
  }
  .toast {
    position: fixed; bottom: 18px; right: 18px; z-index: 50;
    padding: 10px 14px; border-radius: 8px; background: #1f2937;
    border: 1px solid var(--border); color: var(--text); font-size: .86rem;
    display: none;
  }
  .toast.show { display: block; }

  .modal {
    position: fixed; inset: 0; z-index: 40; background: rgba(0,0,0,.78);
    display: none; align-items: center; justify-content: center; padding: 16px;
  }
  .modal.show { display: flex; }
  .modal-card {
    width: 100%; max-width: 780px; background: var(--panel);
    border: 1px solid var(--border); border-radius: 12px; overflow: hidden;
  }
  .modal-body { background: #000; display: flex; justify-content: center; max-height: 75vh; }
  .modal-body img { max-width: 100%; max-height: 75vh; object-fit: contain; }
</style>
</head>
<body>
<header>
  <div class="brand">ESP32-CAM Dashcam</div>
  <div class="badges">
    <span id="bRec" class="badge"><span class="dot"></span><span id="bRecTxt">IDLE</span></span>
    <span id="bFps" class="badge">FPS: --</span>
    <span id="bSd" class="badge">SD: --</span>
    <span id="bIp" class="badge">IP: --</span>
  </div>
</header>

<div class="wrap">
  <div id="hwBanner" class="banner">
    <div id="hwMsg">Hardware notice</div>
    <button class="btn-sm" onclick="remountSd()">Remount SD</button>
  </div>

  <div class="grid">
    <div class="card">
      <div class="card-h">
        <span>Live View</span>
        <span id="camModel" style="font-size:.78rem;color:var(--muted)">--</span>
      </div>
      <div class="card-b">
        <div class="stream-box">
          <img id="liveImg" alt="Live MJPEG Stream">
          <div id="streamPh" class="stream-placeholder">Live stream unavailable</div>
        </div>
        <div class="overlay-bar">
          <span>Clip: <b id="ovFile">--</b></span>
          <span>Time: <b id="ovTime">0s</b></span>
          <span>Size: <b id="ovSize">0.0 MB</b></span>
          <span id="ovLock" class="tag tag-lock" style="display:none">LOCKED</span>
        </div>
        <div class="btn-row">
          <button id="btnRec" class="btn-primary" onclick="toggleRecord()">Start Record</button>
          <button id="btnSplit" onclick="postApi('/api/record/split')">Split Clip</button>
          <button id="btnLockCur" class="btn-warn" onclick="postApi('/api/record/lock')">Lock Clip</button>
          <a class="btn" href="/api/snapshot" target="_blank" download="snapshot.jpg">Snapshot</a>
          <button id="btnFlash" onclick="toggleFlash()">Flash: OFF</button>
        </div>
      </div>
    </div>

    <div class="card">
      <div class="card-h">
        <span>Recordings</span>
        <button class="btn-sm" onclick="loadFiles()">Refresh</button>
      </div>
      <div class="card-b">
        <div class="sd-bar"><div id="sdFill" class="sd-fill"></div></div>
        <div id="sdMeta" style="font-size:.78rem;color:var(--muted);margin-bottom:10px">SD: checking...</div>
        <div id="fileList" class="file-list"></div>
      </div>
    </div>
  </div>

  <div class="card">
    <div class="card-h">
      <span>Settings</span>
      <span id="sysInfo" style="font-size:.76rem;color:var(--muted)">--</span>
    </div>
    <div class="card-b">
      <form id="cfgForm" class="settings-grid" onsubmit="saveSettings(event)">
        <label class="fld">Resolution
          <select name="frameSize" id="fFrameSize">
            <option value="5">QVGA (320x240)</option>
            <option value="8">VGA (640x480)</option>
            <option value="9">SVGA (800x600)</option>
            <option value="10">XGA (1024x768)</option>
            <option value="11">HD (1280x720)</option>
          </select>
        </label>
        <label class="fld">JPEG Quality (10=best .. 40=small)
          <input type="number" name="jpegQuality" id="fQuality" min="10" max="40" required>
        </label>
        <label class="fld">Target FPS (1..25)
          <input type="number" name="targetFps" id="fFps" min="1" max="25" required>
        </label>
        <label class="fld">Clip Duration
          <select name="clipDurationSec" id="fClipSec">
            <option value="15">15 sec</option>
            <option value="30">30 sec</option>
            <option value="60">60 sec</option>
            <option value="180">3 min (180s)</option>
            <option value="300">5 min (300s)</option>
            <option value="600">10 min (600s)</option>
          </select>
        </label>
        <label class="fld">AP SSID
          <input type="text" name="apSsid" id="fApSsid" maxlength="32" required>
        </label>
        <label class="fld">AP Password (min 8 chars, blank=keep)
          <input type="password" name="apPass" id="fApPass" maxlength="64" placeholder="Unchanged">
        </label>
        <label class="fld">Home Wi-Fi SSID (STA, optional)
          <input type="text" name="staSsid" id="fStaSsid" maxlength="32" placeholder="Leave blank for AP only">
        </label>
        <label class="fld">Home Wi-Fi Password (blank=keep)
          <input type="password" name="staPass" id="fStaPass" maxlength="64" placeholder="Unchanged">
        </label>
        <label class="chk"><input type="checkbox" name="vflip" id="fVflip"> Vertical Flip</label>
        <label class="chk"><input type="checkbox" name="hmirror" id="fHmirror"> Horizontal Mirror</label>
        <label class="chk"><input type="checkbox" name="autoRecord" id="fAutoRec"> Auto-Record on Boot</label>
        <label class="chk"><input type="checkbox" name="loopRecord" id="fLoopRec"> Loop Recording</label>
        <div class="btn-row" style="grid-column: 1 / -1; margin-top: 2px;">
          <button type="submit" class="btn-primary">Save Settings</button>
          <button type="button" class="btn-danger" onclick="rebootDevice()">Reboot Dashcam</button>
        </div>
      </form>
    </div>
  </div>
</div>

<div id="playModal" class="modal">
  <div class="modal-card">
    <div class="card-h">
      <span id="playTitle">Playback</span>
      <button class="btn-sm" onclick="closePlayer()">Close</button>
    </div>
    <div class="modal-body">
      <img id="playImg" alt="Recorded Video Playback">
    </div>
  </div>
</div>

<div id="toast" class="toast"></div>

<script>
const streamUrl = `http://${location.hostname}:81/stream`;
let lastStatus = null;
let formLoaded = false;
let playbackOpen = false;
let streamActive = false;

function toast(msg) {
  const el = document.getElementById('toast');
  el.textContent = msg;
  el.classList.add('show');
  setTimeout(() => el.classList.remove('show'), 2800);
}

function setLiveStream(enable) {
  const img = document.getElementById('liveImg');
  const ph = document.getElementById('streamPh');
  if (enable && !playbackOpen) {
    if (!streamActive) {
      img.src = streamUrl + '?t=' + Date.now();
      streamActive = true;
    }
    ph.classList.remove('show');
  } else {
    if (streamActive) {
      img.removeAttribute('src');
      streamActive = false;
    }
    ph.classList.add('show');
  }
}

async function postApi(url, bodyStr) {
  try {
    const opts = { method: 'POST' };
    if (bodyStr !== undefined) {
      opts.headers = { 'Content-Type': 'application/x-www-form-urlencoded' };
      opts.body = bodyStr;
    }
    const r = await fetch(url, opts);
    const j = await r.json();
    if (!j.ok && j.error) toast(j.error);
    await refreshStatus();
    if (url.includes('/delete') || url.includes('/lock') || url.includes('/split') || url.includes('/stop')) {
      loadFiles();
    }
    return j;
  } catch (e) {
    toast('Request failed');
    return null;
  }
}

function toggleRecord() {
  if (lastStatus && lastStatus.recorder.recording) {
    postApi('/api/record/stop');
  } else {
    postApi('/api/record/start');
  }
}

function toggleFlash() {
  const next = (lastStatus && lastStatus.flashLed) ? 0 : 1;
  postApi('/api/flash?on=' + next);
}

function remountSd() {
  postApi('/api/sd/remount').then(() => loadFiles());
}

function playClip(name) {
  playbackOpen = true;
  setLiveStream(false);
  document.getElementById('playTitle').textContent = name;
  document.getElementById('playImg').src = `http://${location.hostname}:81/play?file=${encodeURIComponent(name)}`;
  document.getElementById('playModal').classList.add('show');
}

function closePlayer() {
  document.getElementById('playImg').removeAttribute('src');
  document.getElementById('playModal').classList.remove('show');
  playbackOpen = false;
  if (lastStatus && lastStatus.camera.ready) {
    setLiveStream(true);
  }
}

function fmtBytes(b) {
  if (b >= 1048576) return (b / 1048576).toFixed(2) + ' MB';
  if (b >= 1024) return (b / 1024).toFixed(1) + ' KB';
  return b + ' B';
}

async function loadFiles() {
  try {
    const r = await fetch('/api/files');
    const j = await r.json();
    const list = document.getElementById('fileList');
    if (!j.mounted) {
      list.innerHTML = '<div style="color:var(--muted);font-size:.86rem">SD card not mounted.</div>';
      return;
    }
    if (!j.files || j.files.length === 0) {
      list.innerHTML = '<div style="color:var(--muted);font-size:.86rem">No recordings yet.</div>';
      return;
    }
    list.innerHTML = j.files.map(f => {
      const enc = encodeURIComponent(f.name);
      const safe = f.name.replace(/[<>&"]/g, '');
      const lockBadge = f.locked ? '<span class="tag tag-lock">LOCK</span>' : '';
      const recBadge  = f.active ? '<span class="tag tag-rec">ACTIVE</span>' : '';
      return `<div class="file-item">
        <div class="file-meta">
          <div class="file-name">${safe}${lockBadge}${recBadge}</div>
          <div class="file-sub">${fmtBytes(f.size)}</div>
        </div>
        <div class="file-acts">
          <button class="btn-sm btn-primary" ${f.active ? 'disabled' : ''} onclick="playClip('${safe}')">Play</button>
          <a class="btn btn-sm" href="/api/download?file=${enc}">Download</a>
          <button class="btn-sm" ${f.active ? 'disabled' : ''} onclick="postApi('/api/lock?file=${enc}&locked=${f.locked?0:1}')">${f.locked?'Unlock':'Lock'}</button>
          <button class="btn-sm btn-danger" ${f.active ? 'disabled' : ''} onclick="if(confirm('Delete ${safe}?')) postApi('/api/delete?file=${enc}')">Del</button>
        </div>
      </div>`;
    }).join('');
  } catch (e) {}
}

async function refreshStatus() {
  try {
    const r = await fetch('/api/status');
    const s = await r.json();
    lastStatus = s;

    const bRec = document.getElementById('bRec');
    const bRecTxt = document.getElementById('bRecTxt');
    bRec.className = 'badge';
    if (s.recorder.recording) {
      bRec.classList.add('rec');
      bRecTxt.textContent = 'REC';
    } else if (!s.camera.ready || !s.sd.mounted) {
      bRec.classList.add('err');
      bRecTxt.textContent = 'CHECK HW';
    } else {
      bRec.classList.add('ok');
      bRecTxt.textContent = 'IDLE';
    }

    document.getElementById('bFps').textContent = 'FPS: ' + (s.recorder.fps || 0).toFixed(1);
    document.getElementById('bSd').textContent = s.sd.mounted ? ('SD Free: ' + s.sd.freeMB + ' MB') : 'SD: NONE';
    const ip = s.wifi.staConnected ? `${s.wifi.apIp} / ${s.wifi.staIp}` : s.wifi.apIp;
    document.getElementById('bIp').textContent = 'IP: ' + ip;
    document.getElementById('camModel').textContent = s.camera.ready ? s.camera.model : 'Camera offline';

    const errs = [];
    if (!s.camera.ready) errs.push(s.camera.error || 'Camera init failed');
    if (!s.sd.mounted) errs.push(s.sd.error || 'SD card missing');
    if (s.recorder.lastError && !errs.includes(s.recorder.lastError)) errs.push(s.recorder.lastError);
    const hwBanner = document.getElementById('hwBanner');
    if (errs.length > 0) {
      document.getElementById('hwMsg').textContent = errs.join(' | ');
      hwBanner.classList.add('show');
    } else {
      hwBanner.classList.remove('show');
    }

    if (s.camera.ready) {
      setLiveStream(true);
    } else {
      document.getElementById('streamPh').textContent = s.camera.error || 'Camera not detected';
      setLiveStream(false);
    }

    document.getElementById('ovFile').textContent = s.recorder.activeFile || '--';
    document.getElementById('ovTime').textContent = (s.recorder.segmentElapsedSec || 0) + 's';
    document.getElementById('ovSize').textContent = (s.recorder.segmentMB || 0).toFixed(2) + ' MB';
    document.getElementById('ovLock').style.display = s.recorder.lockedCurrent ? 'inline-block' : 'none';

    const btnRec = document.getElementById('btnRec');
    btnRec.textContent = s.recorder.recording ? 'Stop Record' : 'Start Record';
    btnRec.className = s.recorder.recording ? 'btn-danger' : 'btn-primary';
    document.getElementById('btnSplit').disabled = !s.recorder.recording;
    document.getElementById('btnLockCur').disabled = !s.recorder.recording;

    const btnFlash = document.getElementById('btnFlash');
    btnFlash.textContent = s.flashLed ? 'Flash: ON' : 'Flash: OFF';
    btnFlash.className = s.flashLed ? 'btn-warn' : '';

    if (s.sd.mounted) {
      const pct = s.sd.totalMB > 0 ? Math.min(100, Math.round((s.sd.usedMB / s.sd.totalMB) * 100)) : 0;
      document.getElementById('sdFill').style.width = pct + '%';
      document.getElementById('sdMeta').textContent = `${s.sd.type} | Used ${s.sd.usedMB} / ${s.sd.totalMB} MB (${pct}%)`;
    } else {
      document.getElementById('sdFill').style.width = '0%';
      document.getElementById('sdMeta').textContent = 'SD card not mounted';
    }

    document.getElementById('sysInfo').textContent =
      `v${s.version} | PSRAM ${s.psramMB.toFixed(1)}MB | Heap ${s.heapKB}KB | Up ${s.uptimeSec}s`;

    if (!formLoaded && s.settings) {
      formLoaded = true;
      document.getElementById('fFrameSize').value = String(s.settings.frameSize);
      document.getElementById('fQuality').value   = s.settings.jpegQuality;
      document.getElementById('fFps').value       = s.settings.targetFps;
      document.getElementById('fClipSec').value   = String(s.settings.clipDurationSec);
      document.getElementById('fApSsid').value    = s.settings.apSsid;
      document.getElementById('fStaSsid').value   = s.settings.staSsid || '';
      document.getElementById('fVflip').checked   = !!s.settings.vflip;
      document.getElementById('fHmirror').checked = !!s.settings.hmirror;
      document.getElementById('fAutoRec').checked = !!s.settings.autoRecord;
      document.getElementById('fLoopRec').checked = !!s.settings.loopRecord;
    }
  } catch (e) {}
}

async function saveSettings(ev) {
  ev.preventDefault();
  const params = new URLSearchParams();
  params.set('frameSize', document.getElementById('fFrameSize').value);
  params.set('jpegQuality', document.getElementById('fQuality').value);
  params.set('targetFps', document.getElementById('fFps').value);
  params.set('clipDurationSec', document.getElementById('fClipSec').value);
  params.set('vflip', document.getElementById('fVflip').checked ? '1' : '0');
  params.set('hmirror', document.getElementById('fHmirror').checked ? '1' : '0');
  params.set('autoRecord', document.getElementById('fAutoRec').checked ? '1' : '0');
  params.set('loopRecord', document.getElementById('fLoopRec').checked ? '1' : '0');
  params.set('apSsid', document.getElementById('fApSsid').value);
  const apPass = document.getElementById('fApPass').value;
  if (apPass.length > 0) params.set('apPass', apPass);
  params.set('staSsid', document.getElementById('fStaSsid').value);
  const staPass = document.getElementById('fStaPass').value;
  if (staPass.length > 0) params.set('staPass', staPass);

  const res = await postApi('/api/settings', params.toString());
  if (res && res.ok) {
    document.getElementById('fApPass').value = '';
    document.getElementById('fStaPass').value = '';
    toast(res.rebootRequired ? 'Saved (reboot to apply AP Wi-Fi changes)' : 'Settings saved & applied');
  }
}

async function rebootDevice() {
  if (!confirm('Finalize active recording and reboot dashcam?')) return;
  toast('Finalizing clip and rebooting...');
  await fetch('/api/reboot', { method: 'POST' }).catch(() => {});
  setTimeout(() => location.reload(), 5000);
}

window.addEventListener('load', () => {
  fetch('/api/time?epoch=' + Math.floor(Date.now() / 1000), { method: 'POST' }).catch(() => {});
  refreshStatus();
  loadFiles();
  setInterval(refreshStatus, 2000);
});
</script>
</body>
</html>
)rawliteral";
