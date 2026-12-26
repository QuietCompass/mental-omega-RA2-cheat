const KINDS = { infantry: '步兵', vehicle: '载具', aircraft: '飞机', building: '建筑' };
const MISSIONS = [
  '待机', '攻击', '移动', '排队移动', '撤退', '警戒', '坚守', '进入',
  '占领', '被吞噬', '采集', '区域警戒', '返回', '停止', '伏击', '搜寻',
  '卸载', '破坏', '建造', '出售', '维修', '救援', '导弹任务', '无害',
  '开启', '巡逻', '空降接近', '空降飞越', '等待', '攻击移动', '侦察接近', '侦察飞越',
];
const number = new Intl.NumberFormat('zh-CN', { maximumFractionDigits: 3 });
const format = (value) => Number.isFinite(value) ? number.format(value) : '—';
const kindName = (key) => KINDS[key] || '其他';
const splitIds = (text) => (text || '').split(',').map((id) => id.trim()).filter(Boolean);

function el(tag, css, ...content) {
  const node = document.createElement(tag);
  if (css) node.className = css;
  node.append(...content);
  return node;
}

function button(text, click) {
  const node = el('button', 'ip-button', text);
  node.type = 'button';
  node.addEventListener('click', click);
  return node;
}

function select(label, items) {
  const node = el('select', 'ip-input');
  node.setAttribute('aria-label', label);
  for (const [value, text] of items) node.add(new Option(text, value));
  return node;
}

function empty(title, note) {
  return el('div', 'ip-card ip-empty', el('strong', '', title), el('span', '', note));
}

function badge(text, tone = '') {
  return el('span', 'ip-badge ' + tone, text);
}

function stats(...items) {
  const strip = el('div', 'ip-stats');
  for (const [label, value, tone = ''] of items) {
    strip.append(el('div', '', el('span', 'ip-muted', label), el('strong', tone, value)));
  }
  return strip;
}

function facts(...items) {
  const grid = el('dl', 'ip-facts');
  for (const [label, value, wide] of items) {
    grid.append(el('div', wide ? 'ip-wide' : '',
      el('dt', '', label), el('dd', '', value || '—')));
  }
  return grid;
}

function meter(label, current, max, color) {
  const bar = el('progress', color);
  bar.max = max;
  bar.value = Math.max(0, Math.min(current, max));
  bar.setAttribute('aria-label', label);
  return bar;
}

function identity(item) {
  return el('div', 'ip-identity',
    el('h3', '', item.name || item.id), el('code', '', item.id));
}

function copyButton(id) {
  const copy = button('复制 ID', async () => {
    try {
      await navigator.clipboard.writeText(id);
      copy.textContent = '已复制';
    } catch {
      copy.textContent = '请手动复制';
    }
    setTimeout(() => { copy.textContent = '复制 ID'; }, 1600);
  });
  copy.setAttribute('aria-label', '复制 ID ' + id);
  copy.setAttribute('aria-live', 'polite');
  return copy;
}

function unitFacts(unit) {
  const fraction = (n, max) => max > 0 ? `${n} / ${max}` : '—';
  const ratio = unit.max_health > 0 ? unit.health / unit.max_health : null;
  const mission = unit.mission < 0 ? '无' : MISSIONS[unit.mission] || `任务 ${unit.mission}`;
  const hp = el('div', 'ip-health',
    el('div', 'ip-line',
      el('span', 'ip-muted', '生命值'),
      el('strong', '', fraction(unit.health, unit.max_health))));
  if (ratio !== null) {
    hp.append(meter('生命值', unit.health, unit.max_health,
      ratio <= 0.25 ? 'ip-critical' : ratio <= 0.5 ? 'ip-low' : 'ip-healthy'));
  }
  return [hp, facts(
    ['所属阵营', unit.owner], ['任务', mission],
    ['等级', ['新兵', '老兵', '精英'][unit.rank]], ['基础价格', format(unit.cost)],
    ['弹药', fraction(unit.ammo, unit.max_ammo)],
    [unit.kind === 'building' ? '驻军' : '载员', fraction(unit.passengers, unit.capacity)],
    ['当前位置', unit.x >= 0 && unit.y >= 0 ? `(${unit.x}, ${unit.y})` : ''],
    ['实例编号', String(unit.uid)], ['目标', unit.target], ['目的地', unit.destination],
  )];
}

