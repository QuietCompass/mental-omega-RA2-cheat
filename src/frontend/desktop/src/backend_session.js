import { FEATURE_BY_ID, FEATURES } from './feature_catalog.js';

const RECONNECT_DELAY_MS = 1500;
const DEFAULT_PORT = 35271;
const SELECTION_TECH = 35;

export class BackendSession {
  constructor(callbacks) {
    this.callbacks = callbacks;
    this.desired = new Map(
      FEATURES.map((feature) => [feature.id, feature.defaultValue]),
    );
    this.actual = new Map();
    this.offlineChoices = new Set();
    this.socket = null;
    this.reconnectTimer = null;
    this.connectedOnce = false;
    this.techEpoch = 0;
    this.hasTechActions = false;
    this.techSerial = 0;
    this.techPending = null;
    this.weaponSerial = 0;
    this.weaponPending = null;
  }

  start() {
    this.#connect();
  }

  desiredValue(id) {
    return this.desired.get(id);
  }

  setDesired(id, enabled) {
    if (!FEATURE_BY_ID.has(id)) return;
    const online = this.socket?.readyState === WebSocket.OPEN;
    if (id === SELECTION_TECH && (!online || !this.actual.has(id) ||
        (this.hasTechActions && !this.techEpoch))) {
      this.#publishFeature(id);
      return;
    }
    this.desired.set(id, enabled);
    if (online) {
      this.offlineChoices.delete(id);
      this.#sendCheckbox(id);
      this.#requestState();
    } else {
      this.offlineChoices.add(id);
    }
    this.#publishFeature(id);
  }

  toggle(id) {
    this.setDesired(id, !this.desired.get(id));
  }

