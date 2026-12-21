import assert from 'node:assert/strict';
import { test } from 'node:test';
import { InspectionSession } from '../src/inspection_session.js';
import { BackendSession } from '../src/backend_session.js';

function createMonitor() {
  const sent = [];
  const received = [];
  let display;
  const monitor = new InspectionSession(
    request => { sent.push(request); return true; },
    {
      reset() { received.length = 0; },
      catalog(snapshot, id) {
        received.push(snapshot);
        monitor.select(id || 'ABRM');
      },
      status: value => received.push(value),
      selection: value => received.push(value),
      production: value => received.push(value),
    },
    state => { display = state; });
  const respond = (request, val, epoch = 1) =>
    monitor.accept({ ...request, type: 'inspection', val, epoch });
  return { monitor, sent, received, respond, display: () => display };
}

test('tabs, socket lifecycle, late responses and older backends', t => {
  const { monitor, sent, respond, received, display } = createMonitor();
  t.after(() => monitor.clear());
  monitor.open('selection');
  assert.equal(display(), 'offline');
  monitor.setVersion(0);
  assert.equal(display(), 'unsupported');
  assert.equal(sent.length, 0);
  monitor.setVersion(1);
  assert.equal(sent[0].view, 'selection');
  monitor.open('production');
  respond(sent[0], { total: 1 });
  assert.equal(received.length, 0);
  respond(sent[1], { money: 1200 });
  assert.equal(received[0].money, 1200);
  monitor.setHidden(true);
  monitor.request();
  assert.equal(sent.length, 2);
  monitor.setHidden(false);
  assert.equal(sent.length, 3);
  monitor.setVersion(null);
  respond(sent[2], { money: 400 });
  assert.equal(received.length, 0);
  monitor.setVersion(1);
  respond(sent.at(-1), null, 0);
  assert.equal(display(), 'waiting');
  monitor.open('home');
  monitor.request();
  assert.equal(sent.length, 4);
});

test('catalog reads only the current status until a refresh or epoch change', t => {
  const { monitor, sent, respond, received } = createMonitor();
  t.after(() => monitor.clear());
  monitor.setVersion(1);
  monitor.open('catalog', 'ABRMSTORYB');
  respond(sent[0], { entries: [] });
  assert.equal(sent[1].id, 'ABRMSTORYB');
  monitor.select('ABRM');
  respond(sent[1], { id: 'ABRMSTORYB' });
  assert.equal(received.length, 1);
  assert.equal(sent[2].id, 'ABRM');
  respond(sent[2], { id: 'ABRM' }, 2);
  assert.equal(received.length, 0);
  assert.equal(sent[3].view, 'catalog');
  respond(sent[3], { entries: [] }, 2);
  respond(sent[4], { id: 'ABRM' }, 2);
  assert.equal(received.at(-1).id, 'ABRM');
  monitor.refresh();
  assert.equal(sent[5].refresh, true);
  assert.equal(sent[5].view, 'catalog');
});

test('background capture is a single read, retained only for the same epoch', t => {
  const { monitor, sent, respond, display } = createMonitor();
  t.after(() => monitor.clear());
  let frozen = null;
  monitor.panels.reset = keep => { if (!keep) frozen = null; };
  monitor.panels.selection = (value, frame, capture) => {
    if (capture) frozen = { value, frame };
  };
  monitor.panels.resumeSelection = () => Boolean(frozen);
  monitor.setVersion(1);
  monitor.setHidden(true);
  monitor.open('production');
  assert.equal(sent.length, 0);
  monitor.open('selection', '', true);
  assert.equal(sent.length, 1);
  respond({ ...sent[0], frame: 117 }, 'first');
  assert.deepEqual(frozen, { value: 'first', frame: 117 });
  monitor.request();
  assert.equal(sent.length, 1);
  monitor.setHidden(false);
  respond(sent.at(-1), 'second');
  monitor.open('catalog');
  monitor.open('selection');
  assert.equal(display(), 'snapshot');
  assert.equal(frozen.value, 'first');
  respond(sent.at(-1), 'third', 2);
  assert.equal(frozen, null);
  assert.equal(display(), 'ready');
  monitor.open('selection', '', true);
  respond(sent.at(-1), 'fourth', 2);
  monitor.setVersion(null);
  assert.equal(frozen, null);
});