function selectionPanel(root, onOpenTech, onWeapon, access, epoch) {
  let latest;
  let latestFrame;
  let snapshot;
  let shown;
  const summary = el('div');
  const unitPick = select('查看已选单位', []);
  const frozen = el('span', 'ip-warn');
  frozen.hidden = true;
  const freeze = button('固定快照', () => {
    const fixed = freeze.getAttribute('aria-pressed') !== 'true';
    freeze.setAttribute('aria-pressed', String(fixed));
    freeze.textContent = fixed ? '恢复实时' : '固定快照';
    frozen.hidden = !fixed;
    frozen.textContent = fixed ? '已固定第 ' + latestFrame + ' 帧 · 选择变化不会覆盖此快照' : '';
    if (fixed) syncWeapon();
    else update(latest, latestFrame);
  });
  freeze.setAttribute('aria-pressed', 'false');
  const note = el('div', 'ip-tags');
  const head = el('div', 'ip-line');
  const body = el('div');
  const actions = el('div', 'ip-buttons');
  const description = el('span');
  const choices = el('div', 'ip-buttons');
  choices.setAttribute('role', 'group');
  choices.setAttribute('aria-label', '武器模式');
  const feedback = el('span', 'ip-muted');
  feedback.setAttribute('role', 'status');
  const weapon = el('div', 'ip-weapon',
    el('div', 'ip-tags', badge('武器'), description), choices, feedback);
  const layout = el('div', 'ip-panel', summary, el('div', 'ip-controls', unitPick, freeze),
    frozen, note, el('section', 'ip-card', head, weapon, body, actions));
  const noUnits = empty('尚未选中单位', '在游戏中点选或框选单位，即可查看实时详情。');

  let pending = false;
  let error = '';

  function syncWeapon() {
    if (!shown) return;
    const options = shown.weapon_options || [];
    weapon.hidden = !shown.weapon && !options.length;
    description.textContent = shown.weapon || '武器模式';
    choices.hidden = feedback.hidden = !options.length;
    const live = access.ready && access.epoch === epoch && frozen.hidden;
    for (const [mode, item] of Array.from(choices.children).entries()) {
      const active = mode === shown.weapon_mode;
      item.disabled = !live || pending;
      item.setAttribute('aria-pressed', String(active));
    }
    feedback.className = error && live ? 'ip-warn' : 'ip-muted';
    const scope = shown.weapon_temporary
      ? '仅本局对该 AI 单位生效。取消选择或关闭 Proxy 后仍保留，选「自动」恢复。'
      : '己方同型号单位同步切换，后续对局沿用此选择。';
    const text = !frozen.hidden ? '快照只读，恢复实时后可切换'
      : !live ? '等待实时数据' : pending ? '正在切换武器…'
      : error || scope;
    if (feedback.textContent !== text) feedback.textContent = text;
  }

  async function changeWeapon(source, mode) {
    if (pending || !access.ready || !frozen.hidden || access.epoch !== epoch ||
        root.firstChild !== layout || !shown?.uid || choices.children[mode] !== source ||
        mode === shown.weapon_mode) return;
    error = '';
    pending = true;
    syncWeapon();
    const result = await onWeapon(epoch, shown.uid, mode);
    pending = false;
    if (shown && choices.children[mode] === source && !result.ok) {
      error = ({
        timeout: '游戏暂未响应，请确认当前模式后再操作。',
        expired: '操作已过期，请返回游戏后重试。',
        stale: '对局或阵营已变化，请重新选择。',
        offline: '游戏连接已断开。',
      })[result.reason] || '未能切换，请检查单位和当前选择。';
    }
    syncWeapon();
  }

  function showUnit() {
    const unit = snapshot.units[unitPick.selectedIndex];
    if (!unit) return;
    const changed = !shown || unit.uid !== shown.uid || unit.id !== shown.id;
    const options = unit.weapon_options || [];
    if (changed || unit.owner !== shown.owner || unit.weapon_temporary !== shown.weapon_temporary ||
        unit.weapon_mode !== shown.weapon_mode || options.length !== choices.children.length ||
        options.some((label, i) => label !== choices.children[i].textContent)) {
      error = '';
      choices.replaceChildren(...options.map((label, mode) =>
        button(label, event => changeWeapon(event.currentTarget, mode))));
    }
    if (changed) {
      const labels = el('div', 'ip-tags', badge(kindName(unit.kind)));
      if (unit.spawned) labels.append(badge('衍生单位', 'ip-muted'));
      head.replaceChildren(identity(unit), labels);
      actions.replaceChildren(copyButton(unit.id),
        button('查看科技详情', () => onOpenTech(unit.id)));
    }
    body.replaceChildren(...unitFacts(unit));
    shown = unit;
    syncWeapon();
  }
  unitPick.addEventListener('change', showUnit);

  function update(data, frame, capture) {
    latest = data;
    latestFrame = frame;
    if (freeze.getAttribute('aria-pressed') === 'true') return;
    if (!data.units.length) {
      if (root.firstChild !== noUnits) root.replaceChildren(noUnits);
      snapshot = null;
      shown = null;
      return;
    }
    if (root.firstChild !== layout) root.replaceChildren(layout);
    summary.replaceChildren(stats(
      ['已选单位', format(data.total)],
      ['受损', format(data.damaged), data.damaged ? 'ip-warn' : ''],
      ['总基础价值', format(data.total_cost)],
    ));
    const units = data.units;
    if (units.length !== snapshot?.units.length || units.some((unit, i) =>
      unit.uid !== snapshot.units[i].uid || unit.id !== snapshot.units[i].id)) {
      unitPick.replaceChildren(...units.map((unit, i) =>
        new Option(`${i + 1}. ${unit.name || unit.id} · #${unit.uid}`, unit.uid)));
      unitPick.selectedIndex = Math.max(0, units.findIndex((unit) => unit.uid === shown?.uid));
      unitPick.disabled = units.length === 1;
    }
    note.hidden = data.total < 2;
    if (!note.hidden) {
      const groups = new Map();
      for (const unit of units) {
        groups.set(unit.kind, (groups.get(unit.kind) || 0) + 1);
      }
      note.replaceChildren(...[...groups].map(([key, count]) =>
        badge(`${kindName(key)} × ${count}`, 'ip-dim')));
      if (data.total > units.length) {
        note.prepend(el('span', 'ip-muted', `前 ${units.length} 个单位`));
      }
    }
    snapshot = data;
    showUnit();
    if (capture) freeze.click();
  }
  return {
    update,
    syncWeapon,
    isFrozen: () => !frozen.hidden,
    resume() {
      root.replaceChildren(layout);
    },
  };
}

