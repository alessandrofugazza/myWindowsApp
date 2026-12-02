const endpoint = "http://127.0.0.1:47872/bridge";
let polling = false;

async function exchange(token, data) {
  const response = await fetch(endpoint, {
    method: "POST",
    headers: { "Content-Type": "application/json", "Authorization": `Bearer ${token}` },
    body: JSON.stringify(data),
    signal: AbortSignal.timeout(5000)
  });
  if (!response.ok) throw new Error(`Bridge HTTP ${response.status}`);
  return response.json();
}

async function mapping() {
  return (await chrome.storage.session.get("windows")).windows || {};
}

async function findWindow(topic) {
  const windows = await mapping();
  const id = windows[topic];
  if (id === undefined) return null;
  try {
    return await chrome.windows.get(id, { populate: true });
  } catch {
    delete windows[topic];
    await chrome.storage.session.set({ windows });
    return null;
  }
}

async function capture(window) {
  if (window.incognito) throw new Error("Incognito windows cannot be imported.");
  const groups = await chrome.tabGroups.query({ windowId: window.id });
  groups.sort((a, b) => window.tabs.findIndex(tab => tab.groupId === a.id)
                       - window.tabs.findIndex(tab => tab.groupId === b.id));
  const index = new Map(groups.map((group, i) => [group.id, i]));
  const tabs = window.tabs.map(tab => {
    const url = tab.pendingUrl || tab.url;
    if (!url) throw new Error("A tab has no readable URL. Wait for it to load and retry.");
    return {
      url, pinned: tab.pinned, active: tab.active,
      group: tab.groupId === -1 ? null : index.get(tab.groupId)
    };
  });
  if (tabs.some(tab => tab.group === undefined))
    throw new Error("Tab groups changed while capturing. Retry.");
  return { tabs, groups: groups.map(group => ({
    title: group.title || "", color: group.color, collapsed: group.collapsed
  })) };
}

function canonical(value) {
  if (Array.isArray(value)) return value.map(canonical);
  if (value && typeof value === "object")
    return Object.fromEntries(Object.keys(value).sort().map(key => [key, canonical(value[key])]));
  return value;
}

async function command(data) {
  const windows = await mapping();
  switch (data.action) {
    case "focused": {
      const window = await chrome.windows.getLastFocused({ windowTypes: ["normal"] });
      if (!window || !window.focused || window.incognito || window.type !== "normal")
        throw new Error("The selected window is not focused in this Chrome profile.");
      return { windowId: window.id };
    }
    case "adopt": {
      const window = await chrome.windows.get(data.windowId, { populate: true });
      if (Object.values(windows).includes(window.id))
        throw new Error("This window already belongs to another topic.");
      const snapshot = await capture(window);
      windows[data.topic] = window.id;
      await chrome.storage.session.set({ windows });
      return { snapshot };
    }
    case "capture": {
      const window = await findWindow(data.topic);
      return window ? { found: true, snapshot: await capture(window) } : { found: false };
    }
    case "close": {
      const window = await findWindow(data.topic);
      if (!window) throw new Error("The topic window was already closed.");
      const current = await capture(window);
      if (JSON.stringify(canonical(current)) !== JSON.stringify(canonical(data.expected)))
        throw new Error("Tabs changed while saving. The window was not closed; retry.");
      await chrome.windows.remove(window.id);
      delete windows[data.topic];
      await chrome.storage.session.set({ windows });
      return {};
    }
    case "open": {
      const existing = await findWindow(data.topic);
      if (existing) {
        await chrome.windows.update(existing.id, { focused: true, state: "maximized" });
        return {};
      }
      const snapshot = data.snapshot;
      const firstUrl = snapshot.tabs.length ? snapshot.tabs[0].url : "chrome://newtab/";
      const window = await chrome.windows.create({ url: firstUrl, focused: true, state: "maximized" });
      if (!window || !window.id) throw new Error("Chrome did not create a window.");
      const populated = await chrome.windows.get(window.id, { populate: true });
      const created = [populated.tabs[0]];
      try {
        for (let i = 1; i < snapshot.tabs.length; ++i)
          created.push(await chrome.tabs.create({ windowId: window.id, url: snapshot.tabs[i].url, active: false }));
        for (let i = 0; i < snapshot.tabs.length; ++i)
          if (snapshot.tabs[i].pinned) await chrome.tabs.update(created[i].id, { pinned: true });
        for (let i = 0; i < snapshot.groups.length; ++i) {
          const ids = created.filter((_, n) => snapshot.tabs[n].group === i).map(tab => tab.id);
          if (!ids.length) throw new Error("A saved group has no tabs.");
          const id = await chrome.tabs.group({ tabIds: ids });
          await chrome.tabGroups.update(id, snapshot.groups[i]);
        }
        const active = snapshot.tabs.findIndex(tab => tab.active);
        if (active >= 0) await chrome.tabs.update(created[active].id, { active: true });
      } catch (error) {
        throw new Error(`Could not restore every tab or group. The partially restored window was left open: ${error.message}`);
      }
      windows[data.topic] = window.id;
      await chrome.storage.session.set({ windows });
      return {};
    }
    default: throw new Error("Unknown Chrome command.");
  }
}

async function poll() {
  if (polling) return;
  polling = true;
  try {
    const { token } = await chrome.storage.local.get("token");
    if (!token) return;
    const request = await exchange(token, { type: "poll" });
    if (!request.id) return;
    let result;
    try {
      result = { ok: true, result: await command(request) };
    } catch (error) {
      result = { ok: false, error: String(error.message || error) };
    }
    await exchange(token, { type: "result", id: request.id, ...result });
  } catch {
    // The app is not running or the connection was interrupted.
  } finally {
    polling = false;
  }
}

chrome.runtime.onInstalled.addListener(() => chrome.alarms.create("poll", { periodInMinutes: 0.5 }));
chrome.runtime.onStartup.addListener(() => chrome.alarms.create("poll", { periodInMinutes: 0.5 }));
chrome.alarms.onAlarm.addListener(alarm => { if (alarm.name === "poll") poll(); });
chrome.runtime.onMessage.addListener(message => { if (message.type === "start") poll(); });
setInterval(poll, 750);
poll();
