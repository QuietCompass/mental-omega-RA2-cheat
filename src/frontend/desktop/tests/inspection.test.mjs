import assert from 'node:assert/strict';
import { test } from 'node:test';
import { InspectionSession } from '../src/inspection_session.js';
import { createInspectionPanels } from '../src/inspection_panels.js';
import { BackendSession } from '../src/backend_session.js';
import { FEATURE_BY_ID, FEATURE_ID_BY_PROTOCOL_LABEL } from '../src/feature_catalog.js';

const displayAliases = new Map([
  [32, 'LocalClearShroud'], [37, 'SpecialShroudMovement'],
  [39, 'ShroudForceAttack'], [47, 'CrateDisplay'],
]);

test('display aliases stay separate from player overview, Proxy, intent lines and warnings', () => {
  assert.equal(FEATURE_BY_ID.size, 16);
  assert.equal(FEATURE_BY_ID.get(38).name, '辅助显示');
  assert.match(FEATURE_BY_ID.get(38).description, /雷达小地图同步去除迷雾、显示隐身单位/);
  assert.match(FEATURE_BY_ID.get(38).description, /隐身交互.*奖励箱.*红血标记.*按住 Ctrl 预览弹道/);
  assert.doesNotMatch(FEATURE_BY_ID.get(38).description, /资金|电力|供电|耗电|缺电|停电|Proxy/);
  assert.equal(FEATURE_BY_ID.get(38).defaultValue, true);
  assert.equal(FEATURE_ID_BY_PROTOCOL_LABEL.get('HiddenUnitDisplay'), 38);
  assert.equal(FEATURE_ID_BY_PROTOCOL_LABEL.get('PlayerOverview'), 50);
  assert.equal(FEATURE_BY_ID.get(50).name, '玩家概览');
  assert.equal(FEATURE_BY_ID.get(50).defaultValue, true);
  assert.match(FEATURE_BY_ID.get(50).description, /AI.*资金.*供电.*耗电.*缺电.*停电.*表头 Proxy.*Alt\+P/);
  assert.equal(FEATURE_ID_BY_PROTOCOL_LABEL.get('ProxyUnitControl'), 42);
  assert.equal(FEATURE_BY_ID.get(42).defaultValue, false);
  for (const [id, name] of displayAliases) {
    assert.equal(FEATURE_BY_ID.has(id), false);
    assert.equal(FEATURE_ID_BY_PROTOCOL_LABEL.get(name), 38);
  }
  assert.equal(FEATURE_ID_BY_PROTOCOL_LABEL.get('EnemyIntentLines'), 43);
  assert.equal(FEATURE_ID_BY_PROTOCOL_LABEL.get('BattleWarning'), 49);
});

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
  let shortcuts, recall;
  const client = new BackendSession({
    onStatus: noop, onInspectionVersion: noop, onFeature: noop,
    onTarget: noop, onHouseControl: noop,
    onAircraftRecall(value) { recall = value; },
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
  const labels = [38, 50, 42];
  for (let mask = 0; mask < 8; mask++) {
    const states = labels.map((id, i) => [id, { activate: Boolean(mask & (1 << i)) }]);
    wire.snapshot({ ...status(false), ckbox_states: states });
    for (const [id, state] of states) assert.equal(client.desiredValue(id), state.activate);
  }
  assert.deepEqual(wire.output.filter(m => m.type === 'checkbox'),
    [{ type: 'checkbox', label: 38, val: true }]);
  for (const id of labels) client.toggle(id);
  assert.deepEqual(wire.output.filter(m => m.type === 'checkbox').slice(1),
    labels.map(label => ({ type: 'checkbox', label, val: false })));
  const aircraft = { available: true, request_serial: 1, matched: 4, queued: 3 };
  wire.snapshot({ ...status(false), aircraft_recall: aircraft });
  assert.deepEqual(recall, aircraft);
  assert.equal(wire.output.some(m => m.type === 'recall_enemy_aircraft'), false);
  assert.equal(client.recallEnemyAircraft(), true);
  assert.deepEqual(wire.output.filter(m => m.type === 'recall_enemy_aircraft'),
    [{ type: 'recall_enemy_aircraft', label: -1, val: true }]);
  const sentBeforeRestore = wire.output.length;
  const restored = [...FEATURE_BY_ID.values()]
    .filter(feature => ![35, 45, 46, 48].includes(feature.id))
    .map(feature => [feature.id, { activate: !feature.defaultValue }]);
  assert.equal(restored.length, 12);
  for (const epoch of [2, 3]) {
    wire.snapshot({ tech_epoch: epoch, ckbox_states: restored });
    for (const [id, state] of restored) assert.equal(client.desiredValue(id), state.activate);
    assert.equal(wire.output.length, sentBeforeRestore);
  }
  wire.snapshot({ inspection_version: 1 });
  assert.deepEqual(shortcuts, { overlay: '', unlock: '' });
  assert.equal(client.hasTechActions, false);
  assert.equal(client.unlockTech('catalog', 'ABRM'), false);
});