function factoryState(factory) {
  if (factory.done) return [factory.kind === 'building' ? '待放置' : '已完成', 'ip-good'];
  if (!factory.id) return ['等待生产', 'ip-warn'];
  if (factory.manual) return ['手动暂停', 'ip-warn'];
  if (factory.on_hold) return ['等待资金', 'ip-warn'];
  if (factory.suspended) return ['已挂起', 'ip-warn'];
  return ['生产中', 'ip-good'];
}

function factoryCard() {
  const header = el('div', 'ip-line');
  const current = el('div', 'ip-line');
  const bar = meter('生产进度', 0, 54, '');
  const balance = el('div', 'ip-muted');
  const queue = el('ol', 'ip-queue');
  const title = el('div', 'ip-queue-title');
  const card = el('section', 'ip-card', header, current, bar, balance, title, queue);
  let lastQueue;
  return {
    card,
    update(factory) {
      const [state, tone] = factoryState(factory);
      header.replaceChildren(el('span', 'ip-muted', kindName(factory.kind) + '生产'),
        badge(state, tone));
      current.hidden = bar.hidden = balance.hidden = !factory.id;
      if (factory.id) {
        bar.className = tone === 'ip-warn' ? 'ip-low' : '';
        bar.value = Math.min(bar.max, Math.max(0, factory.progress));
        const percent = Math.round(bar.value / bar.max * 100);
        current.replaceChildren(identity(factory), el('strong', 'ip-pct', percent + '%'));
        balance.textContent = '剩余费用 ' + format(factory.remaining_cost);
      }

      const waiting = factory.queue;
      if (waiting.length === lastQueue?.length && waiting.every((item, i) =>
        item.id === lastQueue[i].id && item.count === lastQueue[i].count &&
        item.name === lastQueue[i].name)) return;
      title.hidden = queue.hidden = waiting.length === 0;
      const count = waiting.reduce((sum, item) => sum + item.count, 0);
      title.textContent = `等待生产 · ${format(count)}`;
      queue.replaceChildren(...waiting.map((item) =>
        el('li', 'ip-line', el('span', '', item.name || item.id),
          el('code', '', item.id), el('strong', '', '× ' + format(item.count)))));
      lastQueue = waiting;
    },
  };
}