  controlHouse(uniqueId) {
    const id = Number(uniqueId);
    if (!Number.isSafeInteger(id) || id < 0) return false;
    return this.#send({
      type: 'control_house',
      label: -1,
      val: id,
    });
  }

  recallEnemyAircraft() {
    return this.#send({
      type: 'recall_enemy_aircraft',
      label: -1,
      val: true,
    });
  }

  inspect(request) {
    return this.#send({ type: 'inspect', ...request });
  }

  async setWeaponMode(epoch, uid, mode) {
    if (!epoch || epoch !== this.techEpoch) return { ok: false, reason: 'stale' };
    if (!Number.isInteger(uid) || uid <= 0 || uid > 0xffffffff ||
        !Number.isInteger(mode) || mode < 0 || mode > 0x7fffffff || this.weaponPending)
      return { ok: false, reason: 'unavailable' };
    const request = { type: 'weapon_mode', serial: ++this.weaponSerial, epoch, uid, mode };
    if (!this.#send(request)) return { ok: false, reason: 'offline' };
    return new Promise(resolve => {
      const timer = setTimeout(() => this.#cancelWeapon('timeout'), 5000);
      this.weaponPending = { request, resolve, timer };
    });
  }

  #cancelWeapon(reason) {
    if (this.weaponPending)
      this.#finishWeapon({ ...this.weaponPending.request, ok: false, reason });
  }

  #finishWeapon(result) {
    const pending = this.weaponPending;
    if (!pending || ['serial', 'epoch', 'uid', 'mode'].some(
      key => result[key] !== pending.request[key])) return;
    clearTimeout(pending.timer);
    this.weaponPending = null;
    pending.resolve(result);
  }

  unlockTech(source, id = '', enabled = true, epoch = this.techEpoch) {
    if (!epoch || epoch !== this.techEpoch || this.techPending) return false;
    const request = { type: 'unlock_tech', serial: ++this.techSerial, epoch,
      source, id, enabled };
    if (!this.#send(request)) return false;
    this.techPending = request;
    this.techTimeout = setTimeout(() => {
      this.#finishTech({ ...request, ok: false, reason: 'timeout' });
      this.#requestState();
    }, 5000);
    return true;
  }

  #finishTech(result) {
    const request = this.techPending;
    if (!request || result.serial !== request.serial || result.epoch !== request.epoch ||
        result.source !== request.source || result.enabled !== request.enabled ||
        (request.source === 'catalog' && result.id !== request.id)) return;
    clearTimeout(this.techTimeout);
    this.techPending = null;
    this.callbacks.onTechResult?.(result);
  }

  async #backendPort() {
    if (!window.__TAURI__?.core) return DEFAULT_PORT;
    try {
      return await window.__TAURI__.core.invoke('get_ws_port');
    } catch (error) {
      console.error('Unable to read client configuration:', error);
      return DEFAULT_PORT;
    }
  }

  async #connect() {
    clearTimeout(this.reconnectTimer);
    this.callbacks.onStatus('connecting');
    const port = await this.#backendPort();
    this.socket = new WebSocket(`ws://127.0.0.1:${port}`);
    this.socket.addEventListener('open', () => {
      this.connectedOnce = true;
      this.callbacks.onStatus('connected');
      this.#requestState();
    });
    this.socket.addEventListener('message', (event) => {
      try {
        this.#acceptState(JSON.parse(event.data));
      } catch (error) {
        console.error('Invalid backend state:', error);
      }
    });
    this.socket.addEventListener('close', () => {
      this.#resetForNewGameSession();
      this.callbacks.onStatus('offline');
      this.reconnectTimer = setTimeout(
        () => this.#connect(),
        RECONNECT_DELAY_MS,
      );
    });
    this.socket.addEventListener('error', () => this.socket.close());
  }

  #send(payload) {
    if (this.socket?.readyState !== WebSocket.OPEN) return false;
    this.socket.send(JSON.stringify(payload));
    return true;
  }

  #requestState() {
    this.#send({ type: 'get_state', label: -1, val: {} });
  }

  #sendCheckbox(id) {
    this.#send({
      type: 'checkbox',
      label: id,
      val: this.desired.get(id),
    });
  }

  #acceptState(message) {
    if (message.type === 'weapon_mode_result') return this.#finishWeapon(message);
    if (message.type === 'unlock_tech_result') return this.#finishTech(message);
    if (message.type === 'inspection') {
      this.callbacks.onInspection(message);
      return;
    }
    if (message.type !== 'get_state' || !message.val) return;
    const { game_overlay, overlay_key, selection_shortcut } = message.val;
    this.callbacks.onGameShortcuts?.({
      overlay: game_overlay === true && ['Insert', 'Home'].includes(overlay_key)
        ? overlay_key : '',
      unlock: selection_shortcut === true ? 'Alt+U' : '',
    });
    const epoch = Number(message.val.tech_epoch) || 0;
    this.hasTechActions = Object.hasOwn(message.val, 'tech_epoch');
    if (this.techEpoch !== epoch) {
      this.#cancelWeapon('stale');
      if (this.techPending) {
        this.#finishTech({ ...this.techPending, ok: false, reason: 'stale' });
      }
      this.techEpoch = epoch;
    }
    this.callbacks.onTechState?.(epoch, epoch ? message.val.catalog_unlocks || [] : []);
    this.callbacks.onInspectionVersion(Number(message.val.inspection_version) || 0);
    this.actual.clear();
    for (const [id, state] of message.val.ckbox_states || []) {
      if (!FEATURE_BY_ID.has(id)) continue;
      this.actual.set(id, state.activate);
    }

    let sent = false;
    for (const { id, defaultValue } of FEATURES) {
      if (this.offlineChoices.delete(id) && this.actual.has(id) &&
          this.actual.get(id) !== this.desired.get(id)) {
        this.#sendCheckbox(id);
        sent = true;
      } else {
        this.desired.set(id, this.actual.get(id) ?? defaultValue);
      }
      this.#publishFeature(id);
    }
    if (sent) this.#requestState();
    this.callbacks.onTarget(message.val.local_shroud_target || '');
    this.callbacks.onHouseControl(
      message.val.house_control || {
        available: false,
        original_house_id: 0,
        current_house_id: 0,
        houses: [],
      },
    );
    this.callbacks.onAircraftRecall(
      message.val.aircraft_recall || {
        available: false,
        request_serial: 0,
        matched: 0,
        queued: 0,
      },
    );
  }

  #publishFeature(id) {
    const pending = this.socket?.readyState === WebSocket.OPEN &&
      this.actual.has(id) &&
      this.actual.get(id) !== this.desired.get(id);
    this.callbacks.onFeature(id, this.desired.get(id), pending);
  }

  #resetForNewGameSession() {
    if (!this.connectedOnce) return;
    this.connectedOnce = false;
    this.techEpoch = 0;
    this.hasTechActions = false;
    this.#cancelWeapon('offline');
    clearTimeout(this.techTimeout);
    this.techPending = null;
    this.callbacks.onTechState?.(0, []);
    this.callbacks.onGameShortcuts?.({ overlay: '', unlock: '' });
    this.actual.clear();
    for (const feature of FEATURES) {
      if (!this.offlineChoices.has(feature.id)) {
        this.desired.set(feature.id, feature.defaultValue);
      }
      this.#publishFeature(feature.id);
    }
    this.callbacks.onTarget('');
    this.callbacks.onHouseControl({
      available: false,
      original_house_id: 0,
      current_house_id: 0,
      houses: [],
    });
    this.callbacks.onAircraftRecall({
      available: false,
      request_serial: 0,
      matched: 0,
      queued: 0,
    });
  }
}
