"use strict";

const $ = (id) => document.getElementById(id);
let token = sessionStorage.getItem("ngm-token");
let register = false;
let accountName = "";
let accountData = null;

function say(element, text, state = "error") {
  element.textContent = text;
  element.className = "form-message" + (state === "success" ? " ok" : "");
}

function view(name) {
  for (const id of ["signin", "mine", "offline"]) $(id).hidden = id !== name;
}

function setServiceState(state, label) {
  $("account-dot").className = "state-dot" + (state ? " " + state : "");
  $("account-service-label").textContent = label;
}

function setMode(createAccount) {
  register = createAccount;
  $("mode-login").classList.toggle("active", !register);
  $("mode-register").classList.toggle("active", register);
  $("mode-login").setAttribute("aria-pressed", String(!register));
  $("mode-register").setAttribute("aria-pressed", String(register));
  $("signin-title").textContent = register ? "Create account" : "Sign in";
  $("signin-btn").textContent = register ? "Create account" : "Sign in";
  $("pw2-box").hidden = !register;
  $("pw").autocomplete = register ? "new-password" : "current-password";
  $("signin-msg").textContent = "";
}

function renderServers(servers, maxServers) {
  const box = $("my-servers");
  $("server-limit").textContent = `${servers.length} / ${maxServers}`;
  box.replaceChildren();
  if (!servers.length) {
    const empty = document.createElement("p");
    empty.className = "empty-copy";
    empty.textContent = "No public servers registered yet.";
    box.append(empty);
    return;
  }

  const table = document.createElement("table");
  const head = document.createElement("thead");
  const headerRow = document.createElement("tr");
  for (const title of ["Server", "Address", "Type", ""]) {
    const cell = document.createElement("th");
    cell.scope = "col";
    cell.textContent = title;
    headerRow.append(cell);
  }
  head.append(headerRow);
  const body = document.createElement("tbody");
  for (const server of servers) {
    const row = document.createElement("tr");
    const name = document.createElement("th");
    name.scope = "row";
    name.textContent = server.name;
    const address = document.createElement("td");
    address.className = "address-cell";
    const host = server.host.includes(":") ? `[${server.host}]` : server.host;
    address.textContent = `${host}:${server.port}`;
    const mode = document.createElement("td");
    mode.textContent = server.mode === "modded" ? "Modded" : "Standard";
    const actions = document.createElement("td");
    const remove = document.createElement("button");
    remove.type = "button";
    remove.className = "table-action";
    remove.textContent = "Remove";
    remove.setAttribute("aria-label", `Remove ${server.name}`);
    remove.addEventListener("click", () => removeServer(server, remove));
    actions.append(remove);
    row.append(name, address, mode, actions);
    body.append(row);
  }
  table.append(head, body);
  const scroll = document.createElement("div");
  scroll.className = "table-scroll";
  scroll.append(table);
  box.append(scroll);
}

async function loadAccount() {
  try {
    accountData = await api("/api/account", { token });
  } catch (error) {
    if (error.status === 401) {
      sessionStorage.removeItem("ngm-token");
      token = null;
      accountData = null;
      view("signin");
      say($("signin-msg"), "Your session expired. Sign in again.");
      return;
    }
    throw error;
  }
  accountName = accountData.name;
  view("mine");
  $("hello").textContent = accountData.name;
  $("since").textContent = accountData.created
    ? `Account ${accountData.id} · Since ${new Date(accountData.created * 1000).toLocaleDateString("en-GB", { day: "numeric", month: "long", year: "numeric" })}`
    : `Account ${accountData.id}`;
  renderServers(accountData.servers, accountData.max_servers);
  $("add-submit").disabled = accountData.servers.length >= accountData.max_servers;
}

async function removeServer(server, button) {
  if (!confirm(`Remove ${server.name} from the public list?`)) return;
  button.disabled = true;
  try {
    await api("/api/servers/" + encodeURIComponent(server.id), { method: "DELETE", token });
    await loadAccount();
  } catch (error) {
    say($("add-msg"), error.message);
    button.disabled = false;
  }
}