function productionPanel(root) {
  const owner = el('div', 'ip-line');
  const summary = el('div');
  const grid = el('div', 'ip-grid');
  const idle = empty('生产队列空闲', '当前阵营没有正在生产或排队的项目。');
  const cards = [];
  root.replaceChildren(el('div', 'ip-panel', owner, summary, grid, idle));

  return (data) => {
    const delta = data.power_output - data.power_drain;
    owner.replaceChildren(el('h3', '', data.owner || '当前阵营'),
      badge(delta < 0 ? '电力不足' : '电力充足', delta < 0 ? 'ip-warn' : 'ip-good'));
    summary.replaceChildren(stats(['可用资金', format(data.money)],
      ['发电 / 耗电', `${format(data.power_output)} / ${format(data.power_drain)}`],
      ['电力余量', format(delta), delta < 0 ? 'ip-warn' : 'ip-good']));
    idle.hidden = data.factories.length > 0;
    grid.hidden = !idle.hidden;
    while (cards.length > data.factories.length) cards.pop().card.remove();
    data.factories.forEach((factory, i) => {
      if (!cards[i]) {
        cards[i] = factoryCard();
        grid.append(cards[i].card);
      }
      cards[i].update(factory);
    });
  };
}

const PAGE_SIZE = 16;

function techTags(entry, mapRead, rulesRead) {
  const tags = el('div', 'ip-tags', badge(kindName(entry.kind)));
  if (mapRead && entry.map_listed) tags.append(badge('地图列出'));
  if (mapRead && entry.map_defined) {
    tags.append(badge(!rulesRead ? '地图定义' :
      entry.rules_defined ? '地图与规则同名' : '仅地图有定义'));
  } else if (rulesRead && entry.rules_defined) {
    tags.append(badge('基础规则', 'ip-dim'));
  }
  if (mapRead && entry.map_owner) tags.append(badge('地图指定 Owner', 'ip-good'));
  if (entry.configured) tags.append(badge('本阵营名单', 'ip-good'));
  return tags;
}

function techStatus(data) {
  if (!data.found) return el('span', 'ip-warn', '类型或生产数据暂不可用，正在重试。');
  const native = new Map([[1, '可建造'], [0, '不可建造'], [-1, '暂不可建']]);
  const sources = [];
  if (data.configured_unlock) sources.push('阵营名单');
  if (data.scenario_unlock) sources.push('地图归属');
  if (data.selected_unlock) sources.push('选中解锁');
  if (data.catalog_unlock) sources.push('科技库');
  const tags = el('div', 'ip-tags',
    badge('原生判定 · ' + (native.get(data.can_build) || '未知'),
      data.can_build === 1 ? 'ip-good' : data.can_build === -2 ? '' : 'ip-warn'),
    badge(data.sidebar ? '侧栏可见' : '侧栏未显示', data.sidebar ? '' : 'ip-dim'),
    badge(data.queued ? '已入队' : '未入队', data.queued ? 'ip-good' : 'ip-dim'));
  if (data.retiring) tags.append(badge('队列清空后移除', 'ip-warn'));
  return el('div', 'ip-verdict', tags,
    el('span', 'ip-muted', '解锁来源　' + (sources.join('、') || '无')));
}

function techFacts(entry) {
  return facts(
    ['基础价格', format(entry.cost)], ['生命值', format(entry.strength)],
    ['科技等级', format(entry.tech_level)], ['建造上限值', format(entry.build_limit)],
    ['建造耗时倍率', entry.build_time_multiplier > 0 ?
      format(entry.build_time_multiplier) + '×' : '—'],
    ['本阵营名单', entry.configured ? '已收录' : '未收录'],
    ['所属阵营', splitIds(entry.owners).join('、') || '未识别', true],
    ['前置条件', splitIds(entry.prerequisite).join('、') || '未列出或无法读取', true],
    ['限定阵营', splitIds(entry.required_houses).join('、') || '未列出', true],
    ['排除阵营', splitIds(entry.forbidden_houses).join('、') || '未列出', true],
  );
}

