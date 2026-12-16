"use strict";

const $ = (id) => document.getElementById(id);
const STORAGE_SERVERS = "ngm-pc-servers";
const STORAGE_SAVED = "ngm-pc-saved";
const STORAGE_SELECTED = "ngm-pc-selected";
const ICON_FALLBACK = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M5 8.5 12 4l7 4.5v7L12 20l-7-4.5z"/><path d="m5.5 8.8 6.5 4 6.5-4M12 13v6"/></svg>';

let officialServers = [];
let localServers = readJson(STORAGE_SERVERS, []).filter((server) =>
  server && typeof server.id === "string" && typeof server.name === "string" &&
  typeof server.host === "string" && Number.isInteger(Number(server.port)) &&
  ["standard", "modded"].includes(server.mode));
let savedServers = new Set(readJson(STORAGE_SAVED, []).filter((id) => typeof id === "string"));
let selectedId = safeGet(STORAGE_SELECTED) || "";
let activeView = "official";
let authMode = "login";
let accountName = "";
let listLoading = false;
let listError = "";
let toastTimer;

function safeGet(key) {
  try { return localStorage.getItem(key); }
  catch { return null; }
}

function readJson(key, fallback) {
  try {
    const value = JSON.parse(localStorage.getItem(key) || "null");
    return Array.isArray(value) ? value : fallback;
  } catch {
    return fallback;
  }
}

function store(key, value) {
  try {
    localStorage.setItem(key, JSON.stringify(value));
    return true;
  } catch {
    showToast("Lokaler Speicher ist nicht verfügbar. Änderungen wurden nicht gespeichert.", true);
    return false;
  }
}

function showToast(message, error = false) {
  const toast = $("toast");
  toast.textContent = message;
  toast.classList.toggle("error", error);
  toast.classList.add("show");
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => toast.classList.remove("show"), 3200);
}

function setApiStatus(state, message) {
  $("api-dot").className = "state-dot" + (state ? " " + state : "");
  $("api-state-text").textContent = message;
}

function token() {
  try { return sessionStorage.getItem("ngm-token"); }
  catch { return null; }
}

function setAccount(name, loading = false) {
  accountName = name || "";
  const loggedIn = Boolean(accountName);
  $("account-label").textContent = loading ? "Prüfe Konto…" : loggedIn ? accountName : "Konto";
  $("avatar").hidden = !loggedIn;
  $("avatar").textContent = loggedIn ? accountName.slice(0, 1).toUpperCase() : "";
  $("auth-session").hidden = !loggedIn;
  $("auth-form").hidden = loggedIn;
  $("auth-tabs").hidden = loggedIn;
  $("session-name").textContent = accountName;
  $("auth-title").textContent = loggedIn ? "Konto aktiv" : authMode === "register" ? "Konto erstellen" : "Anmelden";
  $("auth-description").textContent = loggedIn
    ? "Angemeldet für Kontofunktionen und Serververwaltung."
    : authMode === "register"
      ? "Erstelle ein Konto für Kontofunktionen und Serververwaltung."
      : "Kontozugriff für deine registrierten Server.";
}

function openAuth() {
  setAccount(accountName);
  $("auth-dialog").showModal();
  if (!accountName) $("auth-name").focus();
}

function setAuthMode(mode) {
  authMode = mode;
  const register = mode === "register";
  $("auth-login-tab").classList.toggle("active", !register);
  $("auth-register-tab").classList.toggle("active", register);
  $("auth-login-tab").setAttribute("aria-pressed", String(!register));
  $("auth-register-tab").setAttribute("aria-pressed", String(register));
  $("confirm-wrap").hidden = !register;
  $("auth-password").autocomplete = register ? "new-password" : "current-password";
  $("auth-submit").textContent = register ? "Konto erstellen" : "Anmelden";
  $("auth-message").textContent = "";
  $("auth-message").classList.remove("ok");
  setAccount("");
}

function serverAddress(server) {
  const host = server.host.includes(":") ? "[" + server.host + "]" : server.host;
  return host + ":" + server.port;
}