async function signOut() {
  const buttons = [$("logout"), $("logout-secondary")];
  buttons.forEach((button) => { button.disabled = true; });
  let revoked = true;
  let revokeError = "";
  try {
    await api("/api/logout", { method: "POST", token });
  } catch (error) {
    revoked = false;
    revokeError = error.message;
  }
  sessionStorage.removeItem("ngm-token");
  token = null;
  accountData = null;
  accountName = "";
  setMode(false);
  view("signin");
  if (!revoked) say($("signin-msg"), `Signed out locally; the server could not confirm it: ${revokeError}`);
  buttons.forEach((button) => { button.disabled = false; });
}

$("mode-login").addEventListener("click", () => setMode(false));
$("mode-register").addEventListener("click", () => setMode(true));
$("logout").addEventListener("click", signOut);
$("logout-secondary").addEventListener("click", signOut);

$("signin-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const name = $("name").value.trim();
  const password = $("pw").value;
  if (!/^[A-Za-z0-9_-]{3,24}$/.test(name)) {
    say($("signin-msg"), "Account names must be 3–24 letters, numbers, _ or -.");
    return;
  }
  if (password.length < 8) {
    say($("signin-msg"), "Password must contain at least 8 characters.");
    return;
  }
  if (register && password !== $("pw2").value) {
    say($("signin-msg"), "The passwords do not match.");
    return;
  }
  const submit = $("signin-btn");
  submit.disabled = true;
  submit.textContent = register ? "Creating account…" : "Signing in…";
  say($("signin-msg"), register ? "Creating account…" : "Checking credentials…", "success");
  try {
    const result = await api(register ? "/api/register" : "/api/login", {
      method: "POST",
      body: { name, key: await accountKey(name, password) },
    });
    if (!result.token) throw new Error("The account service did not return a session.");
    token = result.token;
    sessionStorage.setItem("ngm-token", token);
    await loadAccount();
    $("signin-form").reset();
  } catch (error) {
    say($("signin-msg"), error.message);
  } finally {
    submit.disabled = false;
    submit.textContent = register ? "Create account" : "Sign in";
  }
});

$("add-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const port = Number($("s-port").value);
  const body = { name: $("s-name").value.trim(), host: $("s-host").value.trim(), port, mode: $("s-mode").value };
  if (!body.name || !body.host) {
    say($("add-msg"), "Enter a server name and address.");
    return;
  }
  if (body.name.length > 64 || !Number.isInteger(port) || port < 1 || port > 65535) {
    say($("add-msg"), "Check the server name and port (1–65535).");
    return;
  }
  if (accountData && accountData.servers.length >= accountData.max_servers) {
    say($("add-msg"), `Your account has reached its limit of ${accountData.max_servers} servers.`);
    return;
  }
  const submit = $("add-submit");
  submit.disabled = true;
  say($("add-msg"), "Adding server…", "success");
  try {
    await api("/api/servers", { method: "POST", body, token });
    $("add-form").reset();
    $("s-port").value = "27450";
    await loadAccount();
    say($("add-msg"), "Server added to the public list.", "success");
  } catch (error) {
    say($("add-msg"), error.message);
  } finally {
    submit.disabled = accountData?.servers.length >= accountData?.max_servers;
  }
});

$("pw-form").addEventListener("submit", async (event) => {
  event.preventDefault();
  const password = $("new").value;
  if (password.length < 8) {
    say($("pw-msg"), "Password must contain at least 8 characters.");
    return;
  }
  const submit = $("pw-submit");
  submit.disabled = true;
  submit.textContent = "Updating…";
  say($("pw-msg"), "Updating password…", "success");
  try {
    const result = await api("/api/password", {
      method: "POST",
      token,
      body: {
        old_key: await accountKey(accountName, $("old").value),
        new_key: await accountKey(accountName, password),
      },
    });
    if (!result.token) throw new Error("The account service did not return a refreshed session.");
    token = result.token;
    sessionStorage.setItem("ngm-token", token);
    $("pw-form").reset();
    say($("pw-msg"), "Password updated. Use the new password on your other devices.", "success");
  } catch (error) {
    say($("pw-msg"), error.message);
  } finally {
    submit.disabled = false;
    submit.textContent = "Update password";
  }
});

if (!window.NGM?.api) {
  setServiceState("error", "Not configured");
  view("offline");
} else if (token) {
  setServiceState("", "Checking account…");
  loadAccount().then(() => setServiceState("ready", "Connected")).catch((error) => {
    setServiceState("error", "Unavailable");
    view("signin");
    say($("signin-msg"), error.message);
  });
} else {
  setServiceState("", "Connected");
  view("signin");
}