function compareRules(entry, rulesRead) {
  const block = el('div', 'ip-comparison');
  if (!rulesRead || !entry.rules_defined) {
    block.append(el('span', 'ip-muted', !rulesRead ?
      '未读取到 rulesmo.ini，暂无基础规则对照。' :
      'rulesmo.ini 中没有同名段，无法对照原值。'));
    return block;
  }
  const table = el('table', 'ip-rule-table',
    el('thead', '', el('tr', '', el('th', '', '参数'),
      el('th', '', '基础规则'), el('th', '', '本局'))));
  const fields = [
    ['价格', entry.rules_cost, entry.cost],
    ['生命值', entry.rules_strength, entry.strength],
    ['所属', entry.rules_owners, entry.owners],
    ['前置', entry.rules_prerequisite, entry.prerequisite],
  ];
  const body = el('tbody');
  for (const [label, base, live] of fields) {
    const ids = typeof base === 'string';
    const original = ids ? splitIds(base).join('、') : base >= 0 ? format(base) : '';
    const current = ids ? splitIds(live).join('、') : format(live);
    const canonical = (text) => [...new Set(splitIds(text.toLowerCase()))].sort().join(',');
    const changed = original && current &&
      (ids ? canonical(base) !== canonical(live) : base !== live);
    body.append(el('tr', '', el('th', '', label), el('td', '', original || '—'),
      el('td', changed ? 'ip-warn' : '', current || '—')));
  }
  table.append(body);
  block.append(table, el('span', 'ip-muted', '橙色表示与 rulesmo.ini 的值不同。横线表示未列出或未读取。'));
  return block;
}