function allServers() {
  return [
    ...officialServers.map((server) => ({ ...server, official: true, id: "official-" + server.id })),
    ...localServers.map((server) => ({ ...server, official: false })),
  ];
}

function matchesView(server) {
  if (activeView === "official") return server.official;
  if (activeView === "saved") return savedServers.has(server.id);
  return true;
}

function selectedServer() {
  return allServers().find((server) => server.id === selectedId) || null;
}

function setSelected(id) {
  selectedId = id || "";
  try {
    if (selectedId) localStorage.setItem(STORAGE_SELECTED, selectedId);
    else localStorage.removeItem(STORAGE_SELECTED);
  } catch { /* selection remains available for this page */ }
}

function iconUrl(server) {
  const candidate = server.icon_url || server.logo_url || server.icon || server.logo;
  if (typeof candidate !== "string" || candidate.length > 2048) return "";
  try {
    const url = new URL(candidate, window.location.href);
    return url.protocol === "https:" ? url.href : "";
  } catch {
    return "";
  }
}

function createServerIcon(server, large = false) {
  const icon = document.createElement("span");
  icon.className = "server-icon" + (large ? " detail-icon" : "");
  const src = iconUrl(server);
  if (src) {
    const image = document.createElement("img");
    image.src = src;
    image.alt = "";
    image.loading = "lazy";
    image.referrerPolicy = "no-referrer";
    image.addEventListener("error", () => { icon.innerHTML = ICON_FALLBACK; }, { once: true });
    icon.append(image);
  } else {
    icon.innerHTML = ICON_FALLBACK;
  }
  return icon;
}

function serverDescription(server) {
  if (typeof server.description === "string" && server.description.trim()) return server.description.trim();
  return server.official ? "Keine Beschreibung hinterlegt." : "Lokal gespeicherter Server.";
}

function statusInfo(server) {
  const value = typeof server.status === "string" ? server.status.trim() : "";
  const normalized = value.toLowerCase();
  const cls = ["online", "offline"].includes(normalized) ? normalized : value ? "unknown" : server.official ? "listed" : "unknown";
  const text = value || (server.official ? "Gelistet" : "Keine Statusdaten");
  return { cls, text };
}

function appendInfoRow(list, label, value, code = false) {
  if (value === undefined || value === null || value === "") return;
  const row = document.createElement("div");
  row.className = "info-row";
  const key = document.createElement("dt");
  key.textContent = label;
  const detail = document.createElement("dd");
  if (code) {
    const text = document.createElement("code");
    text.textContent = String(value);
    detail.append(text);
  } else {
    detail.textContent = String(value);
  }
  row.append(key, detail);
  list.append(row);
}

function makeButton(label, className, handler) {
  const button = document.createElement("button");
  button.type = "button";
  button.className = className;
  button.textContent = label;
  button.addEventListener("click", handler);
  return button;
}

