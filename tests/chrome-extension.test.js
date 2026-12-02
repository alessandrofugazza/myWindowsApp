const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");

function fixture() {
  const windows = new Map();
  const groups = new Map();
  let nextWindow = 1;
  let nextTab = 1;
  let nextGroup = 1;
  let session = {};
  const clone = value => JSON.parse(JSON.stringify(value));
  const event = { addListener() {} };
  const chrome = {
    storage: {
      local: { get: async () => ({}) },
      session: {
        get: async key => ({ [key]: clone(session[key] || {}) }),
        set: async value => { session = { ...session, ...clone(value) }; }
      }
    },
    windows: {
      async create({ url, state }) {
        const window = { id: nextWindow++, incognito: false, state, tabs: [] };
        windows.set(window.id, window);
        window.tabs.push({ id: nextTab++, url, title: url, active: true, pinned: false, groupId: -1 });
        return clone(window);
      },
      async get(id) {
        if (!windows.has(id)) throw new Error("window missing");
        return clone(windows.get(id));
      },
      async getAll() { return Array.from(windows.values(), clone); },
      async getLastFocused() {
        const window = Array.from(windows.values()).find(item => item.focused);
        return window ? clone(window) : undefined;
      },
      async update(id, properties) {
        Object.assign(windows.get(id), properties);
        return clone(windows.get(id));
      },
      async remove(id) { windows.delete(id); }
    },
    tabs: {
      async create({ windowId, url, active }) {
        const tab = { id: nextTab++, url, title: url, active, pinned: false, groupId: -1 };
        windows.get(windowId).tabs.push(tab);
        return clone(tab);
      },
      async update(id, properties) {
        for (const window of windows.values()) {
          const tab = window.tabs.find(item => item.id === id);
          if (tab) {
            if (properties.active) window.tabs.forEach(item => { item.active = false; });
            Object.assign(tab, properties);
            return clone(tab);
          }
        }
        throw new Error("tab missing");
      },
      async group({ tabIds }) {
        const id = nextGroup++;
        for (const window of windows.values()) {
          const matching = window.tabs.filter(tab => tabIds.includes(tab.id));
          if (matching.length) {
            matching.forEach(tab => { tab.groupId = id; });
            groups.set(id, { id, windowId: window.id, title: "", color: "grey", collapsed: false });
          }
        }
        return id;
      }
    },
    tabGroups: {
      async query({ windowId }) {
        const ids = new Set(windows.get(windowId).tabs.map(tab => tab.groupId));
        return Array.from(groups.values()).filter(group => ids.has(group.id)).map(clone);
      },
      async update(id, value) { Object.assign(groups.get(id), value); }
    },
    runtime: { onInstalled: event, onStartup: event, onMessage: event },
    alarms: { onAlarm: event, create() {} }
  };
  const source = fs.readFileSync(path.join(__dirname, "..", "chrome-extension", "background.js"), "utf8");
  const context = vm.createContext({ chrome, setInterval() {}, AbortSignal, console });
  vm.runInContext(source + "\nglobalThis.runCommand = command;", context);
  return { chrome, windows, command: context.runCommand };
}

test("import captures tabs, groups and refuses to close changed windows", async () => {
  const f = fixture();
  const win = await f.chrome.windows.create({ url: "https://example.test/one" });
  const second = await f.chrome.tabs.create({ windowId: win.id, url: "https://example.test/two", active: false });
  const group = await f.chrome.tabs.group({ tabIds: [second.id] });
  await f.chrome.tabGroups.update(group, { title: "Work", color: "blue", collapsed: true });
  const { snapshot } = await f.command({ action: "adopt", topic: "C++", windowId: win.id });
  assert.equal(snapshot.tabs.length, 2);
  assert.equal(snapshot.tabs[1].group, 0);
  assert.equal(snapshot.groups[0].title, "Work");
  const sortedSnapshot = JSON.parse(JSON.stringify(snapshot, (key, value) => {
    if (value && !Array.isArray(value) && typeof value === "object")
      return Object.fromEntries(Object.entries(value).sort(([a], [b]) => a.localeCompare(b)));
    return value;
  }));
  await f.chrome.tabs.create({ windowId: win.id, url: "https://example.test/three", active: false });
  await assert.rejects(f.command({ action: "close", topic: "C++", expected: sortedSnapshot }), /Tabs changed/);
  assert.equal(f.windows.size, 1);
  const { snapshot: latest } = await f.command({ action: "capture", topic: "C++" });
  const sortedLatest = JSON.parse(JSON.stringify(latest, (key, value) =>
    value && !Array.isArray(value) && typeof value === "object"
      ? Object.fromEntries(Object.entries(value).sort(([a], [b]) => a.localeCompare(b)))
      : value));
  await f.command({ action: "close", topic: "C++", expected: sortedLatest });
  assert.equal(f.windows.size, 0);
});

test("restores pinned, active and grouped tabs in order", async () => {
  const f = fixture();
  const snapshot = {
    tabs: [
      { url: "https://example.test/pinned", pinned: true, active: false, group: null },
      { url: "https://example.test/a", pinned: false, active: false, group: 0 },
      { url: "https://example.test/b", pinned: false, active: true, group: 0 }
    ],
    groups: [{ title: "Study", color: "green", collapsed: true }]
  };
  await f.command({ action: "open", topic: "C++", snapshot });
  const [opened] = f.windows.values();
  assert.equal(opened.state, "maximized");
  opened.state = "normal";
  const restored = await f.command({ action: "capture", topic: "C++" });
  assert.equal(JSON.stringify(restored.snapshot), JSON.stringify(snapshot));
  await f.command({ action: "open", topic: "C++", snapshot });
  assert.equal(opened.state, "maximized");
  assert.equal(f.windows.size, 1);
});

test("focused lookup rejects windows outside the extension profile", async () => {
  const f = fixture();
  const win = await f.chrome.windows.create({ url: "https://example.test/" });
  await assert.rejects(f.command({ action: "focused" }), /not focused/);
  Object.assign(f.windows.get(win.id), { focused: true, type: "normal" });
  const found = await f.command({ action: "focused" });
  assert.equal(found.windowId, win.id);
  f.windows.get(win.id).incognito = true;
  await assert.rejects(f.command({ action: "focused" }), /not focused/);
});
