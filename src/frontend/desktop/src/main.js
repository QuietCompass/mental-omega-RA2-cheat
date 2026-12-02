import {
  FEATURES,
  FEATURE_ID_BY_PROTOCOL_LABEL,
} from './feature_catalog.js';
import { BackendSession } from './backend_session.js';

const PROXY_UNIT_CONTROL_ID = 42;
let proxyControlEnabled = false;
let latestHouseControl = null;
let recallRequestPending = false;
let lastRecallSerial = 0;

function updateProxyWarning() {
  const warning = document.getElementById('proxy-control-warning');
  const text = document.getElementById('proxy-control-warning-text');
  if (!warning || !text) return;
  warning.hidden = !proxyControlEnabled;
  if (!proxyControlEnabled) return;

  const houseWasSwitched =
    latestHouseControl?.available &&
    Number(latestHouseControl.current_house_id) !==
      Number(latestHouseControl.original_house_id);
    text.textContent = houseWasSwitched
      ? '阵营控制当前仍处于切换状态；单位代理不会自动恢复侧栏阵营。'
      : '已验证移动和其他原生战场命令路径；CurrentPlayer、侧栏、科技和生产不会改变。';
  }

function setStatus(state) {
  const dot = document.getElementById('status-dot');
  const title = document.getElementById('status-title');
  const detail = document.getElementById('status-detail');
  dot.className = `status-dot ${state}`;
  if (state === 'connected') {
    title.textContent = '已检测到游戏，正在同步选项';
    detail.textContent = '客户端会持续显示 DLL 返回的实际状态';
  } else if (state === 'connecting') {
    title.textContent = '正在检测 Mental Omega';
    detail.textContent = '游戏未启动时也可以预先选择本次会话的功能';
  } else {
    title.textContent = '尚未检测到游戏';
    detail.textContent = '已选择的项目会在本次游戏启动后应用';
  }
}

function updateFeature(id, enabled, pending) {
  const checkbox = document.getElementById(`feature-${id}`);
  if (!checkbox) return;
  checkbox.checked = enabled;
  checkbox.closest('.feature-row').classList.toggle('pending', pending);
  if (id === PROXY_UNIT_CONTROL_ID) {
    proxyControlEnabled = enabled;
    updateProxyWarning();
  }
}

function updateTarget(target) {
  const card = document.getElementById('target-card');
  card.hidden = !target;
  document.getElementById('target-id').textContent = target || '—';
}

function houseLabel(house) {
  const tags = [];
  if (house.is_observer) {
    tags.push('观察者');
  } else if (house.is_passive) {
    tags.push('中立');
  } else {
    tags.push(house.is_human ? '玩家' : 'AI');
  }
  if (house.is_defeated) tags.push('已败');
  return `${house.display_name} [${tags.join(' · ')}]`;
}

function updateHouseControl(state) {
  latestHouseControl = state;
  updateProxyWarning();
  const selector = document.getElementById('house-selector');
  const restore = document.getElementById('restore-house');
  const status = document.getElementById('house-control-status');
  const houses = Array.isArray(state.houses) ? state.houses : [];
  const byId = new Map(
    houses.map((house) => [Number(house.unique_id), house]),
  );

  selector.replaceChildren();
  if (!state.available || houses.length === 0) {
    const option = document.createElement('option');
    option.textContent = '等待进入游戏并枚举阵营';
    option.value = '';
    selector.appendChild(option);
    selector.disabled = true;
    restore.disabled = true;
    status.textContent = '当前没有可切换的游戏阵营';
    return;
  }

  for (const house of houses) {
    const option = document.createElement('option');
    option.value = String(house.unique_id);
    option.textContent = houseLabel(house);
    selector.appendChild(option);
  }
  selector.value = String(state.current_house_id);
  selector.disabled = false;
  restore.disabled =
    Number(state.current_house_id) === Number(state.original_house_id);

  const original = byId.get(Number(state.original_house_id));
  const current = byId.get(Number(state.current_house_id));
  status.textContent =
    `原阵营：${original?.display_name || '未知'}　` +
    `当前：${current?.display_name || '未知'}`;
}

function updateAircraftRecall(state) {
  const button = document.getElementById('recall-enemy-aircraft');
  const status = document.getElementById('aircraft-recall-status');
  if (!button || !status) return;

  const available = Boolean(state.available);
  const serial = Number(state.request_serial) || 0;
  button.disabled = !available || recallRequestPending;

  if (serial !== lastRecallSerial) {
    lastRecallSerial = serial;
    recallRequestPending = false;
    button.disabled = !available;
    const matched = Number(state.matched) || 0;
    const queued = Number(state.queued) || 0;
    if (matched === 0) {
      status.textContent = '当前没有可下令的敌军飞机';
    } else if (queued === matched) {
      status.textContent =
        `已向 ${queued} 架敌军飞机发送返航 / 部署命令`;
    } else {
      status.textContent =
        `已发送 ${queued}/${matched} 架；原生命令队列容量不足`;
    }
    return;
  }

  if (!available) {
    recallRequestPending = false;
    status.textContent = '进入有效对局后可用';
  } else if (!recallRequestPending && serial === 0) {
    status.textContent = '等待执行批量返航 / 部署';
  }
}

async function updateVersion() {
  try {
    const version = await window.__TAURI__.core.invoke('get_app_version');
    document.getElementById('app-version').textContent = `v${version}`;
  } catch {
    document.getElementById('app-version').textContent = 'v未知';
  }
}

function featureElement(feature, session) {
  const row = document.createElement('label');
  row.className = 'feature-row';
  row.htmlFor = `feature-${feature.id}`;
  row.innerHTML = `
    <input id="feature-${feature.id}" type="checkbox">
    <span class="switch" aria-hidden="true"></span>
    <span class="feature-copy">
      <span class="feature-title">${feature.name}</span>
      <span class="feature-description">${feature.description}</span>
    </span>
  `;
  const checkbox = row.querySelector('input');
  checkbox.checked = session.desiredValue(feature.id);
  checkbox.addEventListener('change', () => {
    session.setDesired(feature.id, checkbox.checked);
  });
  return row;
}

window.addEventListener('DOMContentLoaded', async () => {
  await updateVersion();
  const session = new BackendSession({
    onStatus: setStatus,
    onFeature: updateFeature,
    onTarget: updateTarget,
    onHouseControl: updateHouseControl,
    onAircraftRecall: updateAircraftRecall,
  });
  const list = document.getElementById('feature-list');
  for (const feature of FEATURES) {
    list.appendChild(featureElement(feature, session));
  }

  document.getElementById('house-selector').addEventListener(
    'change',
    (event) => session.controlHouse(event.target.value),
  );
  document.getElementById('restore-house').addEventListener(
    'click',
    () => session.controlHouse(0),
  );
  document.getElementById('recall-enemy-aircraft').addEventListener(
    'click',
    () => {
      const status = document.getElementById('aircraft-recall-status');
      if (!session.recallEnemyAircraft()) {
        status.textContent = '后端尚未连接';
        return;
      }
      recallRequestPending = true;
      document.getElementById('recall-enemy-aircraft').disabled = true;
      status.textContent = '正在发送原生部署命令…';
    },
  );

  if (window.__TAURI__?.event) {
    await window.__TAURI__.event.listen('hotkey-pressed', (event) => {
      const id = FEATURE_ID_BY_PROTOCOL_LABEL.get(
        event.payload?.labelName,
      );
      if (id !== undefined) {
        session.toggle(id);
      }
    });
  }
  session.start();
});