function renderList() {
  const list = $("server-list");
  const query = $("search").value.trim().toLocaleLowerCase();
  const servers = allServers().filter((server) => {
    if (!matchesView(server)) return false;
    return !query || [server.name, server.host, server.mode, server.description]
      .some((value) => String(value || "").toLocaleLowerCase().includes(query));
  });
  $("saved-count").textContent = String(savedServers.size);
  $("server-total").textContent = `${servers.length} Server`;
  list.replaceChildren();

  if (listLoading && activeView === "official") {
    const loading = document.createElement("div");
    loading.className = "list-state";
    const spinner = document.createElement("span");
    spinner.className = "loader";
    const text = document.createElement("span");
    text.textContent = "Public List wird geladen…";
    loading.append(spinner, text);
    list.append(loading);
    return;
  }

  if (activeView === "official" && listError) {
    const error = document.createElement("div");
    error.className = "empty-state error-state";
    const heading = document.createElement("h2");
    heading.textContent = "Serverliste nicht erreichbar";
    const text = document.createElement("p");
    text.textContent = listError;
    const retry = makeButton("Erneut versuchen", "button button-secondary", refreshServers);
    error.append(heading, text, retry);
    list.append(error);
    $("server-total").textContent = "Nicht verfügbar";
    return;
  }

  if (!servers.length) {
    const empty = document.createElement("div");
    empty.className = "empty-state";
    const heading = document.createElement("h2");
    const description = document.createElement("p");
    let action;
    if (query) {
      heading.textContent = "Keine Treffer";
      description.textContent = "Für diese Suche wurden keine Server gefunden.";
      action = makeButton("Suche löschen", "button button-secondary", () => {
        $("search").value = "";
        renderServers();
      });
    } else if (activeView === "saved") {
      heading.textContent = "Keine gespeicherten Server";
      description.textContent = "Speichere Server mit dem Stern, um sie später wiederzufinden.";
      action = makeButton("Public List öffnen", "button button-secondary", () => setView("official"));
    } else if (activeView === "official") {
      heading.textContent = "Noch keine öffentlichen Server";
      description.textContent = "Sobald ein Server registriert ist, erscheint er hier.";
      action = makeButton("Liste aktualisieren", "button button-secondary", refreshServers);
    } else {
      heading.textContent = "Serverliste ist leer";
      description.textContent = "Füge eine Adresse hinzu oder öffne die Public List.";
      action = makeButton("Server hinzufügen", "button button-secondary", () => $("add-dialog").showModal());
    }
    empty.append(heading, description);
    if (action) empty.append(action);
    list.append(empty);
    $("server-total").textContent = "0 Server";
    setSelected("");
    renderDetail();
    return;
  }

  for (const server of servers) list.append(createServerRow(server));
  if (!servers.some((server) => server.id === selectedId)) setSelected(servers[0].id);
  const selected = selectedServer();
  if (selected) $("play-server-name").textContent = selected.name;
  renderDetail();
}

function createServerRow(server) {
  const row = document.createElement("div");
  row.className = "server-row" + (server.id === selectedId ? " selected" : "");
  const select = document.createElement("button");
  select.type = "button";
  select.className = "server-select";
  select.setAttribute("aria-pressed", String(server.id === selectedId));
  select.setAttribute("aria-label", `Details anzeigen: ${server.name}`);
  select.addEventListener("click", () => {
    setSelected(server.id);
    renderServers();
  });

  const main = document.createElement("span");
  main.className = "row-main";
  main.append(createServerIcon(server));
  const copy = document.createElement("span");
  copy.className = "row-copy";
  const name = document.createElement("strong");
  name.textContent = server.name;
  const description = document.createElement("small");
  description.textContent = serverDescription(server);
  copy.append(name, description);
  main.append(copy);
  const mode = document.createElement("span");
  mode.className = "mode-label" + (server.mode === "modded" ? " modded" : "");
  mode.textContent = server.mode === "modded" ? "Modded" : "Standard";
  const serverStatus = statusInfo(server);
  const status = document.createElement("span");
  status.className = "server-status " + serverStatus.cls;
  status.textContent = serverStatus.text;
  select.append(main, mode, status);

  const favorite = document.createElement("button");
  favorite.type = "button";
  favorite.className = "favorite-button" + (savedServers.has(server.id) ? " saved" : "");
  favorite.setAttribute("aria-label", savedServers.has(server.id) ? `Aus Gespeicherten entfernen: ${server.name}` : `Server speichern: ${server.name}`);
  favorite.setAttribute("aria-pressed", String(savedServers.has(server.id)));
  favorite.innerHTML = savedServers.has(server.id)
    ? '<svg viewBox="0 0 20 20" aria-hidden="true"><path d="m10 2.5 2.3 4.7 5.2.8-3.8 3.7.9 5.3-4.6-2.5-4.6 2.5.9-5.3-3.8-3.7 5.2-.8z"/></svg>'
    : '<svg viewBox="0 0 20 20" aria-hidden="true"><path d="m10 2.5 2.3 4.7 5.2.8-3.8 3.7.9 5.3-4.6-2.5-4.6 2.5.9-5.3-3.8-3.7 5.2-.8z"/></svg>';
  favorite.addEventListener("click", () => toggleSaved(server));
  row.append(select, favorite);
  return row;
}

