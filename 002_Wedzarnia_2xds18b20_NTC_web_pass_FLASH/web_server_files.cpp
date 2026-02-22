// web_server_files.cpp - [NEW v4.0] Panel zarządzania plikami na W25Q128
// Endpointy:
//   GET  /files           – przeglądarka plików (HTML)
//   GET  /files/api/list  – lista plików JSON (?path=/dir)
//   GET  /files/api/read  – odczyt pliku (?path=/plik.txt)
//   POST /files/api/write – zapis pliku (body: path + content)
//   POST /files/api/upload– upload pliku binarnego (multipart)
//   POST /files/api/delete– usunięcie pliku/katalogu (body: path)
//   POST /files/api/mkdir – nowy katalog (body: path)
//   POST /files/api/rename– zmiana nazwy (body: old + new)

#include "web_server_files.h"
#include "web_server.h"     // dostęp do obiektu 'server'
#include "storage.h"
#include "config.h"
#include "hardware.h"
#include <Adafruit_LittleFS.h>
using namespace Adafruit_LittleFS_Namespace;

// requireAuth() zdefiniowane w web_server.cpp
extern bool requireAuth();
// Obiekt serwera zdefiniowany w web_server.cpp
extern WebServer server;

// ======================================================
// HTML – przeglądarka plików
// ======================================================
static const char HTML_FILE_MANAGER[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="pl">
<head>
<meta charset="utf-8">
<title>Flash File Manager</title>
<meta name="viewport" content="width=device-width,initial-scale=1">
<link rel="stylesheet" href="/style.css">
<style>
.fm-toolbar{display:flex;gap:8px;flex-wrap:wrap;align-items:center;padding:12px;
  background:rgba(0,0,0,.25);border-radius:10px;margin-bottom:12px;}
.fm-path{flex:1;font-family:'Courier New',monospace;font-size:.9em;color:#90caf9;
  word-break:break-all;padding:6px 10px;background:rgba(0,0,0,.3);border-radius:6px;}
.fm-table{width:100%;border-collapse:collapse;}
.fm-table th{background:rgba(255,255,255,.07);padding:8px 12px;text-align:left;
  font-size:.8em;text-transform:uppercase;letter-spacing:1px;color:#aaa;}
.fm-table td{padding:9px 12px;border-bottom:1px solid rgba(255,255,255,.05);
  font-size:.9em;vertical-align:middle;}
.fm-table tr:hover td{background:rgba(255,255,255,.04);}
.fm-name{cursor:pointer;color:#90caf9;}
.fm-name:hover{text-decoration:underline;}
.fm-name-dir{color:#ffb74d;}
.fm-name-dir::before{content:"📁 ";}
.fm-name-file::before{content:"📄 ";}
.fm-size{color:#888;font-family:monospace;font-size:.85em;text-align:right;}
.fm-actions{display:flex;gap:5px;justify-content:flex-end;}
.fm-btn{padding:5px 10px;border:none;border-radius:6px;cursor:pointer;
  font-size:.8em;font-weight:600;transition:all .2s;}
.fm-btn:hover{filter:brightness(1.2);}
.fm-btn-dl{background:#1976d2;color:#fff;}
.fm-btn-ed{background:#388e3c;color:#fff;}
.fm-btn-rm{background:#c62828;color:#fff;}
.fm-btn-up{background:#6a1b9a;color:#fff;}
.fm-btn-mkdir{background:#00695c;color:#fff;}
.fm-btn-new{background:#1565c0;color:#fff;}
.fm-empty{text-align:center;color:#555;padding:30px;font-style:italic;}
.upload-area{border:2px dashed rgba(255,255,255,.2);border-radius:10px;
  padding:20px;text-align:center;margin:12px 0;cursor:pointer;
  transition:border-color .2s;}
.upload-area:hover,.upload-area.dragover{border-color:#2196f3;background:rgba(33,150,243,.08);}
.upload-area input[type=file]{display:none;}
.modal{display:none;position:fixed;top:0;left:0;right:0;bottom:0;
  background:rgba(0,0,0,.7);z-index:100;align-items:center;justify-content:center;}
.modal.open{display:flex;}
.modal-box{background:#1e2a3a;border:1px solid rgba(255,255,255,.15);border-radius:14px;
  padding:24px;min-width:320px;max-width:90vw;max-height:85vh;display:flex;flex-direction:column;}
.modal-title{font-weight:700;font-size:1.1em;margin-bottom:16px;color:#90caf9;}
.modal-close{float:right;cursor:pointer;font-size:1.3em;line-height:1;}
textarea#editContent{flex:1;min-height:300px;resize:vertical;
  font-family:'Courier New',monospace;font-size:.85em;
  background:#0d1117;color:#c9d1d9;border:1px solid rgba(255,255,255,.15);
  border-radius:8px;padding:10px;width:100%;}
.progress-bar{height:6px;background:rgba(255,255,255,.1);border-radius:3px;overflow:hidden;margin:8px 0;}
.progress-fill{height:100%;background:#2196f3;width:0;transition:width .2s;border-radius:3px;}
.status-msg{padding:8px 12px;border-radius:6px;margin-top:8px;font-size:.9em;}
.status-ok{background:rgba(76,175,80,.2);color:#81c784;}
.status-err{background:rgba(244,67,54,.2);color:#ef9a9a;}
.breadcrumb{display:flex;flex-wrap:wrap;gap:4px;align-items:center;margin-bottom:10px;}
.breadcrumb a{color:#64b5f6;text-decoration:none;font-size:.9em;}
.breadcrumb a:hover{text-decoration:underline;}
.breadcrumb span{color:#555;font-size:.8em;}
.flash-info{display:flex;gap:12px;flex-wrap:wrap;margin-bottom:14px;}
.flash-stat{flex:1;min-width:120px;background:rgba(0,0,0,.25);border-radius:8px;
  padding:10px 14px;font-size:.85em;}
.flash-stat .lbl{color:#888;margin-bottom:4px;}
.flash-stat .val{font-family:monospace;font-weight:600;color:#e0e0e0;}
.flash-bar{height:4px;background:rgba(255,255,255,.1);border-radius:2px;overflow:hidden;margin-top:8px;}
.flash-bar-fill{height:100%;background:#4caf50;border-radius:2px;}
</style>
</head>
<body>
<div class="page-wrap" style="max-width:780px">
<div class="page-header"><h2>💾 Flash File Manager – W25Q128 (16MB)</h2></div>

<!-- Statystyki flash -->
<div class="flash-info" id="flashStats">
  <div class="flash-stat"><div class="lbl">Pojemność</div><div class="val" id="fs-total">-</div></div>
  <div class="flash-stat"><div class="lbl">Użyte</div><div class="val" id="fs-used">-</div><div class="flash-bar"><div class="flash-bar-fill" id="fs-bar" style="width:0"></div></div></div>
  <div class="flash-stat"><div class="lbl">Wolne</div><div class="val" id="fs-free">-</div></div>
  <div class="flash-stat"><div class="lbl">Status</div><div class="val" id="fs-status">-</div></div>
</div>

<!-- Toolbar -->
<div class="fm-toolbar">
  <div class="fm-path" id="currentPath">/</div>
  <button class="fm-btn fm-btn-up" onclick="goUp()">⬆ Wyżej</button>
  <button class="fm-btn fm-btn-mkdir" onclick="showMkdir()">📁 Nowy folder</button>
  <button class="fm-btn fm-btn-new" onclick="showNewFile()">📝 Nowy plik</button>
  <button class="fm-btn fm-btn-up" onclick="showUpload()" style="background:#7b1fa2">⬆ Upload</button>
  <button class="fm-btn" onclick="refresh()" style="background:#37474f">🔄</button>
</div>

<!-- Breadcrumb -->
<div class="breadcrumb" id="breadcrumb"></div>

<!-- Status -->
<div id="statusMsg" class="status-msg" style="display:none"></div>

<!-- Upload area -->
<div class="upload-area" id="uploadArea" style="display:none" onclick="document.getElementById('fileInput').click()">
  <input type="file" id="fileInput" multiple onchange="uploadFiles(this.files)">
  <div>📤 Kliknij lub przeciągnij pliki tutaj</div>
  <div class="progress-bar"><div class="progress-fill" id="uploadProgress"></div></div>
  <div id="uploadStatus" style="font-size:.85em;color:#aaa"></div>
</div>

<!-- Tabela plików -->
<div class="card" style="padding:0;overflow:auto">
<table class="fm-table">
  <thead>
    <tr>
      <th style="width:50%">Nazwa</th>
      <th style="width:15%">Rozmiar</th>
      <th style="width:35%">Akcje</th>
    </tr>
  </thead>
  <tbody id="fileList">
    <tr><td colspan="3" class="fm-empty">⏳ Ładowanie...</td></tr>
  </tbody>
</table>
</div>

<!-- Modal edytora -->
<div class="modal" id="editModal">
  <div class="modal-box" style="width:90vw;max-width:700px">
    <div class="modal-title">✏️ Edytor: <span id="editFilePath"></span>
      <span class="modal-close" onclick="closeModal('editModal')">✕</span>
    </div>
    <textarea id="editContent"></textarea>
    <div class="progress-bar"><div class="progress-fill" id="saveProgress" style="display:none"></div></div>
    <div style="display:flex;gap:8px;margin-top:12px">
      <button class="fm-btn fm-btn-ed" style="flex:1;padding:10px" onclick="saveFile()">💾 Zapisz</button>
      <button class="fm-btn fm-btn-rm" style="padding:10px" onclick="closeModal('editModal')">Anuluj</button>
    </div>
  </div>
</div>

<!-- Modal nowy plik -->
<div class="modal" id="newFileModal">
  <div class="modal-box">
    <div class="modal-title">📝 Nowy plik <span class="modal-close" onclick="closeModal('newFileModal')">✕</span></div>
    <label>Nazwa pliku:</label>
    <input type="text" id="newFileName" placeholder="np. test.prof" style="width:100%">
    <div style="display:flex;gap:8px;margin-top:12px">
      <button class="fm-btn fm-btn-new" style="flex:1;padding:10px" onclick="createNewFile()">✅ Utwórz i edytuj</button>
      <button class="fm-btn fm-btn-rm" style="padding:10px" onclick="closeModal('newFileModal')">Anuluj</button>
    </div>
  </div>
</div>

<!-- Modal nowy folder -->
<div class="modal" id="mkdirModal">
  <div class="modal-box">
    <div class="modal-title">📁 Nowy folder <span class="modal-close" onclick="closeModal('mkdirModal')">✕</span></div>
    <label>Nazwa folderu:</label>
    <input type="text" id="mkdirName" placeholder="np. moje_profile" style="width:100%">
    <div style="display:flex;gap:8px;margin-top:12px">
      <button class="fm-btn fm-btn-mkdir" style="flex:1;padding:10px" onclick="createDir()">✅ Utwórz</button>
      <button class="fm-btn fm-btn-rm" style="padding:10px" onclick="closeModal('mkdirModal')">Anuluj</button>
    </div>
  </div>
</div>

<!-- Modal zmiana nazwy -->
<div class="modal" id="renameModal">
  <div class="modal-box">
    <div class="modal-title">🔄 Zmień nazwę <span class="modal-close" onclick="closeModal('renameModal')">✕</span></div>
    <input type="hidden" id="renameOld">
    <label>Nowa nazwa/ścieżka:</label>
    <input type="text" id="renameNew" style="width:100%">
    <div style="display:flex;gap:8px;margin-top:12px">
      <button class="fm-btn fm-btn-ed" style="flex:1;padding:10px" onclick="doRename()">✅ Zmień</button>
      <button class="fm-btn fm-btn-rm" style="padding:10px" onclick="closeModal('renameModal')">Anuluj</button>
    </div>
  </div>
</div>

<a class="back-link" href="/">⬅️ Wróć do strony głównej</a>
</div>

<script>
let currentPath = '/';
let editingPath = '';

// Drag & drop
const uploadArea = document.getElementById('uploadArea');
uploadArea.addEventListener('dragover', e => { e.preventDefault(); uploadArea.classList.add('dragover'); });
uploadArea.addEventListener('dragleave', () => uploadArea.classList.remove('dragover'));
uploadArea.addEventListener('drop', e => {
  e.preventDefault(); uploadArea.classList.remove('dragover');
  uploadFiles(e.dataTransfer.files);
});

function fmtBytes(b) {
  if (b >= 1048576) return (b/1048576).toFixed(2) + ' MB';
  if (b >= 1024)    return (b/1024).toFixed(1) + ' KB';
  return b + ' B';
}

function showStatus(msg, ok=true) {
  const el = document.getElementById('statusMsg');
  el.textContent = msg;
  el.className = 'status-msg ' + (ok ? 'status-ok' : 'status-err');
  el.style.display = 'block';
  setTimeout(() => { el.style.display = 'none'; }, 4000);
}

function updateBreadcrumb(path) {
  const parts = path.split('/').filter(Boolean);
  const bc = document.getElementById('breadcrumb');
  bc.innerHTML = '<a href="#" onclick="navigate(\'/\')">🏠 Root</a>';
  let acc = '';
  parts.forEach((p, i) => {
    acc += '/' + p;
    const aPath = acc;
    bc.innerHTML += ' <span>›</span> ';
    if (i < parts.length - 1) {
      bc.innerHTML += `<a href="#" onclick="navigate('${aPath}')">${p}</a>`;
    } else {
      bc.innerHTML += `<span style="color:#eee">${p}</span>`;
    }
  });
}

function navigate(path) {
  currentPath = path;
  document.getElementById('currentPath').textContent = path;
  updateBreadcrumb(path);
  loadDir(path);
}

function refresh() { loadDir(currentPath); loadFlashInfo(); }

function goUp() {
  if (currentPath === '/') return;
  const parts = currentPath.split('/').filter(Boolean);
  parts.pop();
  navigate(parts.length === 0 ? '/' : '/' + parts.join('/'));
}

function loadDir(path) {
  const tbody = document.getElementById('fileList');
  tbody.innerHTML = '<tr><td colspan="3" class="fm-empty">⏳ Ładowanie...</td></tr>';

  fetch('/files/api/list?path=' + encodeURIComponent(path))
    .then(r => r.json())
    .then(items => {
      if (!items || items.length === 0) {
        tbody.innerHTML = '<tr><td colspan="3" class="fm-empty">📭 Pusty katalog</td></tr>';
        return;
      }
      // Sortuj: foldery pierwsze
      items.sort((a, b) => {
        if (a.isDir !== b.isDir) return a.isDir ? -1 : 1;
        return a.name.localeCompare(b.name);
      });
      tbody.innerHTML = '';
      items.forEach(item => {
        const tr = document.createElement('tr');
        const fullPath = item.path || (path.endsWith('/') ? path + item.name : path + '/' + item.name);
        const nameClass = item.isDir ? 'fm-name fm-name-dir' : 'fm-name fm-name-file';
        const sizeStr = item.isDir ? '—' : fmtBytes(item.size);
        const actionsDir = item.isDir ?
          `<button class="fm-btn" style="background:#37474f" onclick="showRename('${fullPath}','${item.name}')">🔄</button>
           <button class="fm-btn fm-btn-rm" onclick="deleteItem('${fullPath}',true)">🗑️</button>` : '';
        const actionsFile =
          `<button class="fm-btn fm-btn-dl" onclick="downloadFile('${fullPath}')">⬇</button>
           <button class="fm-btn fm-btn-ed" onclick="editFile('${fullPath}')">✏️</button>
           <button class="fm-btn" style="background:#37474f" onclick="showRename('${fullPath}','${item.name}')">🔄</button>
           <button class="fm-btn fm-btn-rm" onclick="deleteItem('${fullPath}',false)">🗑️</button>`;
        tr.innerHTML = `
          <td>
            <span class="${nameClass}" onclick="${item.isDir ? "navigate('" + fullPath + "')" : "editFile('" + fullPath + "')"}">
              ${item.name}
            </span>
          </td>
          <td class="fm-size">${sizeStr}</td>
          <td class="fm-actions">${item.isDir ? actionsDir : actionsFile}</td>`;
        tbody.appendChild(tr);
      });
    })
    .catch(e => {
      tbody.innerHTML = '<tr><td colspan="3" class="fm-empty" style="color:#ef9a9a">❌ Błąd ładowania: ' + e + '</td></tr>';
    });
}

function loadFlashInfo() {
  fetch('/files/api/info')
    .then(r => r.json())
    .then(d => {
      document.getElementById('fs-total').textContent  = fmtBytes(d.total);
      document.getElementById('fs-used').textContent   = fmtBytes(d.used);
      document.getElementById('fs-free').textContent   = fmtBytes(d.free);
      document.getElementById('fs-status').textContent = d.ready ? '✅ OK' : '❌ Błąd';
      const pct = d.total > 0 ? Math.round(d.used / d.total * 100) : 0;
      const bar = document.getElementById('fs-bar');
      bar.style.width = pct + '%';
      bar.style.background = pct > 80 ? '#f44336' : pct > 60 ? '#ff9800' : '#4caf50';
    }).catch(() => {
      document.getElementById('fs-status').textContent = '❌ Błąd';
    });
}

// ======================================================
// Edytor pliku
// ======================================================
function editFile(path) {
  editingPath = path;
  document.getElementById('editFilePath').textContent = path;
  document.getElementById('editContent').value = '⏳ Ładowanie...';
  document.getElementById('editModal').classList.add('open');

  fetch('/files/api/read?path=' + encodeURIComponent(path))
    .then(r => r.text())
    .then(content => { document.getElementById('editContent').value = content; })
    .catch(e => { document.getElementById('editContent').value = 'BŁĄD: ' + e; });
}

function saveFile() {
  const content = document.getElementById('editContent').value;
  const body = new URLSearchParams();
  body.append('path', editingPath);
  body.append('content', content);

  fetch('/files/api/write', { method: 'POST', body })
    .then(r => r.json())
    .then(d => {
      if (d.ok) { showStatus('✅ Zapisano: ' + editingPath); closeModal('editModal'); }
      else { showStatus('❌ Błąd zapisu: ' + (d.error || '?'), false); }
    })
    .catch(e => showStatus('❌ Błąd: ' + e, false));
}

// ======================================================
// Usuwanie
// ======================================================
function deleteItem(path, isDir) {
  const what = isDir ? 'katalog' : 'plik';
  if (!confirm(`Usunąć ${what}?\n${path}`)) return;

  const body = new URLSearchParams({ path });
  fetch('/files/api/delete', { method: 'POST', body })
    .then(r => r.json())
    .then(d => {
      if (d.ok) { showStatus('✅ Usunięto: ' + path); refresh(); }
      else { showStatus('❌ Błąd: ' + (d.error || '?'), false); }
    })
    .catch(e => showStatus('❌ ' + e, false));
}

// ======================================================
// Pobieranie
// ======================================================
function downloadFile(path) {
  window.location.href = '/files/api/download?path=' + encodeURIComponent(path);
}

// ======================================================
// Nowy plik
// ======================================================
function showNewFile() { document.getElementById('newFileModal').classList.add('open'); }
function createNewFile() {
  const name = document.getElementById('newFileName').value.trim();
  if (!name) { alert('Podaj nazwę pliku!'); return; }
  const fullPath = currentPath.endsWith('/') ? currentPath + name : currentPath + '/' + name;
  closeModal('newFileModal');
  document.getElementById('newFileName').value = '';

  // Utwórz pusty plik i otwórz edytor
  const body = new URLSearchParams({ path: fullPath, content: '' });
  fetch('/files/api/write', { method: 'POST', body })
    .then(r => r.json())
    .then(d => {
      if (d.ok) { refresh(); editFile(fullPath); }
      else { showStatus('❌ Błąd tworzenia: ' + (d.error || '?'), false); }
    });
}

// ======================================================
// Nowy folder
// ======================================================
function showMkdir() { document.getElementById('mkdirModal').classList.add('open'); }
function createDir() {
  const name = document.getElementById('mkdirName').value.trim();
  if (!name) { alert('Podaj nazwę folderu!'); return; }
  const fullPath = currentPath.endsWith('/') ? currentPath + name : currentPath + '/' + name;
  closeModal('mkdirModal');
  document.getElementById('mkdirName').value = '';

  const body = new URLSearchParams({ path: fullPath });
  fetch('/files/api/mkdir', { method: 'POST', body })
    .then(r => r.json())
    .then(d => {
      if (d.ok) { showStatus('✅ Folder utworzony'); refresh(); }
      else { showStatus('❌ Błąd: ' + (d.error || '?'), false); }
    });
}

// ======================================================
// Zmiana nazwy
// ======================================================
function showRename(oldPath, shortName) {
  document.getElementById('renameOld').value = oldPath;
  document.getElementById('renameNew').value = shortName;
  document.getElementById('renameModal').classList.add('open');
}
function doRename() {
  const oldPath = document.getElementById('renameOld').value;
  const newName = document.getElementById('renameNew').value.trim();
  if (!newName) { alert('Podaj nową nazwę!'); return; }

  // Jeśli nowa nazwa nie zawiera '/', to traktujemy jako nową nazwę w tym samym katalogu
  let newPath = newName;
  if (!newName.startsWith('/')) {
    const parts = oldPath.split('/');
    parts[parts.length - 1] = newName;
    newPath = parts.join('/');
  }

  closeModal('renameModal');
  const body = new URLSearchParams({ old: oldPath, new: newPath });
  fetch('/files/api/rename', { method: 'POST', body })
    .then(r => r.json())
    .then(d => {
      if (d.ok) { showStatus('✅ Zmieniono nazwę'); refresh(); }
      else { showStatus('❌ Błąd: ' + (d.error || '?'), false); }
    });
}

// ======================================================
// Upload
// ======================================================
function showUpload() {
  const area = document.getElementById('uploadArea');
  area.style.display = area.style.display === 'none' ? 'block' : 'none';
}

function uploadFiles(files) {
  if (!files || files.length === 0) return;
  const progress = document.getElementById('uploadProgress');
  const statusEl = document.getElementById('uploadStatus');

  let i = 0;
  function uploadNext() {
    if (i >= files.length) {
      statusEl.textContent = '✅ Wszystkie pliki przesłane';
      showStatus('✅ Upload zakończony (' + files.length + ' pliki)');
      refresh();
      return;
    }
    const file = files[i++];
    const destPath = currentPath.endsWith('/') ? currentPath + file.name : currentPath + '/' + file.name;
    statusEl.textContent = '⬆ ' + file.name + ' (' + i + '/' + files.length + ')';

    const formData = new FormData();
    formData.append('path', destPath);
    formData.append('file', file);

    const xhr = new XMLHttpRequest();
    xhr.open('POST', '/files/api/upload');
    xhr.upload.onprogress = e => {
      if (e.lengthComputable) progress.style.width = Math.round(e.loaded / e.total * 100) + '%';
    };
    xhr.onload = () => {
      progress.style.width = '0';
      try {
        const d = JSON.parse(xhr.responseText);
        if (!d.ok) { showStatus('❌ Błąd uploadu ' + file.name + ': ' + (d.error || xhr.status), false); }
      } catch(e) {}
      uploadNext();
    };
    xhr.onerror = () => { showStatus('❌ Błąd sieci podczas uploadu', false); progress.style.width = '0'; };
    xhr.send(formData);
  }
  uploadNext();
}

function closeModal(id) { document.getElementById(id).classList.remove('open'); }

// Zamknięcie modala kliknięciem tła
document.querySelectorAll('.modal').forEach(m => {
  m.addEventListener('click', e => { if (e.target === m) m.classList.remove('open'); });
});

// Start
loadFlashInfo();
navigate('/');
</script>
</body>
</html>)rawliteral";

// ======================================================
// HANDLERY API
// ======================================================

void registerFileManagerRoutes() {
    // Strona główna file managera
    server.on("/files", HTTP_GET, []() {
        if (!requireAuth()) return;
        server.send_P(200, "text/html", HTML_FILE_MANAGER);
    });

    // Lista plików w katalogu
    server.on("/files/api/list", HTTP_GET, []() {
        if (!requireAuth()) return;
        String path = server.hasArg("path") ? server.arg("path") : "/";
        if (path.isEmpty()) path = "/";
        String json = storage_list_dir_json(path.c_str());
        server.send(200, "application/json", json);
    });

    // Informacje o flash
    server.on("/files/api/info", HTTP_GET, []() {
        if (!requireAuth()) return;
        bool ready = isFlashReady();
        uint64_t total = getFlashTotalBytes();
        uint64_t used  = getFlashUsedBytes();
        uint64_t free_ = (total > used) ? total - used : 0;

        char json[128];
        snprintf(json, sizeof(json),
            "{\"ready\":%s,\"total\":%llu,\"used\":%llu,\"free\":%llu,\"jedec\":\"0xEF4018\"}",
            ready ? "true" : "false", total, used, free_);
        server.send(200, "application/json", json);
    });

    // Odczyt pliku (treść tekstowa)
    server.on("/files/api/read", HTTP_GET, []() {
        if (!requireAuth()) return;
        if (!server.hasArg("path")) { server.send(400, "text/plain", "Brak path"); return; }
        String path = server.arg("path");
        String content = storage_read_file(path.c_str());
        // Wyślij jako plain/text
        server.send(200, "text/plain; charset=utf-8", content);
    });

    // Zapis pliku (text)
    server.on("/files/api/write", HTTP_POST, []() {
        if (!requireAuth()) return;
        if (!server.hasArg("path") || !server.hasArg("content")) {
            server.send(400, "application/json", "{\"ok\":false,\"error\":\"Brak path lub content\"}");
            return;
        }
        String path    = server.arg("path");
        String content = server.arg("content");

        // Zabezpieczenie przed zbyt dużymi plikami
        if (content.length() > 65536) {
            server.send(413, "application/json", "{\"ok\":false,\"error\":\"Plik zbyt duzy (max 64KB)\"}");
            return;
        }

        bool ok = storage_write_file(path.c_str(), content);
        if (ok) {
            server.send(200, "application/json", "{\"ok\":true}");
        } else {
            server.send(500, "application/json", "{\"ok\":false,\"error\":\"Blad zapisu\"}");
        }
    });

    // Upload binarny (multipart)
    server.on("/files/api/upload", HTTP_POST,
        []() {
            if (!requireAuth()) return;
            server.send(200, "application/json", "{\"ok\":true}");
        },
        []() {
            // Sprawdzenie autoryzacji dla uploadu
            if (!server.authenticate(storage_get_auth_user(), storage_get_auth_pass())) {
                server.requestAuthentication(BASIC_AUTH, "Wedzarnia", "Wymagane logowanie");
                return;
            }

            HTTPUpload& upload = server.upload();
            static String uploadPath;
            static Adafruit_LittleFS_Namespace::File uploadFile;

            if (upload.status == UPLOAD_FILE_START) {
                // Ścieżka docelowa
                if (server.hasArg("path")) {
                    uploadPath = server.arg("path");
                } else {
                    uploadPath = "/" + String(upload.filename.c_str());
                }
                LOG_FMT(LOG_LEVEL_INFO, "Upload start: %s", uploadPath.c_str());

                if (isFlashReady()) {
                    // Usuń jeśli istnieje
                    if (getFlashFS()->exists(uploadPath.c_str())) {
                        getFlashFS()->remove(uploadPath.c_str());
                    }
                    uploadFile = getFlashFS()->open(uploadPath.c_str(), FILE_WRITE);
                    if (!uploadFile) {
                        LOG_FMT(LOG_LEVEL_ERROR, "Cannot open for upload: %s", uploadPath.c_str());
                    }
                }

            } else if (upload.status == UPLOAD_FILE_WRITE) {
                if (uploadFile) {
                    uploadFile.write(upload.buf, upload.currentSize);
                }

            } else if (upload.status == UPLOAD_FILE_END) {
                if (uploadFile) {
                    uploadFile.close();
                    LOG_FMT(LOG_LEVEL_INFO, "Upload done: %s (%u bytes)", uploadPath.c_str(), upload.totalSize);
                } else {
                    LOG_FMT(LOG_LEVEL_ERROR, "Upload failed: %s", uploadPath.c_str());
                }

            } else if (upload.status == UPLOAD_FILE_ABORTED) {
                if (uploadFile) {
                    uploadFile.close();
                    getFlashFS()->remove(uploadPath.c_str());
                }
                log_msg(LOG_LEVEL_WARN, "Upload aborted");
            }
        }
    );

    // Pobieranie pliku
    server.on("/files/api/download", HTTP_GET, []() {
        if (!requireAuth()) return;
        if (!server.hasArg("path")) { server.send(400, "text/plain", "Brak path"); return; }
        String path = server.arg("path");

        if (!isFlashReady() || !getFlashFS()->exists(path.c_str())) {
            server.send(404, "text/plain", "Plik nie znaleziony");
            return;
        }

        Adafruit_LittleFS_Namespace::File f = getFlashFS()->open(path.c_str(), FILE_READ);
        if (!f) { server.send(500, "text/plain", "Nie można otworzyć"); return; }

        // Wyciągnij nazwę pliku
        const char* slash = strrchr(path.c_str(), '/');
        String filename = slash ? String(slash + 1) : path;

        server.sendHeader("Content-Disposition", "attachment; filename=\"" + filename + "\"");
        server.sendHeader("Content-Length", String(f.size()));
        server.setContentLength(f.size());
        server.send(200, "application/octet-stream", "");

        // Streaming
        uint8_t buf[512];
        while (f.available()) {
            int len = f.read(buf, sizeof(buf));
            if (len > 0) server.client().write(buf, len);
        }
        f.close();
    });

    // Usuwanie
    server.on("/files/api/delete", HTTP_POST, []() {
        if (!requireAuth()) return;
        if (!server.hasArg("path")) {
            server.send(400, "application/json", "{\"ok\":false,\"error\":\"Brak path\"}");
            return;
        }
        String path = server.arg("path");

        // Zabezpieczenie: nie usuwaj katalogów systemowych
        if (path == "/" || path == "/profiles" || path == "/logs" || path == "/backup") {
            server.send(403, "application/json",
                "{\"ok\":false,\"error\":\"Nie mozna usunac katalogu systemowego\"}");
            return;
        }

        bool ok = storage_delete_file(path.c_str());
        if (ok) {
            server.send(200, "application/json", "{\"ok\":true}");
        } else {
            server.send(500, "application/json", "{\"ok\":false,\"error\":\"Blad usuwania\"}");
        }
    });

    // Tworzenie katalogu
    server.on("/files/api/mkdir", HTTP_POST, []() {
        if (!requireAuth()) return;
        if (!server.hasArg("path")) {
            server.send(400, "application/json", "{\"ok\":false,\"error\":\"Brak path\"}");
            return;
        }
        String path = server.arg("path");
        bool ok = storage_mkdir(path.c_str());
        if (ok) {
            server.send(200, "application/json", "{\"ok\":true}");
        } else {
            server.send(500, "application/json", "{\"ok\":false,\"error\":\"Blad mkdir\"}");
        }
    });

    // Zmiana nazwy / przenoszenie
    server.on("/files/api/rename", HTTP_POST, []() {
        if (!requireAuth()) return;
        if (!server.hasArg("old") || !server.hasArg("new")) {
            server.send(400, "application/json", "{\"ok\":false,\"error\":\"Brak old/new\"}");
            return;
        }
        String oldPath = server.arg("old");
        String newPath = server.arg("new");

        bool ok = storage_rename_file(oldPath.c_str(), newPath.c_str());
        if (ok) {
            server.send(200, "application/json", "{\"ok\":true}");
        } else {
            server.send(500, "application/json", "{\"ok\":false,\"error\":\"Blad rename\"}");
        }
    });

    LOG_FMT(LOG_LEVEL_INFO, "File manager routes registered (/files, /files/api/*)");
}