test('a paused game leaves the last valid display in place until a retry', t => {
  t.mock.timers.enable({ apis: ['setTimeout'] });
  const { monitor, sent, respond, display } = createMonitor();
  t.after(() => monitor.clear());
  monitor.setVersion(1);
  monitor.open('production');
  respond(sent[0], { money: 1200 });
  t.mock.timers.tick(600);
  t.mock.timers.tick(4500);
  assert.equal(display(), 'stale');
  t.mock.timers.tick(2000);
  respond(sent[1], { money: 1800 });
  assert.equal(display(), 'stale');
  respond(sent[2], { money: 2000 });
  assert.equal(display(), 'ready');
});

test('desktop follows game hotkeys and never reverses an in-game toggle', async t => {
  const original = globalThis.WebSocket;
  t.after(() => {
    globalThis.WebSocket = original;
    delete globalThis.window;
  });
  globalThis.window = {};
  globalThis.WebSocket = class extends EventTarget {
    static OPEN = 1;
    readyState = 1;
    output = [];
    send(text) { this.output.push(JSON.parse(text)); }
    snapshot(val) {
      const data = JSON.stringify({ type: 'get_state', val });
      this.dispatchEvent(new MessageEvent('message', { data }));
    }
  };
  const noop = () => {};
  let shortcuts;
  const client = new BackendSession({
    onStatus: noop, onInspectionVersion: noop, onFeature: noop,
    onTarget: noop, onHouseControl: noop, onAircraftRecall: noop,
    onGameShortcuts(value) { shortcuts = value; },
  });
  client.setDesired(38, true);
  client.start();
  await new Promise(resolve => setImmediate(resolve));
  const wire = client.socket;
  wire.dispatchEvent(new Event('open'));
  const status = activate => ({
    ckbox_states: [[38, { activate }]], tech_epoch: 1,
    game_overlay: true, overlay_key: 'Insert', selection_shortcut: true,
  });
  wire.snapshot(status(false));
  assert.deepEqual(shortcuts, { overlay: 'Insert', unlock: 'Alt+U' });
  wire.snapshot(status(true));
  wire.snapshot(status(false));
  assert.equal(client.desiredValue(38), false);
  assert.deepEqual(wire.output.filter(m => m.type === 'checkbox'),
    [{ type: 'checkbox', label: 38, val: true }]);
  wire.snapshot({ inspection_version: 1 });
  assert.deepEqual(shortcuts, { overlay: '', unlock: '' });
  assert.equal(client.hasTechActions, false);
  assert.equal(client.unlockTech('catalog', 'ABRM'), false);
});

test('Win32 loopback service with mock game data', {
  skip: !process.argv.includes('--preview'),
  timeout: 10000,
}, async t => {
  globalThis.window = { __TAURI__: { core: { invoke: async () => 36279 } } };
  await new Promise((resolve, reject) => {
    const noop = () => {};
    const client = new BackendSession({
      onStatus(state) {
        if (state === 'offline') queueMicrotask(() => clearTimeout(client.reconnectTimer));
      },
      onTarget: noop, onFeature: noop, onHouseControl: noop,
      onAircraftRecall: noop,
      onInspectionVersion(version) {
        if (version !== 1) return reject(new Error('Unexpected backend'));
        client.inspect({ serial: 1, view: 'selection' });
      },
      onInspection(message) {
        try {
          const data = message.val;
          if (message.serial === 1) {
            assert.equal(data.units[0].id, 'ABRM');
            client.inspect({ serial: 2, view: 'catalog' });
          } else if (message.serial === 2) {
            assert.equal(data.entries.length, 1202);
            assert.deepEqual(message.present, { ABRM: 3, ABRMSTORYB: 1 });
            assert.equal(data.entries[0].rules_cost, 1500);
            client.inspect({ serial: 3, view: 'status', id: 'ABRM' });
          } else if (message.serial === 3) {
            assert.equal(data.can_build, -1);
            client.inspect({ serial: 4, view: 'production' });
          } else {
            assert.equal(message.serial, 4);
            assert.equal(data.factories[0].progress, 27);
            assert.equal(data.factories[1].done, true);
            resolve();
          }
        } catch (err) { reject(err); }
      },
    });
    t.after(() => {
      client.socket?.close();
      delete globalThis.window;
    });
    client.start();
  });
});

