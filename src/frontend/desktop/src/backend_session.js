import { FEATURE_BY_ID, FEATURES } from './feature_catalog.js';

const RECONNECT_DELAY_MS = 1500;
const DEFAULT_PORT = 35271;

export class BackendSession {
  constructor(callbacks) {
    this.callbacks = callbacks;
    this.desired = new Map(
      FEATURES.map((feature) => [feature.id, feature.defaultValue]),
    );
    this.actual = new Map();
    this.localIntent = new Set();
    this.socket = null;
    this.reconnectTimer = null;
    this.connectedOnce = false;
  }

  start() {
    this.#connect();
  }

  desiredValue(id) {
    return this.desired.get(id);
  }

  setDesired(id, enabled) {
    if (!FEATURE_BY_ID.has(id)) return;
    this.desired.set(id, enabled);
    this.localIntent.add(id);
    this.#sendCheckbox(id);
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
      this.#send({ type: 'get_state', label: -1, val: {} });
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

  #sendCheckbox(id) {
    this.#send({
      type: 'checkbox',
      label: id,
      val: this.desired.get(id),
    });
  }

  #acceptState(message) {
    if (message.type !== 'get_state' || !message.val) return;
    for (const [id, state] of message.val.ckbox_states || []) {
      if (!FEATURE_BY_ID.has(id)) continue;
      this.actual.set(id, state.activate);
      if (!this.localIntent.has(id)) {
        this.desired.set(id, state.activate);
      }
    }

    for (const feature of FEATURES) {
      if (this.localIntent.has(feature.id) &&
          this.actual.get(feature.id) !== this.desired.get(feature.id)) {
        this.#sendCheckbox(feature.id);
      }
      this.#publishFeature(feature.id);
    }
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
    this.actual.clear();
    this.localIntent.clear();
    for (const feature of FEATURES) {
      this.desired.set(feature.id, feature.defaultValue);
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