test('weapon panel distinguishes AI scope and rejects stale controls and replies', async t => {
  class Element extends EventTarget {
    children = [];
    attrs = new Map();
    get firstChild() { return this.children[0]; }
    append(...values) {
      for (const child of values) {
        if (typeof child === 'string') this.textContent = child;
        else this.children.push(child);
      }
    }
    replaceChildren(...values) { this.children = []; this.append(...values); }
    setAttribute(key, value) { this.attrs.set(key, value); }
    getAttribute(key) { return this.attrs.get(key); }
    click() { this.dispatchEvent(new Event('click')); }
  }
  const nodes = [];
  const document = { createElement() {
    const node = new Element();
    nodes.push(node);
    return node;
  } };
  t.after(() => {
    delete globalThis.document;
    delete globalThis.Option;
  });
  globalThis.document = document;
  globalThis.Option = Element;
  const calls = [];
  const reply = Promise.withResolvers();
  const panels = createInspectionPanels(new Element(), null, null, null, (...args) => {
    calls.push(args);
    return reply.promise;
  });
  panels.setReady(true);
  panels.setTechState(4, [], false);
  const unit = { uid: 18, id: 'YTNK', owner: '玩家', weapon_mode: 0,
    weapon_options: ['自动', '一档', '二档', '三档'] };
  let frame = 0;
  const show = (changes = {}) => panels.selection(
    { total: 1, units: [{ ...unit, ...changes }] }, ++frame, false, 4);
  show();
  const controls = nodes.find(n => n.getAttribute('aria-label') === '武器模式');
  const feedback = nodes.find(n => n.getAttribute('role') === 'status');
  assert.match(feedback.textContent, /己方同型号.*后续对局/);
  const old = controls.children[3];
  const ai = { owner: '电脑一', weapon_temporary: true };
  show(ai);
  assert.match(feedback.textContent, /仅本局.*该 AI 单位.*关闭 Proxy 后仍保留.*自动/);
  assert.doesNotMatch(feedback.textContent, /同型号|后续对局/);
  old.click();
  assert.deepEqual(calls, []);
  const requested = controls.children[3];
  requested.click();
  assert.deepEqual(calls, [[4, 18, 3]]);
  show({ ...ai, owner: '电脑二' });
  reply.resolve({ ok: false, reason: 'stale' });
  await reply.promise;
  assert.match(feedback.textContent, /仅本局/);
  requested.click();
  const previous = controls.children[1];
  show({ ...ai, owner: '电脑二', weapon_temporary: false });
  previous.click();
  assert.match(feedback.textContent, /己方同型号/);
  show({ ...ai, weapon_options: [], weapon: '开启 Proxy 后可选' });
  assert.ok(controls.hidden && feedback.hidden && !controls.children.length);
  assert.deepEqual(calls, [[4, 18, 3]]);
});

test('weapon preferences require a live source unit and never replay stale requests', async t => {
  const original = globalThis.WebSocket;
  t.after(() => {
    globalThis.WebSocket = original;
    delete globalThis.window;
  });
  t.mock.timers.enable({ apis: ['setTimeout'] });
  globalThis.window = {};
  globalThis.WebSocket = class extends EventTarget {
    static OPEN = 1;
    readyState = 1;
    output = [];
    send(text) { this.output.push(JSON.parse(text)); }
    receive(message) {
      this.dispatchEvent(new MessageEvent('message', { data: JSON.stringify(message) }));
    }
  };
  const noop = () => {};
  const client = new BackendSession({
    onStatus: noop, onInspectionVersion: noop, onFeature: noop,
    onTarget: noop, onHouseControl: noop, onAircraftRecall: noop,
  });
  client.start();
  await new Promise(resolve => setImmediate(resolve));
  const wire = client.socket;
  wire.dispatchEvent(new Event('open'));
  const state = epoch => wire.receive({ type: 'get_state', val: { tech_epoch: epoch } });
  state(7);
  for (const args of [[0, 42, 0], [6, 42, 1], [7, 0, 1], [7, 4294967296, 0],
                      [7, 42, -1], [7, 42, 0.5], [7, 42, 2147483648]]) {
    assert.equal((await client.setWeaponMode(...args)).ok, false);
  }
  const pending = client.setWeaponMode(7, 42, 3);
  assert.equal((await client.setWeaponMode(7, 43, 1)).ok, false);
  const request = { type: 'weapon_mode', epoch: 7, uid: 42, mode: 3, serial: 1 };
  assert.deepEqual(wire.output.at(-1), request);
  const result = { ...request, type: 'weapon_mode_result', ok: true, reason: '' };
  for (const key of ['uid', 'serial', 'epoch', 'mode']) {
    wire.receive({ ...result, [key]: result[key] + 1, ok: false });
    assert.ok(client.weaponPending);
  }
  wire.receive(result);
  assert.deepEqual(await pending, result);
  const stale = client.setWeaponMode(7, 42, 0);
  state(8);
  assert.equal((await stale).reason, 'stale');
  const timeout = client.setWeaponMode(8, 42, 1);
  wire.receive(result);
  t.mock.timers.tick(5100);
  assert.equal((await timeout).reason, 'timeout');
  const offline = client.setWeaponMode(8, 42, 0);
  wire.dispatchEvent(new Event('close'));
  assert.equal((await offline).reason, 'offline');
  clearTimeout(client.reconnectTimer);
  assert.deepEqual(wire.output.filter(m => m.type === 'weapon_mode').map(m => m.mode), [3, 0, 1, 0]);
});

