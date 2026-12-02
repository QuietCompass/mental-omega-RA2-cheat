export const FEATURES = Object.freeze([
  {
    id: 19,
    protocolLabel: 'BuildEveryWhere',
    name: '随意建筑',
    description: '解除基地邻接和建造距离限制，但仍遵守地形要求',
    defaultValue: true,
  },
  {
    id: 31,
    protocolLabel: 'ForceEnableInput',
    name: '强制开启剧情输入',
    description: '解除剧情输入锁，并阻止剧情强制移动或切换镜头',
    defaultValue: true,
  },
  {
    id: 32,
    protocolLabel: 'LocalClearShroud',
    name: '本地隐藏迷雾',
    description: '隐藏迷雾，开放黑幕交互、特殊移动及对地强制攻击',
    defaultValue: true,
  },
  {
    id: 38,
    protocolLabel: 'HiddenUnitDisplay',
    name: '隐身/钻地/伪装单位显示（测试）',
    description: '绘制隐身和地下单位，并让幻影坦克等伪装载具显示真实原型',
    defaultValue: false,
  },
  {
    id: 9,
    protocolLabel: 'LocalMapBoundary',
    name: '本地解除镜头边界',
    description: '镜头可移动到地图完整范围',
    defaultValue: false,
  },
  {
    id: 34,
    protocolLabel: 'UnlockPlayerFactionTech',
    name: '解锁玩家所属阵营科技',
    description: '加入官网科技、地图临时 Owner 单位、焚风三组件与 AI 战斗替身',
    defaultValue: false,
  },
  {
    id: 35,
    protocolLabel: 'UnlockSelectedTech',
    name: '解锁所选单位建造权限',
    description: '添加所选类型建造权限；单机可用于 AI 替身类型',
    defaultValue: false,
  },
  {
    id: 40,
    protocolLabel: 'LockBuildTechnology',
    name: '锁定当前建造科技',
    description: '保留当前及随后解锁的建造权限，不让侧栏刷新移除；取消后安全恢复',
    defaultValue: false,
  },
  {
    id: 36,
    protocolLabel: 'SelectAllUnits',
    name: '所有单位可选择',
    description: '允许选择不可选的步兵、载具和飞机；不影响建筑选择规则',
    defaultValue: true,
  },
  {
    id: 41,
    protocolLabel: 'RepairGarrisonedBuildings',
    name: '驻军中立建筑可维修',
    description: '维修模式可作用于当前阵营已驻军的中立建筑，不改变建筑所属方',
    defaultValue: false,
  },
  {
    id: 42,
    protocolLabel: 'ProxyUnitControl',
    name: '单位代理控制',
    description: '已验证：不切换阵营，以单位 Owner 发送移动、攻击等原生战场命令',
    defaultValue: false,
  },
]);

export const FEATURE_BY_ID = new Map(
  FEATURES.map((feature) => [feature.id, feature]),
);

export const FEATURE_ID_BY_PROTOCOL_LABEL = new Map(
  FEATURES.map((feature) => [feature.protocolLabel, feature.id]),
);
