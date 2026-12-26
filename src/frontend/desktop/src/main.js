import {
  FEATURES,
  FEATURE_ID_BY_PROTOCOL_LABEL,
} from './feature_catalog.js';
import { BackendSession } from './backend_session.js';
import { createInspectionPanels } from './inspection_panels.js';
import { InspectionSession } from './inspection_session.js';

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
  text.textContent = '命令可能被 AI 覆盖或被联机端拒绝，也可能导致不同步或掉线。' +
    (houseWasSwitched ? '阵营控制仍处于切换状态，单位代理不会自动恢复侧栏阵营。' : '');
}

function setStatus(state) {
  const dot = document.getElementById('status-dot');
  const title = document.getElementById('status-title');
  const detail = document.getElementById('status-detail');
  dot.className = `status-dot ${state}`;
  if (state === 'connected') {
    title.textContent = '已连接 Mental Omega';
    detail.textContent = '本机游戏会话已连接';
  } else if (state === 'connecting') {
    title.textContent = '正在检测 Mental Omega';
    detail.textContent = '连接后读取已保存的设置，也可提前调整开关';
  } else {
    title.textContent = '尚未检测到游戏';
    detail.textContent = '离线调整的开关会在连接游戏后应用';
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
      status.textContent = '当前没有可下令的敌机';
    } else if (queued === matched) {
      status.textContent =
        `已向 ${queued} 架敌机发送返航 / 就地投送命令`;
    } else {
      status.textContent =
        `已向 ${queued}/${matched} 架敌机发令，部分指令未排入队列`;
    }
    return;
  }

  if (!available) {
    recallRequestPending = false;
    status.textContent = '进入有效对局后可用';
  } else if (!recallRequestPending && serial === 0) {
    status.textContent = '点击按钮或在游戏中按 Alt+A 执行一次';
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

function showWindowMode(button, enabled) {
  button.setAttribute('aria-pressed', String(enabled));
  button.textContent = button.id === 'compact' ?
    (enabled ? '还原' : '小窗') : (enabled ? '取消置顶' : '置顶');
  document.body.classList.toggle(button.id, enabled);
}

function showGameShortcuts({ overlay, unlock } = {}) {
  const keys = [overlay && '游戏内 ' + overlay + ' 显隐（无需打开桌面端）',
    unlock && unlock + ' 追加所选'];
  const summary = document.querySelector('.window-help summary');
  const text = keys.filter(Boolean).join('  ·  ') || '快捷键与小窗使用指南';
  if (summary.textContent === text) return;
  summary.textContent = text;
  const overlayHelp = document.getElementById('overlay-help');
  overlayHelp.hidden = !overlay;
  overlayHelp.textContent = overlay ? '在游戏中按 ' + overlay + ' 打开辅助面板，再按一次收起。与桌面小窗相互独立。' : '';
  const unlockHelp = document.getElementById('unlock-help');
  unlockHelp.hidden = !unlock;
  unlockHelp.textContent = unlock ? '在游戏中按 ' + unlock + ' 追加首个所选单位的建造权限。关闭“解锁所选单位建造权限”可统一撤销。' : '';
  const title = document.querySelector('label[for="feature-35"] .feature-title');
  if (title) title.textContent = '解锁所选单位建造权限' + (unlock ? '  ·  ' + unlock : '');
}

async function setupWindowTools() {
  const core = window.__TAURI__?.core;
  if (!core) return;
  const feedback = document.getElementById('window-feedback');
  const tools = document.querySelector('.window-tools');
  for (const button of tools.querySelectorAll('button')) {
    button.addEventListener('click', async () => {
      const enabled = button.getAttribute('aria-pressed') !== 'true';
      button.disabled = true;
      try {
        await core.invoke('set_' + button.id, { enabled });
        showWindowMode(button, enabled);
        feedback.hidden = true;
      } catch {
        feedback.hidden = false;
        feedback.textContent = '未能调整窗口，请重试。';
      } finally {
        button.disabled = false;
      }
    });
  }
  tools.hidden = false;
  try {
    const [summon, capture] = await core.invoke('get_window_shortcuts');
    document.getElementById('summon-help').hidden = !summon;
    document.getElementById('capture-help').hidden = !capture;
  } catch {
  }
}

function setupInspection(session, submitTech) {
  const nav = document.querySelector('.sections');
  const home = document.getElementById('home');
  const section = document.getElementById('inspection');
  const body = document.getElementById('view-body');
  const empty = document.getElementById('view-empty');
  const refresh = document.getElementById('inspect-refresh');
  const context = document.getElementById('view-context');
  const titles = {
    selection: '单位详细信息', catalog: '动态地图科技库', production: '生产监控',
  };
  const messages = {
    offline: '启动游戏并进入对局后，这里会自动显示数据。',
    unsupported: '当前游戏后端不支持对局面板。请完全重启游戏以加载新版 DLL。',
    loading: '正在读取本局数据…',
    waiting: '正在等待地图载入和玩家阵营就绪…',
    timeout: '游戏暂未响应，恢复后会自动刷新。',
    stale: '游戏暂未响应 · 以下为上次读取的数据',
  };
  function display(state, data) {
    const ready = state === 'ready';
    panels.setReady(ready);
    const stale = state === 'stale';
    const snapshot = state === 'snapshot';
    refresh.disabled = !ready && !stale && !snapshot && state !== 'timeout';
    empty.hidden = ready || snapshot;
    body.hidden = !ready && !stale && !snapshot;
    empty.classList.toggle('stale', stale);
    empty.textContent = messages[state] || '';
    if (state === 'unsupported' && monitor.view === 'catalog') {
      const action = document.createElement('button');
      action.type = 'button';
      action.className = 'ip-button ip-unlock';
      action.disabled = true;
      action.textContent = '解锁建造';
      empty.append(document.createElement('br'), action);
    }
    if (stale) return;
    context.textContent = ready
      ? [data.map, data.owner, '帧 ' + data.frame].filter(Boolean).join('  ·  ')
      : snapshot ? '已固定快照 · 等待确认当前对局' : '本局数据';
    context.title = context.textContent;
  }
  const panels = createInspectionPanels(body,
    (id) => monitor.select(id), (id) => open('catalog', id),
    (id, enabled, epoch) => submitTech('catalog', id, enabled, epoch),
    async (epoch, uid, mode) => {
      const result = await session.setWeaponMode(epoch, uid, mode);
      if (monitor.view === 'selection' && monitor.epoch === epoch) monitor.refresh();
      return result;
    });
  const monitor = new InspectionSession(
    (request) => session.inspect(request), panels, display);
  function open(view, focusId = '', capture = false) {
    document.getElementById('tech-feedback').hidden = true;
    home.hidden = view !== 'home';
    section.hidden = view === 'home';
    document.getElementById('view-title').textContent = titles[view] || '';
    for (const button of nav.querySelectorAll('button')) {
      if (button.dataset.view === view) button.setAttribute('aria-current', 'page');
      else button.removeAttribute('aria-current');
    }
    document.querySelector('main').classList.toggle('inspecting', home.hidden);
    monitor.open(view, focusId, capture);
    window.scrollTo(0, 0);
  }
  nav.addEventListener('click', (event) => {
    const view = event.target.closest('button')?.dataset.view;
    if (view && monitor.view !== view) open(view);
  });
  refresh.addEventListener('click', () => monitor.refresh());
  document.addEventListener('keydown', event => {
    if (!event.ctrlKey || event.altKey || event.metaKey || event.shiftKey ||
        !/^[1-4]$/.test(event.key) || event.target.closest('input,select,textarea')) return;
    event.preventDefault();
    nav.querySelectorAll('button')[Number(event.key) - 1].click();
  });
  if (window.__TAURI__?.event) {
    window.__TAURI__.event.listen('capture-selection', () => {
      if (monitor.version >= 1) open('selection', '', true);
    });
  }
  document.addEventListener('visibilitychange', () => monitor.setHidden(document.hidden));
  monitor.setHidden(document.hidden);
  return monitor;
}

function actionMessage(result) {
  if (result.ok) {
    if (result.enabled) return result.id + ' 已解锁建造权限';
    return result.id + ' 已撤销列表解锁' +
      (result.retained ? '，其他解锁或队列仍保留此项' : '');
  }
  const errors = {
    no_selection: '请先在游戏中选中一个单位。',
    stale: '对局或阵营已变化，请重新选择。',
    not_ready: '侧栏或生产数据尚未就绪。',
    not_found: '该类型不在本局科技库中，请刷新。',
    expired: '操作已过期，未执行。请返回游戏后重试。',
    timeout: '游戏暂未响应，请确认实际权限后再操作。',
    sidebar_full: '侧栏已满或分类无效，未添加此项。',
    unavailable: '无法添加此类型，请检查侧栏及后端日志。',
  };
  return errors[result.reason] || '操作未完成，请检查游戏状态。';
}

window.addEventListener('DOMContentLoaded', async () => {
  await updateVersion();
  const feedback = document.getElementById('tech-feedback');
  let feedbackTimer;
  function notifyTech(text, error = false) {
    clearTimeout(feedbackTimer);
    feedback.hidden = !text;
    feedback.textContent = text;
    feedback.classList.toggle('error', error);
    if (text) feedbackTimer = setTimeout(() => { feedback.hidden = true; }, 4500);
  }
  function submitTech(source, id = '', enabled = true, epoch = session.techEpoch) {
    if (session.techPending) return;
    if (!session.unlockTech(source, id, enabled, epoch)) {
      notifyTech('请连接新版后端并进入有效对局。', true);
      return;
    }
    monitor.panels.setPending(true);
    notifyTech('正在更新建造权限…');
  }
  let lastTechEpoch = 0;
  const session = new BackendSession({
    onStatus(state) {
      setStatus(state);
      if (state !== 'connected') {
        monitor.setVersion(null);
        document.getElementById('feature-35').disabled = true;
      }
    },
    onGameShortcuts: showGameShortcuts,
    onInspectionVersion: (version) => monitor.setVersion(version),
    onInspection: (message) => monitor.accept(message),
    onTechState(epoch, ids) {
      if (!epoch) notifyTech('');
      document.getElementById('feature-35').disabled = session.hasTechActions && !epoch;
      monitor.panels.setTechState(epoch, ids, Boolean(session.techPending));
      if (lastTechEpoch !== epoch && monitor.epoch && monitor.epoch !== epoch) {
        monitor.clear();
        monitor.start();
      }
      lastTechEpoch = epoch;
    },
    onTechResult(result) {
      monitor.panels.setPending(false);
      notifyTech(actionMessage(result), !result.ok);
      if (monitor.view === 'catalog' && monitor.hasCatalog) monitor.request();
    },
    onFeature: updateFeature,
    onTarget: updateTarget,
    onHouseControl: updateHouseControl,
    onAircraftRecall: updateAircraftRecall,
  });
  const monitor = setupInspection(session, submitTech);
  const list = document.getElementById('feature-list');
  for (const feature of FEATURES) {
    list.appendChild(featureElement(feature, session));
  }
  setupWindowTools();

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
      status.textContent = '正在向敌机发送返航 / 就地投送命令…';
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