test('tech actions are explicit, scoped and never retried', t => {
  t.mock.timers.enable({ apis: ['setTimeout'] });
  const results = [], sent = [];
  const client = new BackendSession({ onTechResult: result => results.push(result) });
  client.socket = { readyState: WebSocket.OPEN, send: text => sent.push(JSON.parse(text)) };
  assert.equal(client.unlockTech('selection'), false);
  client.techEpoch = 8;
  assert.equal(client.unlockTech('catalog', 'ABRM', true, 7), false);
  assert.equal(client.unlockTech('selection'), true);
  assert.equal(client.unlockTech('selection'), false);
  t.mock.timers.tick(5100);
  assert.equal(results[0].reason, 'timeout');
  assert.deepEqual(sent.map(item => item.type), ['unlock_tech', 'get_state']);
  assert.equal(client.unlockTech('catalog', 'ABRM', false, 8), true);
  assert.equal(sent.at(-1).enabled, false);
  clearTimeout(client.techTimeout);
});

test('catalog grant/revoke and repeated selection over Win32 loopback', {
  skip: !process.argv.includes('--preview'), timeout: 10000,
}, async t => {
  const socket = new WebSocket('ws://127.0.0.1:36279');
  t.after(() => socket.close());
  const inbox = [];
  let wake;
  socket.onmessage = event => {
    inbox.push(JSON.parse(event.data));
    wake?.();
  };
  const next = async type => {
    while (!inbox.length) await new Promise(resolve => { wake = resolve; });
    const message = inbox.shift();
    assert.equal(message.type, type);
    return message;
  };
  const send = data => socket.send(JSON.stringify(data));
  await new Promise((resolve, reject) => { socket.onopen = resolve; socket.onerror = reject; });
  send({ type: 'inspect', view: 'catalog', serial: 1 });
  const { epoch } = await next('inspection');
  send({ type: 'get_state' });
  const defaults = new Map((await next('get_state')).val.ckbox_states);
  assert.equal(defaults.has(40), false);
  assert.equal(defaults.get(38).activate, true);
  for (const label of [43, 44, 45, 46, 47]) {
    const initial = label === 43 || label === 44 || label === 47;
    assert.equal(defaults.get(label).activate, initial);
    for (const enabled of [!initial, initial]) {
      send({ type: 'checkbox', label, val: enabled });
      const switches = new Map((await next('get_state')).val.ckbox_states);
      assert.equal(switches.get(label).activate, enabled);
      assert.equal(switches.get(38).activate, true);
    }
  }
  let serial = 1;
  const act = async (id, enabled = true, token = epoch) => {
    send({ type: 'unlock_tech', serial: ++serial, epoch: token,
      id, enabled, source: id ? 'catalog' : 'selection' });
    const result = await next('unlock_tech_result');
    assert.equal(result.serial, serial);
    return result;
  };
  assert.equal((await act('ABRM', true, epoch + 1)).reason, 'stale');
  assert.equal((await act('NO_SUCH_ID')).reason, 'not_found');
  for (const id of ['ABRMSTORYB', 'ABRMSTORYB', 'ABRM']) {
    assert.equal((await act(id)).ok, true);
    const state = (await next('get_state')).val;
    assert.equal(state.catalog_unlocks.filter(value => value === id).length, 1);
  }
  send({ type: 'inspect', view: 'status', serial: ++serial, id: 'ABRM' });
  const status = (await next('inspection')).val;
  assert.equal(status.catalog_unlock, true);
  assert.equal(Object.hasOwn(status, 'locked'), false);
  assert.equal((await act('ABRMSTORYB', false)).retained, false);
  assert.deepEqual((await next('get_state')).val.catalog_unlocks, ['ABRM']);
  assert.equal((await act('ABRM', false)).retained, true);
  assert.deepEqual((await next('get_state')).val.catalog_unlocks, []);
  for (let i = 0; i < 2; i++) {
    assert.equal((await act('')).id, 'ABRM');
    const state = (await next('get_state')).val;
    assert.equal(new Map(state.ckbox_states).get(35).activate, true);
    assert.deepEqual(state.catalog_unlocks, []);
  }
});