function renderDetail() {
  const box = $("server-detail");
  const server = selectedServer();
  box.replaceChildren();
  if (!server) {
    const empty = document.createElement("div");
    empty.className = "detail-empty";
    const heading = document.createElement("h2");
    heading.textContent = "Server auswählen";
    const paragraph = document.createElement("p");
    paragraph.textContent = "Wähle einen Eintrag, um Adresse und verfügbare Informationen anzusehen.";
    empty.append(heading, paragraph);
    box.append(empty);
    $("play-server-name").textContent = "Kein Server ausgewählt";
    return;
  }

  const top = document.createElement("div");
  top.className = "detail-top";
  top.append(createServerIcon(server, true));
  const favorite = document.createElement("button");
  favorite.type = "button";
  favorite.className = "favorite-button" + (savedServers.has(server.id) ? " saved" : "");
  favorite.setAttribute("aria-label", savedServers.has(server.id) ? "Aus Gespeicherten entfernen" : "Server speichern");
  favorite.setAttribute("aria-pressed", String(savedServers.has(server.id)));
  favorite.innerHTML = '<svg viewBox="0 0 20 20" aria-hidden="true"><path d="m10 2.5 2.3 4.7 5.2.8-3.8 3.7.9 5.3-4.6-2.5-4.6 2.5.9-5.3-3.8-3.7 5.2-.8z"/></svg>';
  favorite.addEventListener("click", () => toggleSaved(server));
  top.append(favorite);

  const title = document.createElement("h2");
  title.className = "detail-name";
  title.textContent = server.name;
  const type = document.createElement("p");
  type.className = "detail-type";
  type.textContent = server.mode === "modded" ? "Modded server" : "Standard server";
  const description = document.createElement("p");
  description.className = "detail-description";
  description.textContent = serverDescription(server);

  const heading = document.createElement("h3");
  heading.className = "detail-section-title";
  heading.textContent = "Serverinformationen";
  const info = document.createElement("dl");
  info.className = "info-list";
  appendInfoRow(info, "Adresse", serverAddress(server), true);
  appendInfoRow(info, "Verzeichnis", server.official ? "Public List" : "Lokal");
  const status = statusInfo(server);
  if (server.status) appendInfoRow(info, "Status", status.text);
  if (server.players !== null && server.players !== undefined && server.players !== "" && Number.isFinite(Number(server.players))) {
    const playerCount = server.max_players != null ? `${server.players} / ${server.max_players}` : server.players;
    appendInfoRow(info, "Spieler", playerCount);
  }
  const ping = server.ping_ms ?? server.ping;
  if (ping !== null && ping !== undefined && ping !== "" && Number.isFinite(Number(ping))) appendInfoRow(info, "Ping", `${ping} ms`);
  if (server.resource_files !== null && server.resource_files !== undefined && server.resource_files !== "" && Number.isFinite(Number(server.resource_files))) {
    appendInfoRow(info, "Ressourcen", server.resource_files);
  }

  const copyAddress = makeButton("Adresse kopieren", "button button-secondary", async () => {
    try {
      await navigator.clipboard.writeText(serverAddress(server));
      showToast("Serveradresse kopiert.");
    } catch {
      showToast("Kopieren ist in diesem Browser nicht verfügbar.", true);
    }
  });
  const actions = document.createElement("div");
  actions.className = "detail-actions";
  actions.append(copyAddress);
  if (!server.official) {
    actions.append(makeButton("Entfernen", "button remove-local", () => removeLocalServer(server)));
  }

  box.append(top, title, type, description, heading, info, actions);
  $("play-server-name").textContent = server.name;
}

function renderServers() {
  renderList();
}

function toggleSaved(server) {
  const wasSaved = savedServers.has(server.id);
  if (wasSaved) savedServers.delete(server.id);
  else savedServers.add(server.id);
  if (!store(STORAGE_SAVED, [...savedServers])) {
    if (wasSaved) savedServers.add(server.id);
    else savedServers.delete(server.id);
  }
  renderServers();
}

