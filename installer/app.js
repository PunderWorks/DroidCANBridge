// app.js: the installer page. Wiring only: the protocol, the settings record
// and the install order live in js/, where the tests cover them.

import { configProblem, defaultConfig, findProfile, FORMATS, PROFILE_CUSTOM, PROFILES } from './js/settings.js';
import { Stm32Boot } from './js/stm32boot.js';
import {
  hasFirmware, identify, installedSummary, readBootState, readInstalled, readSettings, sha256Hex, startFirmware, writeFirmware, writeSettings,
} from './js/installer.js';
import { WebSerialTransport } from './js/webserial.js';

const $ = (id) => document.getElementById(id);
const ui = {
  connect: $('connect'), disconnect: $('disconnect'), install: $('install'), save: $('save'),
  board: $('board'), chip: $('board-chip'), firmware: $('board-firmware'), boot: $('board-boot'), saved: $('board-settings'),
  nodeId: $('node-id'), profile: $('profile'), profileHint: $('profile-hint'), customUart: $('custom-uart'),
  baud: $('baud'), format: $('format'), label: $('label'), formError: $('form-error'),
  firmwareInfo: $('firmware-info'), progress: $('progress'), status: $('status'), log: $('log'),
};

let transport = null;
let boot = null;
let manifest = null;
let busy = false;
let installed = null;  // readInstalled() of the connected bridge

function log(msg) {
  ui.log.textContent += `${new Date().toLocaleTimeString()}  ${msg}\n`;
  ui.log.scrollTop = ui.log.scrollHeight;
}

function status(msg, cls = '') {
  ui.status.textContent = msg;
  ui.status.className = cls;
  if (msg) log(msg);
}

function formatName(id) {
  return (FORMATS.find((f) => f.id === id) || { name: '?' }).name;
}

// ---- Form -----------------------------------------------------------------------

for (const p of PROFILES) ui.profile.add(new Option(p.name, String(p.id)));
for (const f of FORMATS) ui.format.add(new Option(f.name, String(f.id)));

function showProfile() {
  const p = findProfile(Number(ui.profile.value));
  const custom = !p || p.id === PROFILE_CUSTOM;
  ui.customUart.hidden = !custom;
  ui.profileHint.textContent = custom
    ? 'Set the baud rate and format your device uses.'
    : `Starts the device port at ${p.baud} ${formatName(p.format)}, ${p.name}'s default.`;
}

function readForm() {
  const profile = Number(ui.profile.value);
  const p = findProfile(profile);
  const custom = !p || profile === PROFILE_CUSTOM;
  return {
    nodeId: Number(ui.nodeId.value),
    profile,
    baud: custom ? Number(ui.baud.value) : p.baud,
    format: custom ? Number(ui.format.value) : p.format,
    label: ui.label.value.trim(),
  };
}

function fillForm(c) {
  ui.nodeId.value = c.nodeId;
  if (!findProfile(c.profile)) ui.profile.add(new Option(`Profile ${c.profile}`, String(c.profile)));
  ui.profile.value = String(c.profile);
  ui.baud.value = c.baud;
  ui.format.value = String(c.format);
  ui.label.value = c.label;
  showProfile();
}

function formProblem() {
  const problem = configProblem(readForm());
  ui.formError.textContent = problem || '';
  return problem;
}

// The install button says what it will do for the connected bridge.
function installLabel() {
  const available = manifest && manifest.version ? manifest.version : null;
  if (installed) return installedSummary(installed, available).action || 'Install firmware and save settings';
  return available ? `Install firmware ${available}` : 'Install firmware and save settings';
}

function refreshButtons() {
  ui.install.textContent = installLabel();
  const ready = !!boot && !busy;
  ui.connect.disabled = busy || !navigator.serial;
  ui.connect.hidden = !!boot;
  ui.disconnect.hidden = !boot;
  ui.disconnect.disabled = busy;
  ui.install.disabled = !ready || !manifest || !manifest.version;
  ui.save.disabled = !ready;
}

ui.profile.addEventListener('change', () => { showProfile(); formProblem(); });
for (const el of [ui.nodeId, ui.baud, ui.format, ui.label]) el.addEventListener('input', formProblem);

// ---- Firmware -------------------------------------------------------------------

async function loadManifest() {
  try {
    const res = await fetch('firmware/manifest.json', { cache: 'no-cache' });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    manifest = await res.json();
  } catch (e) {
    manifest = null;
    ui.firmwareInfo.textContent = `Couldn't load the firmware details (${e.message}). Saving settings still works.`;
    return;
  }
  if (!manifest.version) {
    ui.firmwareInfo.textContent = 'No firmware release has been published yet. Saving settings still works.';
  } else {
    ui.firmwareInfo.innerHTML = '';
    ui.firmwareInfo.append(`Firmware ${manifest.version} (${manifest.size.toLocaleString()} bytes). `);
    if (manifest.release_url) {
      const a = document.createElement('a');
      a.href = manifest.release_url;
      a.textContent = 'Release notes';
      ui.firmwareInfo.append(a);
    }
  }
}

