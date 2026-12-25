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
    description: '隐藏迷雾，开放黑幕交互及对地强制攻击',
    defaultValue: true,
  },
  {
    id: 38,
    protocolLabel: 'HiddenUnitDisplay',
    name: '隐身显示与交互',
    description: '显示隐身、钻地和伪装单位，在假建筑上方标「假」。点击隐身敌军查看详情，选中己方单位后点击强攻所在格',
    defaultValue: true,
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
    description: '按首个所选单位的类型解锁，关闭统一撤销；科技库解锁独立保留',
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
    defaultValue: true,
  },
  {
    id: 42,
    protocolLabel: 'ProxyUnitControl',
    name: '实验性单位代理控制',
    description: '不切换阵营，尝试以单位所属方发送移动、攻击等命令；联机可能不同步',
    defaultValue: false,
  },
  {
    id: 43,
    protocolLabel: 'EnemyIntentLines',
    name: '心灵意图线',
    description: '显示敌方攻城、空军、海军及射程超过 10 格单位的攻击目标和移动目的地',
    defaultValue: true,
  },
  {
    id: 44,
    protocolLabel: 'AutoRetreat',
    name: '残血自动回撤',
    description: '己方步兵、地面载具和舰船进入红血时优先寻找安全的维修点，其次返回出发点或较安全的位置。回撤指令受理后离队',
    defaultValue: true,
  },
  {
    id: 45,
    protocolLabel: 'TankSpin',
    name: '坦克旋转',
    description: '记住选中的坦克，交替下达转向移动和停止指令。车辆可能小幅挪动，手动下令退出',
    defaultValue: false,
  },
  {
    id: 46,
    protocolLabel: 'AutoClear',
    name: '自动清场',
    description: '持续清理布景、中立民房与灯塔、中立民用空车以及无主、中立和敌方围墙，保留可驻军建筑、爆炸物和友军围墙，手动下令的单位退出',
    defaultValue: false,
  },
  {
    id: 47,
    protocolLabel: 'CrateDisplay',
    name: '奖励箱显示',
    description: '显示已指定的奖励类别，拾取时抽取的箱子标「随」',
    defaultValue: true,
  },
]);

export const FEATURE_BY_ID = new Map(
  FEATURES.map((feature) => [feature.id, feature]),
);

export const FEATURE_ID_BY_PROTOCOL_LABEL = new Map(
  FEATURES.map((feature) => [feature.protocolLabel, feature.id]),
);