function removeLocalServer(server) {
  if (!confirm(`„${server.name}“ aus der lokalen Liste entfernen?`)) return;
  const previous = localServers;
  const previousSaved = new Set(savedServers);
  localServers = localServers.filter((item) => item.id !== server.id);
  savedServers.delete(server.id);
  const persisted = store(STORAGE_SERVERS, localServers) && store(STORAGE_SAVED, [...savedServers]);
  if (!persisted) {
    localServers = previous;
    savedServers = previousSaved;
    return;
  }
  if (selectedId === server.id) setSelected("");
  renderServers();
  showToast("Server aus der lokalen Liste entfernt.");
}

function setView(view) {
  activeView = view;
  document.querySelectorAll("[data-view]").forEach((button) => {
    const active = button.dataset.view === view;
    button.classList.toggle("active", active);
    button.setAttribute("aria-pressed", String(active));
    if (button.classList.contains("nav-link")) {
      if (active) button.setAttribute("aria-current", "page");
      else button.removeAttribute("aria-current");
    }
  });
  renderServers();
}

async function refreshServers() {
  const button = $("refresh");
  button.disabled = true;
  listLoading = true;
  listError = "";
  setApiStatus("", "Verbinde…");
  renderServers();
  try {
    const data = await api("/api/servers");
    if (!Array.isArray(data)) throw new Error("Die Serverliste hat ein unerwartetes Format.");
    officialServers = data.filter((server) =>
      server && (typeof server.id === "number" || typeof server.id === "string") &&
      typeof server.name === "string" && typeof server.host === "string" &&
      Number.isInteger(Number(server.port)) && ["standard", "modded"].includes(server.mode));
    listError = "";
    setApiStatus("ready", "Central verbunden");
  } catch (error) {
    officialServers = [];
    listError = error.message;
    setApiStatus("error", "Central nicht erreichbar");
  } finally {
    listLoading = false;
    button.disabled = false;
    renderServers();
  }
}

async function loadAccount() {
  if (!token() || !window.NGM?.api) return;
  setAccount("", true);
  try {
    const data = await api("/api/account", { token: token() });
    setAccount(data.name);
  } catch (error) {
    if (error.status === 401) {
      sessionStorage.removeItem("ngm-token");
      setAccount("");
      return;
    }
    setAccount("");
    showToast("Kontostatus konnte nicht geladen werden: " + error.message, true);
  }
}

function validServerHost(host) {
  if (!host || /\s/.test(host) || host.includes("/") || host.includes("@")) return false;
  if (host.startsWith("[") || host.endsWith("]")) return false;
  if (host.includes(":")) return /^[0-9a-fA-F:.%]+$/.test(host);
  return /^[A-Za-z0-9](?:[A-Za-z0-9.-]{0,251}[A-Za-z0-9])?$/.test(host) && !host.includes("..");
}

$("account-open").addEventListener("click", openAuth);
$("auth-login-tab").addEventListener("click", () => setAuthMode("login"));
$("auth-register-tab").addEventListener("click", () => setAuthMode("register"));
$("refresh").addEventListener("click", refreshServers);
$("add-open").addEventListener("click", () => $("add-dialog").showModal());
$("search").addEventListener("input", renderServers);
document.querySelectorAll("[data-view]").forEach((button) => {
  button.addEventListener("click", () => setView(button.dataset.view));
});

$("auth-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const name = $("auth-name").value.trim();
  const password = $("auth-password").value;
  const message = $("auth-message");
  const register = authMode === "register";
  if (!/^[A-Za-z0-9_-]{3,24}$/.test(name)) {
    message.textContent = "Kontonamen: 3–24 Buchstaben, Ziffern, _ oder -.";
    return;
  }
  if (password.length < 8) {
    message.textContent = "Das Passwort muss mindestens 8 Zeichen haben.";
    return;
  }
  if (register && password !== $("auth-confirm").value) {
    message.textContent = "Die Passwörter stimmen nicht überein.";
    return;
  }
  const submit = $("auth-submit");
  submit.disabled = true;
  message.textContent = register ? "Konto wird erstellt…" : "Anmeldung läuft…";
  message.classList.add("ok");
  try {
    const result = await api(register ? "/api/register" : "/api/login", {
      method: "POST",
      body: { name, key: await accountKey(name, password) },
    });
    if (!result.token) throw new Error("Der Kontodienst hat kein Sitzungstoken zurückgegeben.");
    sessionStorage.setItem("ngm-token", result.token);
    setAccount(result.account?.name || name);
    $("auth-form").reset();
    $("auth-dialog").close();
    showToast(register ? "Konto erstellt." : "Angemeldet.");
  } catch (error) {
    message.classList.remove("ok");
    message.textContent = error.message;
  } finally {
    submit.disabled = false;
  }
});