async function fetchImage() {
  const res = await fetch(`firmware/${manifest.file}`, { cache: 'no-cache' });
  if (!res.ok) throw new Error(`Couldn't download the firmware (HTTP ${res.status}).`);
  const image = new Uint8Array(await res.arrayBuffer());
  if (image.length !== manifest.size || (await sha256Hex(image)) !== manifest.sha256) {
    throw new Error('The downloaded firmware doesn\'t match its checksum. Reload the page and try again.');
  }
  return image;
}

// ---- Connection -----------------------------------------------------------------

async function connect() {
  let port;
  try {
    port = await navigator.serial.requestPort();
  } catch (_) {
    return;  // picker cancelled
  }
  busy = true;
  refreshButtons();
  try {
    transport = new WebSerialTransport(port);
    await transport.open();
    status('Resetting the bridge into its bootloader…');
    await transport.reset();
    const b = new Stm32Boot(transport);
    const info = await identify(b);
    boot = b;
    ui.chip.textContent = `STM32C092, bootloader ${info.version}`;
    installed = await readInstalled(b);
    ui.firmware.textContent = installedSummary(installed, manifest && manifest.version ? manifest.version : null).text;
    const state = await readBootState(b);
    if (!state) {
      ui.boot.textContent = 'unknown (option bytes unreadable)';
      ui.boot.className = 'warn';
    } else if (state.protected) {
      ui.boot.textContent = 'read protection is on: this installer can\'t update this chip';
      ui.boot.className = 'bad';
    } else if (state.bootFromPin) {
      ui.boot.textContent = 'works (hold BOOT through a reset to reach the bootloader)';
      ui.boot.className = 'ok';
    } else {
      ui.boot.textContent = 'not yet enabled: the firmware turns it on when it first starts';
      ui.boot.className = 'warn';
    }
    const saved = await readSettings(b);
    if (saved.config) {
      fillForm(saved.config);
      const p = findProfile(saved.config.profile);
      ui.saved.textContent = `node ${saved.config.nodeId}, ${p ? p.name : `profile ${saved.config.profile}`}` +
        `${saved.config.label ? `, "${saved.config.label}"` : ''} (loaded into the form)`;
      ui.saved.className = 'ok';
    } else {
      ui.saved.textContent = saved.status;
      ui.saved.className = saved.status === 'not configured' ? '' : 'warn';
    }
    ui.board.hidden = false;
    status('Connected. You can release BOOT.', 'ok');
  } catch (e) {
    status(`${e.message}. Hold BOOT and try again.`, 'bad');
    await disconnect();
  } finally {
    busy = false;
    refreshButtons();
  }
}

async function disconnect() {
  boot = null;
  installed = null;
  ui.board.hidden = true;
  if (transport) {
    const t = transport;
    transport = null;
    try { await t.close(); } catch (_) { /* gone */ }
  }
  refreshButtons();
}

// ---- Install --------------------------------------------------------------------

async function run(withFirmware) {
  if (formProblem()) return;
  const config = readForm();
  busy = true;
  refreshButtons();
  ui.progress.hidden = !withFirmware;
  ui.progress.value = 0;
  try {
    if (withFirmware) {
      status(`Downloading firmware ${manifest.version}…`);
      const image = await fetchImage();
      status('Writing firmware…');
      await writeFirmware(boot, image, (done, total) => { ui.progress.value = done / total; });
      log(`Firmware ${manifest.version} written and verified.`);
    }
    status('Saving settings…');
    await writeSettings(boot, config);
    log(`Settings saved: node ${config.nodeId}, profile ${config.profile}, ${config.baud} ${formatName(config.format)}, "${config.label}".`);
    if (!(await hasFirmware(boot))) {
      status('Settings saved. This bridge has no firmware yet: click Install firmware and save settings.', 'warn');
      return;
    }
    await startFirmware(boot);
    status(`Done. The bridge is running as node ${config.nodeId}${config.label ? ` ("${config.label}")` : ''}.`, 'ok');
    await disconnect();
  } catch (e) {
    status(`${e.message}. Nothing is lost: reconnect (holding BOOT) and run it again.`, 'bad');
  } finally {
    busy = false;
    refreshButtons();
  }
}

ui.connect.addEventListener('click', connect);
ui.disconnect.addEventListener('click', disconnect);
ui.install.addEventListener('click', () => run(true));
ui.save.addEventListener('click', () => run(false));

if (!navigator.serial) $('unsupported').hidden = false;
fillForm(defaultConfig());
refreshButtons();
loadManifest().then(refreshButtons);