function catalogPanel(root, onTechSelect, onUnlock, access) {
  let scope = 'all';
  let present = null;
  let epoch;
  let verified = false;
  const scopes = el('div', 'ip-scopes');
  for (const [key, text] of [['all', '全部类型'], ['map', '当前场上'], ['mine', '列表已解锁']]) {
    const option = button(text, () => {
      if (scope === key) return;
      scope = key;
      updateScopes();
      filter(selected?.id);
    });
    option.dataset.scope = key;
    scopes.append(option);
  }
  function updateScopes() {
    for (const option of scopes.children) {
      const key = option.dataset.scope;
      option.setAttribute('aria-pressed', String(scope === key));
      option.disabled = (key === 'map' && !present) || (key === 'mine' && !access.epoch);
      if (key === 'mine') option.textContent = '列表已解锁 ' + access.ids.size;
    }
  }
  const toggle = button('解锁建造', () => {
    if (selected && !toggle.disabled) {
      onUnlock(selected.id, !access.ids.has(selected.id), epoch);
    }
  });
  toggle.classList.add('ip-unlock');
  const unavailable = el('div', 'ip-unlock-warning',
    el('strong', '', '科技库解锁不可用'),
    '请完全重启游戏以加载新版 DLL，再进入对局。仅重启桌面端不会更新游戏后端。');
  unavailable.setAttribute('role', 'status');
  const population = el('span', 'ip-muted');
  function updateButton() {
    const granted = access.ids.has(selected?.id);
    unavailable.hidden = Boolean(access.epoch);
    toggle.disabled = !access.epoch || !selected || !verified || !access.ready ||
      epoch !== access.epoch || access.pending;
    toggle.textContent = granted ? '撤销列表解锁' : '解锁建造';
    toggle.classList.toggle('granted', granted);
    toggle.title = !access.epoch ? '请完全重启游戏以加载新版 DLL' :
      granted ? '只撤销列表来源，其他解锁和生产队列保留' :
      '加入当前阵营的本地侧栏，不自动生产。特殊类型可能缺少可用工厂。';
    population.hidden = !present;
    population.textContent = '当前场上 × ' + format(present?.get(selected?.id) || 0);
  }
  const search = el('input', 'ip-input ip-search');
  search.type = 'search';
  search.placeholder = '搜索名称或内部 ID';
  search.setAttribute('aria-label', search.placeholder);
  const kind = select('单位类别', [['', '全部类别'], ...Object.entries(KINDS)]);
  const owner = select('所属阵营', [['', '全部阵营']]);
  const source = select('科技来源', [
    ['', '全部来源'], ['configured', '本阵营名单'], ['map_defined', '地图定义'],
    ['map_listed', '地图列出'], ['map_owner', '地图指定 Owner'],
    ['overlap', '地图与规则同名'], ['onlyMap', '仅地图有定义'],
    ['rules_defined', '基础规则有定义'], ['base', '地图未涉及'],
  ]);
  const count = el('span', 'ip-muted');
  count.setAttribute('aria-live', 'polite');
  const previous = button('上一页', () => changePage(-1));
  const next = button('下一页', () => changePage(1));
  const pageText = el('span', 'ip-muted');
  const list = el('div', 'ip-list');
  list.setAttribute('aria-label', '匹配的科技');
  const details = el('section', 'ip-card ip-detail');
  const status = el('div');
  const warning = el('span', 'ip-warn', '未能读取地图文件，仅显示运行时数据与阵营名单。');
  const layout = el('div', 'ip-panel',
    unavailable, scopes,
    el('div', 'ip-controls', search, button('清空筛选', () => {
      scope = 'all';
      updateScopes();
      search.value = kind.value = owner.value = source.value = '';
      filter();
      search.focus();
    })),
    el('div', 'ip-filters', kind, source, owner), warning,
    el('div', 'ip-line', count, el('div', 'ip-buttons', previous, pageText, next)),
    el('div', 'ip-results', list, details));
  let records = [];
  let filtered = [];
  let page = 0;
  let selected;
  let mapRead;
  let rulesRead;

  function showEntry(entry) {
    const changed = entry?.id !== selected?.id;
    if (changed) verified = false;
    selected = entry;
    updateButton();
    details.hidden = !entry;
    if (entry) {
      for (const row of list.children) {
        row.setAttribute('aria-pressed', String(row.dataset.id === entry.id));
      }
      if (changed || !verified) {
        status.replaceChildren(el('span', 'ip-muted', '正在读取建造状态…'));
      }
      details.replaceChildren(el('div', 'ip-line', identity(entry), toggle),
        el('div', 'ip-line', population, copyButton(entry.id)),
        techTags(entry, mapRead, rulesRead), status, techFacts(entry),
        compareRules(entry, rulesRead),
        el('p', 'ip-muted', '解锁仅添加本地建造权限，不自动生产。地图特殊类型可能没有合适的工厂，联机仍受原生校验。'));
    }
    onTechSelect(entry?.id || '');
  }

  function renderPage(focusId) {
    const pages = Math.ceil(filtered.length / PAGE_SIZE);
    const rows = filtered.slice(page * PAGE_SIZE, (page + 1) * PAGE_SIZE);
    count.textContent = `${format(filtered.length)} / ${format(records.length)} 项`;
    pageText.textContent = `${pages ? page + 1 : 0} / ${pages}`;
    previous.disabled = page <= 0;
    next.disabled = page + 1 >= pages;
    list.replaceChildren(...rows.map(({ entry }) => {
      const row = button('', () => showEntry(entry));
      row.dataset.id = entry.id;
      row.className = 'ip-result';
      const label = entry.name || entry.id;
      row.title = `${label} · ${entry.id}`;
      row.append(el('span', 'ip-muted', kindName(entry.kind)),
        el('span', 'ip-label', label), el('code', '', entry.id));
      row.append(el('span', 'ip-count'));
      return row;
    }));
    updateRows();
    if (!rows.length) {
      list.append(scope === 'mine' && !access.ids.size ?
        empty('未添加列表解锁', '在全部类型或当前场上中选择条目，点击“解锁建造”。') :
        records.length ?
        empty('没有匹配的科技', '尝试更换关键词或清空筛选。') :
        empty('暂未读取到科技', '请在对局加载完成后刷新。'));
    }
    list.scrollTop = 0;
    const current = rows.find(({ entry }) => entry.id === focusId) || rows[0];
    showEntry(current?.entry);
    if (current && current !== rows[0]) {
      const row = list.children[rows.indexOf(current)];
      list.scrollTop = row.offsetTop - (list.clientHeight - row.offsetHeight) / 2;
    }
  }

  function changePage(direction) {
    page += direction;
    renderPage();
  }

  function updateRows() {
    for (const row of list.querySelectorAll('.ip-result')) {
      const id = row.dataset.id;
      const qty = present?.get(id);
      row.lastChild.textContent = qty ? '×' + qty : '';
      row.classList.toggle('ip-granted', access.ids.has(id));
    }
  }

  function filter(focusId, live = false) {
    const query = search.value.trim().toLowerCase();
    const matches = records.filter(({ entry, owners, text }) => {
      if (scope === 'map' && !present?.has(entry.id)) return false;
      if (scope === 'mine' && !access.ids.has(entry.id)) return false;
      if (query && !text.includes(query)) return false;
      if (kind.value && entry.kind !== kind.value) return false;
      if (owner.value && !owners.includes(owner.value)) return false;
      if (source.value === 'base') return !entry.map_defined && !entry.map_listed;
      if (source.value === 'overlap') return entry.map_defined && entry.rules_defined;
      if (source.value === 'onlyMap') return entry.map_defined && !entry.rules_defined;
      return !source.value || entry[source.value];
    });
    if (live && matches.length === filtered.length &&
        matches.every((item, index) => item === filtered[index])) return;
    filtered = matches;
    const index = filtered.findIndex(({ entry }) => entry.id === focusId);
    page = index < 0 ? 0 : Math.floor(index / PAGE_SIZE);
    renderPage(focusId);
  }
  search.addEventListener('input', () => filter());
  for (const field of [kind, source, owner]) field.addEventListener('change', () => filter());

  return {
    catalog(snapshot, focusId, counts, currentEpoch) {
      epoch = currentEpoch;
      present = counts ? new Map(Object.entries(counts)) : null;
      verified = false;
      updateScopes();
      mapRead = snapshot.map_read;
      rulesRead = snapshot.rules_read;
      warning.hidden = mapRead;
      const priorOwner = owner.value;
      records = snapshot.entries.map((entry) => ({
        entry,
        owners: splitIds(entry.owners),
        text: `${entry.name} ${entry.id}`.toLowerCase(),
      }));
      const owners = new Set(records.flatMap((record) => record.owners));
      owner.replaceChildren(new Option('全部阵营', ''),
        ...[...owners].sort().map((id) => new Option(id, id)));
      if (owners.has(priorOwner)) owner.value = priorOwner;
      for (const option of source.options) {
        const key = option.value;
        const needsMap = !['', 'configured', 'rules_defined'].includes(key);
        const needsRules = ['onlyMap', 'overlap', 'rules_defined'].includes(key);
        option.disabled = (needsMap && !mapRead) || (needsRules && !rulesRead);
      }
      if (source.selectedOptions[0]?.disabled) source.value = '';
      if (focusId) {
        search.value = focusId;
        kind.value = owner.value = source.value = '';
      }
      if (root.firstChild !== layout) root.replaceChildren(layout);
      filter(focusId || selected?.id);
    },
    status(data, counts) {
      if (counts) {
        present = new Map(Object.entries(counts));
        if (scope === 'map') filter(selected?.id, true);
        updateRows();
      }
      if (selected && data.id === selected.id) {
        verified = data.found;
        status.replaceChildren(techStatus(data));
      }
      updateButton();
    },
    sync() {
      if (scope === 'mine' && !access.epoch) {
        scope = 'all';
        filter(selected?.id);
      }
      updateScopes();
      if (scope === 'mine') filter(selected?.id, true);
      updateRows();
      updateButton();
    },
  };
}