$("logout").addEventListener("click", async () => {
  let revoked = true;
  try {
    await api("/api/logout", { method: "POST", token: token() });
  } catch {
    revoked = false;
  }
  sessionStorage.removeItem("ngm-token");
  setAccount("");
  $("auth-dialog").close();
  showToast(revoked ? "Abgemeldet." : "Lokal abgemeldet; Central konnte die Sitzung nicht bestätigen.", !revoked);
});

$("add-form").addEventListener("submit", (event) => {
  event.preventDefault();
  const message = $("add-message");
  const name = $("server-name").value.trim();
  const host = $("server-host").value.trim();
  const port = Number($("server-port").value);
  if (!name || name.length > 64) {
    message.textContent = "Gib einen Servernamen mit höchstens 64 Zeichen ein.";
    return;
  }
  if (!validServerHost(host)) {
    message.textContent = "Gib eine gültige IP-Adresse oder Domain ein (IPv6 ohne eckige Klammern).";
    return;
  }
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    message.textContent = "Der Port muss zwischen 1 und 65535 liegen.";
    return;
  }
  const duplicate = [...officialServers, ...localServers].some((server) =>
    server.host.toLowerCase() === host.toLowerCase() && Number(server.port) === port);
  if (duplicate) {
    message.textContent = "Diese Adresse ist bereits in deiner Serverliste.";
    return;
  }
  const server = {
    id: "local-" + (globalThis.crypto?.randomUUID?.() || Date.now().toString(36) + Math.random().toString(36).slice(2, 8)),
    name,
    host,
    port,
    mode: $("server-mode").value,
  };
  localServers.push(server);
  if (!store(STORAGE_SERVERS, localServers)) {
    localServers.pop();
    return;
  }
  $("add-form").reset();
  $("server-port").value = "27450";
  $("add-dialog").close();
  $("search").value = "";
  setView("all");
  setSelected(server.id);
  renderServers();
  showToast("Server lokal gespeichert.");
});

document.addEventListener("keydown", (event) => {
  if (event.key === "/" && !event.ctrlKey && !event.metaKey && !event.altKey &&
      !["INPUT", "TEXTAREA"].includes(document.activeElement.tagName) &&
      !$("auth-dialog").open && !$("add-dialog").open) {
    event.preventDefault();
    $("search").focus();
  }
});

async function checkDesktopUpdates() {
  const invoke = window.__TAURI__?.core?.invoke;
  const status = $("update-status");
  const button = $("update-check");
  if (!invoke) {
    status.textContent = "Auto-Updates in der Desktop-App";
    return;
  }
  button.disabled = true;
  status.textContent = "Suche nach Updates…";
  try {
    const result = await invoke("check_for_updates");
    status.textContent = result === "up-to-date" ? "Launcher ist aktuell." : "Update wird installiert…";
  } catch (error) {
    status.textContent = "Update-Prüfung fehlgeschlagen.";
    showToast("GitHub-Update konnte nicht geprüft werden: " + error, true);
  } finally {
    button.disabled = false;
  }
}

$("update-check").addEventListener("click", checkDesktopUpdates);
if (token()) loadAccount();
if (!window.NGM?.api) {
  setApiStatus("error", "Central nicht eingerichtet");
  listError = "Die Central-API-Adresse fehlt in config.js.";
} else {
  refreshServers();
}
if (window.__TAURI__?.core?.invoke) checkDesktopUpdates();
renderServers();