test('weapon preferences including explicit automatic mode over Win32 loopback', {
  skip: !process.argv.includes('--preview'), timeout: 10000,
}, async t => {
  globalThis.window = { __TAURI__: { core: { invoke: async () => 36279 } } };
  const noop = () => {};
  const ready = Promise.withResolvers();
  let next;
  const client = new BackendSession({
    onStatus(state) {
      if (state === 'offline') queueMicrotask(() => clearTimeout(client.reconnectTimer));
    },
    onTarget: noop, onFeature: noop, onHouseControl: noop, onAircraftRecall: noop,
    onInspectionVersion: noop, onTechState(epoch) { if (epoch) ready.resolve(epoch); },
    onInspection(message) { next.resolve(message); },
  });
  t.after(() => {
    client.socket?.close();
    delete globalThis.window;
  });
  client.start();
  const epoch = await ready.promise;
  let serial = 0;
  const inspect = async () => {
    next = Promise.withResolvers();
    assert.equal(client.inspect({ serial: ++serial, view: 'selection' }), true);
    const reply = await next.promise;
    assert.equal(reply.epoch, epoch);
    assert.equal(reply.serial, serial);
    return reply.val.units;
  };
  const [unit, other] = await inspect();
  assert.ok(unit.weapon && other.weapon);
  assert.equal(unit.weapon_temporary, false);
  assert.deepEqual(unit.weapon_options, ['自动', '一档', '二档', '三档']);
  assert.deepEqual(other.weapon_options, []);
  assert.equal((await client.setWeaponMode(epoch, other.uid, 1)).reason, 'unavailable');
  assert.equal((await client.setWeaponMode(epoch, unit.uid, 4)).reason, 'unavailable');
  for (const mode of [3, 1, 2, 0]) {
    const result = await client.setWeaponMode(epoch, unit.uid, mode);
    assert.equal(result.ok, true);
    const [current, untouched] = await inspect();
    assert.equal(current.uid, unit.uid);
    assert.equal(current.weapon_mode, mode);
    assert.equal(untouched.weapon_mode, 0);
  }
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
  send({ type: 'weapon_mode', epoch: epoch + 1, serial: 1, uid: 1000145, mode: 3 });
  const defaults = new Map((await next('get_state')).val.ckbox_states);
  const stale = await next('weapon_mode_result');
  assert.equal(stale.ok, false);
  assert.equal(stale.reason, 'stale');
  assert.equal(defaults.has(40), false);
  assert.equal(defaults.get(38).activate, true);
  for (const label of displayAliases.keys()) assert.equal(defaults.has(label), false);
  for (const label of [38, ...displayAliases.keys()]) {
    for (const activate of [false, true]) {
      send({ type: 'checkbox', label, val: activate });
      const switches = new Map((await next('get_state')).val.ckbox_states);
      const expected = new Map(defaults);
      expected.set(38, { ...defaults.get(38), activate });
      assert.deepEqual(switches, expected);
    }
  }
  for (const label of [42, 43, 44, 45, 46, 48, 49, 50]) {
    const initial = FEATURE_BY_ID.get(label).defaultValue;
    assert.equal(defaults.get(label).activate, initial);
    for (const enabled of [!initial, initial]) {
      send({ type: 'checkbox', label, val: enabled });
      const switches = new Map((await next('get_state')).val.ckbox_states);
      const expected = new Map(defaults);
      expected.set(label, { ...defaults.get(label), activate: enabled });
      assert.deepEqual(switches, expected);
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