export function createInspectionPanels(root, onTechSelect, onOpenTech, onUnlock, onWeapon) {
  let selection;
  let catalog;
  let production;
  const access = { ready: false, epoch: 0, ids: new Set(), pending: false };
  return {
    setTechState(epoch, ids, pending) {
      Object.assign(access, { epoch, ids: new Set(ids), pending });
      selection?.syncWeapon();
      catalog?.sync();
    },
    setPending(pending) {
      access.pending = pending;
      catalog?.sync();
    },
    setReady(ready) {
      if (access.ready === ready) return;
      access.ready = ready;
      selection?.syncWeapon();
      catalog?.sync();
    },
    reset(keepSession) {
      if (!keepSession || !selection?.isFrozen()) selection = null;
      catalog = production = null;
      root.replaceChildren();
    },
    resumeSelection() {
      if (!selection?.isFrozen()) return false;
      selection.resume();
      return true;
    },
    selection(snapshot, frame, capture, epoch) {
      selection ??= selectionPanel(root, onOpenTech, onWeapon, access, epoch);
      selection.update(snapshot, frame, capture);
    },
    production(snapshot) {
      production ??= productionPanel(root);
      production(snapshot);
    },
    catalog(snapshot, focusId, counts, epoch) {
      catalog ??= catalogPanel(root, onTechSelect, onUnlock, access);
      catalog.catalog(snapshot, focusId, counts, epoch);
    },
    status(snapshot, counts) {
      catalog?.status(snapshot, counts);
    },
  };
}
