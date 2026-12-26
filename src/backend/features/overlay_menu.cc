#include "backend/features/overlay_menu.h"

#include <algorithm>
#include <format>
#include <string_view>

#include "base/windows_shit.h"
#include "backend/hook/trainer.h"

namespace yrtr::backend::features {
namespace {
using namespace std::chrono_literals;

enum class Action {
  Toggle, Unit, ClearUnits, Square, Coast, Recall, Next, Confirm, Restore,
  Load, Garrison, Production, Harvest, Heart, Text, SellAI, OreValue, InstantBuild, AutoRepair
};

struct Option {
  int key;
  const wchar_t* name;
  FnLabel label;
  Action action = Action::Toggle;
  std::wstring_view word{};
  std::wstring_view hint{};
};

constexpr Option kOptions[] = {
    {'P', L"单位代理控制", FnLabel::kProxyUnitControl, Action::Toggle, L"Proxy"},
    {'U', L"追加所选单位科技", FnLabel::kUnlockSelectedTech, Action::Unit, L"Unit"},
    {'F', L"解锁本阵营科技", FnLabel::kUnlockPlayerFactionTech, Action::Toggle, L"Faction"},
    {'C', L"自动清场", FnLabel::kAutoClear, Action::Toggle, L"Clear",
     L"清中立和敌方墙  ·  保留可驻军建筑和爆炸物  ·  再按全停"},
    {'S', L"快速方阵", FnLabel::kInvalid, Action::Square, L"Square",
     L"3×3 起自动扩展  ·  左键确认中心  ·  右键取消"},
    {'R', L"坦克旋转", FnLabel::kTankSpin, Action::Toggle, L"Rotate",
     L"转向后自动停止  ·  可能挪动  ·  单独下令退出，再按全停"},
    {0, L"清空所选解锁", FnLabel::kInvalid, Action::ClearUnits, {},
     L"清空 Alt+U 和科技库解锁  ·  保留阵营科技和生产队列"},
    {'B', L"沿岸布阵", FnLabel::kInvalid, Action::Coast, L"Beach",
     L"单击或拖选岸段  ·  载具优先，步兵补位"},
    {0, L"战斗辅助", FnLabel::kAutoRetreat, Action::Toggle, {},
     L"分配火力、保持射程、轮换、疏散、残血回撤及维修归队"},
    {'A', L"敌机返航 / 投送", FnLabel::kInvalid, Action::Recall, L"Aircraft",
     L"仅敌机 · 活动中的敌方空降运输机就地投送 · 排除中立机"},
    {0, L"心灵意图线", FnLabel::kEnemyIntentLines, Action::Toggle, {},
     L"攻城、海空、远程与突袭 · 艇后数字为增援倒计时（秒）"},
    {0, L"辅助显示", FnLabel::kHiddenUnitDisplay, Action::Toggle, {},
     L"雷达小地图无迷雾，显示隐身单位 · 奖励箱、红血标记 · Ctrl 弹道"},
    {0, L"选择所有非建筑单位", FnLabel::kSelectAllUnits},
    {0, L"解除镜头边界", FnLabel::kLocalMapBoundary},
    {0, L"随意建筑", FnLabel::kBuildEveryWhere},
    {0, L"驻军中立建筑可维修", FnLabel::kRepairGarrisonedBuildings},
    {0, L"解除剧情输入限制", FnLabel::kForceEnableInput},
    {0, L"预选下一阵营", FnLabel::kInvalid, Action::Next},
    {0, L"确认切换预选阵营", FnLabel::kInvalid, Action::Confirm},
    {0, L"恢复原阵营", FnLabel::kInvalid, Action::Restore},
    {'L', L"自动装载", FnLabel::kInvalid, Action::Load, L"Load",
     L"混选乘员和载具 · 按兵种均分 · 保留原路线，沿途及停车后重试"},
    {'G', L"自动驻军", FnLabel::kInvalid, Action::Garrison, L"Garrison",
     L"步兵优先占空楼，工程师接管空车 · 移动中重试，落地后执行"},
    {0, L"工厂生产进度", FnLabel::kInvalid, Action::Production, {},
     L"在玩家和 AI 的工厂上方显示在产项目图标与进度"},
    {0, L"闲置矿车复工", FnLabel::kInvalid, Action::Harvest, {},
     L"尝试恢复长期闲置矿车的采矿  ·  手动指令优先"},
    {'H', L"心形布阵", FnLabel::kInvalid, Action::Heart, L"Heart",
     L"选择己方地面单位或舰船  ·  单击中心确认"},
    {'T', L"文字布阵", FnLabel::kInvalid, Action::Text, L"Text",
     L"点击输入文字  ·  回车或再点本行预览"},
    {0, L"出售 AI 建筑", FnLabel::kInvalid, Action::SellAI, {},
     L"实验  ·  仅敌对电脑  ·  左键确认单栋，右键取消"},
    {0, L"矿区收益", FnLabel::kInvalid, Action::OreValue, {},
     L"鼠标指向矿石  ·  查看单格、整片矿区及当前精炼加成"},
    {0, L"瞬间建造（单机）", FnLabel::kInvalid, Action::InstantBuild, {},
     L"仅原阵营  ·  正常扣费  ·  新单机对局沿用上次设置"},
    {0, L"自动维修建筑", FnLabel::kInvalid, Action::AutoRepair, {},
     L"资金 > 3000  ·  己方与驻军建筑  ·  手动取消后本次不再启动"},
    {'D', L"清理敌方建筑", FnLabel::kBuildingSweep, Action::Toggle, L"Destroy",
     L"选中己方对地部队  ·  分配火力拆除附近敌方建筑  ·  再按 Alt+D 停止"},
    {0, L"战场预警", FnLabel::kBattleWarning, Action::Toggle, {},
     L"超武、空降、空袭与危险落区  ·  自动疏散由战斗辅助控制"},
    {0, L"玩家概览", FnLabel::kPlayerOverview, Action::Toggle, {},
     L"全员资金、供电/耗电、缺电/停电 · 拖动表头 · Proxy 同 Alt+P"},
};
static_assert(std::size(kOptions) == kHomeOptions);

std::wstring Wide(std::string_view value) {
  if (value.empty()) return L"—";
  const int length = static_cast<int>(std::min<size_t>(value.size(), 2048));
  std::wstring text(length, L' ');
  const int size = MultiByteToWideChar(CP_UTF8, 0, value.data(), length,
                                       text.data(), length);
  text.resize(size);
  return text;
}

std::wstring Kind(std::string_view kind) {
  if (kind == "vehicle") return L"载具";
  if (kind == "infantry") return L"步兵";
  if (kind == "aircraft") return L"飞机";
  return L"建筑";
}

constexpr std::array kKinds{"", "infantry", "vehicle", "aircraft", "building"};

std::wstring Fold(std::wstring input) {
  for (auto& ch : input)
    if (ch >= L'a' && ch <= L'z') ch -= L'a' - L'A';
  return input;
}

std::wstring Mission(int id) {
  constexpr std::array missions{
      L"休眠",     L"攻击",    L"移动",     L"队列移动", L"撤退", L"警戒",
      L"坚守",     L"进入",    L"占领",     L"被吞没",   L"采集", L"区域警戒",
      L"返回",     L"停止",    L"伏击",     L"搜寻",     L"卸载", L"破坏",
      L"建造",     L"出售",    L"维修",     L"救援",     L"导弹", L"无威胁",
      L"开启",     L"巡逻",    L"空降接近", L"空降飞越", L"等待", L"攻击移动",
      L"侦察接近", L"侦察飞越"};
  if (id < 0) return L"无";
  return id < std::ssize(missions) ? missions[id] : std::format(L"#{}", id);
}

std::wstring Capacity(int used, int limit) {
  return limit > 0 || used > 0 ? std::format(L"{} / {}", used, limit) : L"—";
}

std::vector<std::wstring> DetailLines(std::wstring_view field, int limit) {
  std::vector<std::wstring> lines;
  while (!field.empty()) {
    size_t length = 0, split = 0;
    int budget = limit;
    while (length < field.size()) {
      const auto ch = field[length];
      budget -= ch >= 128 || ch == L'W' || ch == L'M' ? 2 : 1;
      if (budget < 0) break;
      ++length;
      if (ch == L',' || ch == L' ') split = length;
    }
    if (length < field.size() && split) length = split;
    lines.emplace_back(field.substr(0, length));
    field.remove_prefix(length);
  }
  return lines;
}

std::wstring Feedback(const TechActionResult& result) {
  if (result.ok) {
    if (result.enabled) return Wide(result.id) + L" 已解锁 · 仍需适配工厂";
    return Wide(result.id) + (result.retained ? L" 已撤销 · 其他权限或队列保留"
                                              : L" 已撤销列表解锁");
  }
  if (result.reason == "no_selection") return L"请先选中单位";
  if (result.reason == "sidebar_full") return L"当前侧栏已满或分类无效";
  if (result.reason == "stale") return L"对局已变化，请重新选择";
  return L"无法添加此类型 · 请检查侧栏与对局状态";
}
}

std::wstring_view MenuInput::HomeWord(int index) {
  if (index < 0 || index >= kHomeOptions) return {};
  return kOptions[index].word;
}

std::wstring_view MenuInput::HomeHint(int index) {
  if (index < 0 || index >= kHomeOptions) return {};
  return kOptions[index].hint;
}

bool MenuInput::OpensPanel() const {
  return kind == Tab || (kind == Shortcut && value >= 0 && value < kHomeOptions &&
                         kOptions[value].action == Action::Text);
}

std::optional<MenuInput> MenuInput::AltKey(int key, bool selection_shortcut) {
  if (key == 'K') return MenuInput{Tab, 1};
  if (key == 'I') return MenuInput{Tab, 2};
  if (key == 'Q') return MenuInput{Tab, 3};
  if (!key || (key == 'U' && !selection_shortcut)) return std::nullopt;
  for (int i = 0; i < kHomeOptions; ++i)
    if (kOptions[i].key == key) return MenuInput{Shortcut, i};
  return std::nullopt;
}

std::optional<MenuInput> MenuInput::Mouse(Hit hit, const OverlayFrame& frame) {
  switch (hit.kind) {
    case Control::Tab:
      return MenuInput{Tab, hit.index};
    case Control::Row:
      return MenuInput{Click, hit.index};
    case Control::Filter:
      return MenuInput{Filter, hit.index};
    case Control::Choice:
      return MenuInput{PickFilter, hit.index};
    case Control::DropPage:
      return MenuInput{Page, hit.index};
    case Control::Previous:
    case Control::Next:
      return MenuInput{frame.tab == 2 ? Navigate : Page,
                       hit.kind == Control::Next ? 1 : -1};
    case Control::Track:
      return MenuInput{Page, hit.index};
    case Control::Clear:
      return MenuInput{Clear};
    case Control::Action:
      if (frame.tab == 2 && frame.dropdown >= 0) return MenuInput{Dismiss};
      return MenuInput{ActionButton};
    case Control::Refresh:
      return MenuInput{Refresh};
    case Control::Details:
      return MenuInput{Details};
    default:
      if (frame.dropdown >= 0) return MenuInput{Dismiss};
  }
  return std::nullopt;
}

constexpr std::array kScopes{L"全部类型", L"当前场上", L"列表已解锁",
                             L"全部已解锁"};

int OverlayMenu::ViewStart() {
  const int visible = frame_.layout.Capacity(tab_);
  position_ = std::clamp(position_, 0, std::max(0, count_ - 1));
  first_ = std::clamp(first_, std::max(0, position_ - visible + 1), position_);
  first_ = std::min(first_, std::max(0, count_ - visible));
  frame_.first = first_;
  frame_.total = count_;
  frame_.position = position_;
  frame_.cursor = count_ ? position_ - first_ : -1;
  return first_;
}

void OverlayMenu::Choose(int index) {
  if (index < 0 || index >= frame_.drop_count) return;
  if (frame_.dropdown == 0) scope_ = index;
  if (frame_.dropdown == 1) category_ = index;
  if (frame_.dropdown == 2) owner_ = index;
  frame_.dropdown = -1;
  position_ = first_ = 0;
  current_id_.clear();
}

const UnitInfo* OverlayMenu::WeaponUnit() const {
  if (tab_ != 2 || preview_ || position_ < 0 || position_ >= std::ssize(selection_.units))
    return nullptr;
  const auto& unit = selection_.units[position_];
  if (!unit.uid || unit.weapon_options.size() < 2 || unit.weapon_mode < 0 ||
      unit.weapon_mode >= std::ssize(unit.weapon_options)) return nullptr;
  return &unit;
}

void OverlayMenu::ComposeDropdown() {
  auto& f = frame_;
  f.choices.clear();
  if (f.dropdown < 0) return;
  const auto* unit = WeaponUnit();
  f.drop_count = static_cast<int>(tab_ == 2 ? (unit ? unit->weapon_options.size() : 0)
                                  : f.dropdown == 0 ? kScopes.size()
                                  : f.dropdown == 1 ? kKinds.size()
                                                    : owners_.size());
  if (!f.drop_count) {
    f.dropdown = -1;
    return;
  }
  f.drop_selected = std::clamp(f.drop_selected, 0, f.drop_count - 1);
  const int n = f.layout.DropRows();
  f.drop_first = std::clamp(f.drop_first, std::max(0, f.drop_selected - n + 1),
                            f.drop_selected);
  f.drop_first = std::min(f.drop_first, std::max(0, f.drop_count - n));
  for (int i = f.drop_first; i < std::min(f.drop_count, f.drop_first + n);
       ++i) {
    if (unit)
      f.choices.push_back(Wide(unit->weapon_options[i]));
    else if (f.dropdown == 0)
      f.choices.emplace_back(kScopes[i]);
    else if (f.dropdown == 1)
      f.choices.emplace_back(i ? Kind(kKinds[i]) : L"全部类别");
    else
      f.choices.push_back(owners_[i]);
  }
}

void OverlayMenu::Reset(uint32_t epoch) {
  const auto settings = fields_;
  *this = OverlayMenu{};
  fields_ = settings;
  epoch_ = epoch;
}

void OverlayMenu::PreviewHidden(SelectionSnapshot snapshot) {
  if (snapshot.units.size() != 1) return ClearPreview();
  if (tab_ == 2) frame_.dropdown = -1;
  selection_ = std::move(snapshot);
  preview_ = true;
  position_ = first_ = 0;
  Resample();
}

void OverlayMenu::ClearPreview() {
  if (!preview_) return;
  preview_ = false;
  selection_ = {};
  Resample();
}

void OverlayMenu::Sample(hook::ITrainer& trainer, bool refresh) {
  if (tab_ == 2 && preview_) return;
  if (!tab_) return;
  const std::string_view view = tab_ == 1   ? "catalog"
                                : tab_ == 2 ? "selection"
                                            : "production";
  auto reply = trainer.Inspect({.serial = ++serial_,
                                .view = std::string(view),
                                .refresh = refresh && view == "catalog"});
  if (tab_ == 2 && frame_.dropdown >= 0) {
    const auto* before = WeaponUnit();
    const auto* current = std::get_if<SelectionSnapshot>(&reply.data);
    if (!before || reply.epoch != epoch_ || !current || position_ >= std::ssize(current->units)) {
      frame_.dropdown = -1;
    } else {
      const auto& after = current->units[position_];
      if (before->uid != after.uid || before->id != after.id || before->owner != after.owner ||
          before->weapon_temporary != after.weapon_temporary ||
          before->weapon_mode != after.weapon_mode ||
          before->weapon_options != after.weapon_options)
        frame_.dropdown = -1;
    }
  }
  if (reply.epoch != epoch_) return;
  if (reply.present) {
    present_ = std::move(*reply.present);
    grants_ = std::move(reply.grants);
  }
  if (auto* catalog =
          std::get_if<std::shared_ptr<const TechCatalog>>(&reply.data)) {
    if (catalog_ != *catalog) {
      catalog_ = std::move(*catalog);
      IndexCatalog();
    }
  } else if (auto* selection = std::get_if<SelectionSnapshot>(&reply.data)) {
    selection_ = std::move(*selection);
  } else if (auto* production = std::get_if<ProductionSnapshot>(&reply.data)) {
    production_ = std::move(*production);
  }
}

bool OverlayMenu::RunOption(hook::ITrainer& trainer, const State& state, int index,
                            Clock::time_point now) {
  if (index < 0 || index >= kHomeOptions) return false;
  const auto& option = kOptions[index];
  const auto action = option.action;
  if (action == Action::Text) {
    if (!typing_) {
      typing_ = overwrite_ = true;
      frame_.notice = L"输入文字  ·  回车或再点本行预览";
    } else if (motto_.find_first_not_of(L" ") == std::wstring::npos) {
      frame_.notice = L"请先输入文字";
    } else {
      typing_ = false;
      formation_ = Formation::Text;
    }
    return false;
  }
  typing_ = false;
  if (action == Action::InstantBuild) {
    instant_requested_ = true;
    return false;
  }
  if (action == Action::SellAI) {
    sale_requested_ = true;
    return false;
  }
  if (action == Action::Heart) {
    formation_ = Formation::Heart;
    return false;
  }
  if (action == Action::Load || action == Action::Garrison) {
    boarding_ = action == Action::Load ? Boarding::Transport : Boarding::Garrison;
    return false;
  }
  bool* local = action == Action::Production ? &fields_.production :
                action == Action::Harvest ? &fields_.harvest :
                action == Action::OreValue ? &fields_.ore_value :
                action == Action::AutoRepair ? &fields_.auto_repair : nullptr;
  if (local) {
    *local = !*local;
    frame_.notice = std::wstring(option.name) + (*local ? L"已开启" : L"已关闭");
    return true;
  }
  if (action == Action::Coast || action == Action::Square) {
    formation_ = action == Action::Square ? Formation::Square : Formation::Coast;
    return false;
  }
  if (action == Action::Unit) return Activate(trainer, state, true);
  if (action == Action::ClearUnits) {
    const int count = trainer.OnClearManualTech(epoch_);
    frame_.notice = count < 0 ? L"对局已变化，请重新操作"
                  : count == 0 ? L"没有所选单位或科技库解锁可清空"
                  : std::format(L"已清空所选和科技库解锁，共 {} 项  ·  阵营科技保留", count);
    return count > 0;
  }
  if (option.label != FnLabel::kInvalid) {
    const auto label = option.label;
    const bool active = state.ckbox_states.at(label).activate;
    const bool desired = !active;
    trainer.OnCheckboxEvent(label, desired);
    const auto after = trainer.state();
    const bool actual = after.ckbox_states.at(label).activate;
    if (label == FnLabel::kBuildingSweep) {
      frame_.notice = !desired ? L"已停止清理敌方建筑"
          : !actual ? L"请先选中己方可对地攻击的部队"
          : std::format(L"清理敌方建筑 · 已指定 {} 个单位，再按 Alt+D 停止", after.sweep_count);
      return false;
    }
    if (label == FnLabel::kAutoClear) {
      frame_.notice = !desired ? L"自动清场已关闭"
                  : !actual ? L"请先选中己方可攻击地面的单位"
                  : std::format(L"自动清场 · 已记住 {} 个单位，再按 Alt+C 停止",
                                after.clearing_count);
      return false;
    }
    frame_.notice = actual != desired ? L"未能切换，请检查当前对局"
                    : std::wstring(option.name) +
                                       (actual ? L" · 已开启" : L" · 已关闭");
    if (label == FnLabel::kProxyUnitControl && desired && actual)
      frame_.notice = L"单位代理控制已开启 · 结盟不会授予共享控制权";
    if (label == FnLabel::kAutoRetreat && desired && actual)
      frame_.notice = L"战斗辅助已开启 · 老兵优先回撤，维修后尝试归队";
    if (label == FnLabel::kTankSpin && desired)
      frame_.notice = actual
          ? std::format(L"旋转 · 已记住 {} 辆，可能挪动，再按 Alt+R 停止",
                        after.spinning_count)
          : L"请先选中可移动的己方坦克";
    if (label == FnLabel::kEnemyIntentLines && desired && actual)
      frame_.notice = L"心灵意图线已开启 · 红实线攻击，青虚线移动";
    if (label == FnLabel::kPlayerOverview && desired && actual)
      frame_.notice = L"玩家概览已开启 · Proxy 同 Alt+P · 开启后可点接管";
    if (label == FnLabel::kHiddenUnitDisplay) {
      fields_.red = actual;
      if (desired && actual)
        frame_.notice = L"雷达小地图同步去雾、显示隐身单位 · 按住 Ctrl 预览弹道";
    }
    return false;
  }
  if (action == Action::Recall) {
    if (!state.aircraft_recall.available) {
      frame_.notice = L"当前无法执行敌机返航 / 投送";
      return false;
    }
    trainer.OnRecallEnemyAircraftEvent();
    const auto recall = trainer.state().aircraft_recall;
    frame_.notice = recall.matched
        ? std::format(L"敌机返航 / 投送 · 指令已排入 {} / {} 架", recall.queued, recall.matched)
        : L"当前没有可下令的敌机";
    return false;
  }
  const auto& houses = state.house_control;
  if (!houses.available || houses.houses.empty()) {
    frame_.notice = L"当前没有可用阵营";
    return false;
  }
  const auto& list = houses.houses;
  const bool pending = candidate_ && now < candidate_until_;
  auto it =
      std::ranges::find(list, pending ? candidate_ : houses.current_house_id,
                        &HouseDescription::unique_id);
  if (action == Action::Next) {
    if (it == list.end() || ++it == list.end()) it = list.begin();
    candidate_ = it->unique_id;
    candidate_until_ = now + 5s;
    frame_.notice = L"5 秒内点击「确认切换预选阵营」 · " + Wide(it->display_name);
  } else if (action == Action::Restore || (action == Action::Confirm && pending && it != list.end())) {
    const auto target = action == Action::Restore ? houses.original_house_id : candidate_;
    candidate_ = 0;
    trainer.OnHouseControlEvent(action == Action::Restore ? 0 : target);
    frame_.notice = trainer.state().house_control.current_house_id != target
                        ? L"阵营切换失败"
                    : action == Action::Restore ? L"已恢复原阵营"
                                 : L"已切换阵营 · 点击「恢复原阵营」可返回";
  } else {
    frame_.notice = L"请先点击「预选下一阵营」，5 秒内确认";
  }
  return false;
}

bool OverlayMenu::Activate(hook::ITrainer& trainer, const State& state,
                           bool selection) {
  if (!selection && (tab_ != 1 || current_id_.empty())) return false;
  const auto& id = current_id_;
  auto result = trainer.OnTechAction(
      {.serial = ++serial_,
       .epoch = epoch_,
       .source = selection ? "selection" : "catalog",
       .id = selection ? std::string{} : id,
       .enabled =
           selection || !std::ranges::contains(state.catalog_unlocks, id)});
  frame_.notice = Feedback(result);
  return result.ok;
}

bool OverlayMenu::Update(hook::ITrainer& trainer, const State& state,
                         std::optional<MenuInput> input, Clock::time_point now,
                         bool visible) {
  if (!state.tech_epoch) return false;
  if (state.tech_epoch != epoch_) {
    Reset(state.tech_epoch);
    input.reset();
  }
  fields_.red = state.ckbox_states.at(FnLabel::kHiddenUnitDisplay).activate;
  bool changed = false;
  bool refresh = false;
  const bool clear_notice =
      notice_until_ != Clock::time_point{} && now >= notice_until_;
  if (clear_notice) {
    frame_.notice.clear();
    notice_until_ = {};
  }
  if (!input && !layout_changed_ && !clear_notice && now < next_sample_ &&
      (tab_ != 1 || last_grants_ == state.catalog_unlocks))
    return false;
  layout_changed_ = false;
  if (input) {
    auto [kind, value] = *input;
    if (typing_ && tab_ == 0) {
      if (kind == MenuInput::Type || kind == MenuInput::Erase || kind == MenuInput::Clear) {
        if (overwrite_ || kind == MenuInput::Clear) motto_.clear();
        overwrite_ = false;
        if (kind == MenuInput::Erase && !motto_.empty()) motto_.pop_back();
        if (kind == MenuInput::Type && value >= 32 && value < 65536 &&
            (value < 0xd800 || value > 0xdfff) && motto_.size() < 32)
          motto_ += wchar_t(value);
        Notice(L"文字  " + motto_ + L"  ·  回车预览", now);
        Compose(state);
        return false;
      }
      if (kind == MenuInput::Confirm) {
        RunOption(trainer, state, position_, now);
        return false;
      }
      if (kind != MenuInput::Click && !(kind == MenuInput::Shortcut && input->OpensPanel()))
        typing_ = false;
    }
    const int per_page = frame_.layout.Capacity(tab_);
    if (kind != MenuInput::Click) clicked_id_.clear();
    if (frame_.dropdown >= 0) {
      if (kind == MenuInput::Move || kind == MenuInput::Wheel ||
          kind == MenuInput::Page) {
        const int n = frame_.layout.DropRows();
        const int step = value * (kind == MenuInput::Page ? n : 1);
        frame_.drop_selected += step;
        if (kind != MenuInput::Move) frame_.drop_first += step;
        ComposeDropdown();
        return false;
      }
      if (kind == MenuInput::Confirm) {
        kind = MenuInput::PickFilter;
        value = frame_.drop_selected;
      }
      if (kind != MenuInput::PickFilter && kind != MenuInput::Filter)
        frame_.dropdown = -1;
    }
    if (kind == MenuInput::Navigate) {
      if (tab_ == 0 && frame_.layout.Columns(0) == 2) {
        const int lines = frame_.layout.Lines(0);
        if ((value > 0 && frame_.cursor < lines &&
             frame_.cursor + lines < std::ssize(frame_.rows)) ||
            (value < 0 && frame_.cursor >= lines)) {
          kind = MenuInput::Move;
          value *= lines;
        } else
          return false;
      } else if (tab_ == 2) {
        kind = MenuInput::Move;
      } else {
        kind = MenuInput::Tab;
        value += tab_;
      }
    }
    switch (kind) {
      case MenuInput::Navigate:
      case MenuInput::Dismiss:
        break;
      case MenuInput::Filter:
        if (tab_ != 1 || value < 0 || value > 2) break;
        frame_.dropdown = frame_.dropdown == value ? -1 : value;
        frame_.drop_selected =
            value == 0 ? scope_
                       : static_cast<int>(value == 1 ? category_ : owner_);
        frame_.drop_first = 0;
        break;
      case MenuInput::PickFilter:
        if (frame_.dropdown < 0) break;
        if (tab_ == 2) {
          if (visible) Sample(trainer, false);
          const auto* unit = WeaponUnit();
          if (visible && frame_.dropdown >= 0 && unit && value >= 0 &&
              value < std::ssize(unit->weapon_options)) {
            changed = trainer.OnWeaponMode(epoch_, unit->uid, value);
            if (changed) {
              const auto scope = unit->weapon_temporary ? L" · 本局仅该单位 · " : L"  ·  武器已设为";
              Notice(Wide(unit->name) + scope + Wide(unit->weapon_options[value]), now);
              refresh = true;
            }
          }
          if (!changed) Notice(L"武器未更改，请重新选择单位", now);
          frame_.dropdown = -1;
        } else if (tab_ == 1) {
          Choose(value);
        }
        break;
      case MenuInput::Shortcut:
        if (value < 0 || value >= kHomeOptions || !kOptions[value].key) break;
        if (kOptions[value].action == Action::Text) {
          ClearPreview();
          tab_ = 0;
          position_ = value;
          current_id_.clear();
          frame_.dropdown = -1;
          next_sample_ = {};
        }
        changed = RunOption(trainer, state, value, now);
        notice_until_ = now + 2500ms;
        break;
      case MenuInput::Cycle:
        value += tab_;
        [[fallthrough]];
      case MenuInput::Tab:
        tab_ = (value + 4) % 4;
        if (tab_ != 2) ClearPreview();
        position_ = first_ = 0;
        current_id_.clear();
        frame_.notice.clear();
        next_sample_ = {};
        break;
      case MenuInput::Jump:
        position_ = value < 0 ? 0 : std::max(0, count_ - 1);
        current_id_.clear();
        break;
      case MenuInput::Slide:
        first_ = position_ =
            std::clamp(value, 0, std::max(0, count_ - per_page));
        current_id_.clear();
        break;
      case MenuInput::Wheel:
      case MenuInput::Page:
      case MenuInput::Move: {
        const int step =
            value * (kind == MenuInput::Page && tab_ != 2 ? per_page : 1);
        position_ = std::clamp(position_ + step, 0, std::max(0, count_ - 1));
        if (kind != MenuInput::Move && tab_ != 2)
          first_ = std::clamp(first_ + step, 0, std::max(0, count_ - per_page));
        current_id_.clear();
        break;
      }
      case MenuInput::Details:
        if (tab_ == 1) ++detail_page_;
        break;
      case MenuInput::Owner:
      case MenuInput::Category:
      case MenuInput::Scope:
      case MenuInput::Type:
      case MenuInput::Erase:
      case MenuInput::Clear:
        if (tab_ != 1) break;
        if (kind == MenuInput::Scope) scope_ = (scope_ + 1) % 4;
        if (kind == MenuInput::Category)
          category_ = (category_ + 1) % kKinds.size();
        if (kind == MenuInput::Owner && !owners_.empty())
          owner_ = (owner_ + 1) % owners_.size();
        if (kind == MenuInput::Type && search_.size() < 96)
          search_ += wchar_t(value);
        if (kind == MenuInput::Erase && !search_.empty()) search_.pop_back();
        if (kind == MenuInput::Clear) search_.clear();
        position_ = first_ = 0;
        current_id_.clear();
        break;
      case MenuInput::Click:
        if (value < 0 || value >= std::ssize(frame_.rows) || tab_ == 2) break;
        position_ = frame_.first + value;
        if (tab_ == 3) break;
        if (tab_ == 0) {
          changed = RunOption(trainer, state, position_, now);
          notice_until_ = now + (kOptions[position_].action == Action::Next ? 5s : 2500ms);
          break;
        }
        if (current_id_ != ids_[value]) detail_page_ = 0;
        current_id_ = ids_[value];
        if (frame_.cursor != value || clicked_id_ != current_id_ ||
            now - clicked_at_ >
                std::chrono::milliseconds(GetDoubleClickTime())) {
          clicked_id_ = current_id_;
          clicked_at_ = now;
          break;
        }
        clicked_id_.clear();
        [[fallthrough]];
      case MenuInput::Confirm:
      case MenuInput::ActionButton:
        if (tab_ == 2) {
          const auto* unit = WeaponUnit();
          if (!visible || !unit || frame_.action.empty()) break;
          frame_.dropdown = 0;
          frame_.drop_selected = unit->weapon_mode;
          frame_.drop_first = 0;
          frame_.notice.clear();
          refresh = true;
          break;
        }
        if (kind == MenuInput::Confirm && tab_ == 0) {
          if (!kOptions[position_].key) break;
          changed = RunOption(trainer, state, position_, now);
        } else {
          if (kind == MenuInput::ActionButton &&
              (tab_ != 1 || frame_.action.empty()))
            break;
          changed = Activate(trainer, state, false);
        }
        notice_until_ = now + 2500ms;
        break;
      case MenuInput::Refresh:
        refresh = true;
        break;
    }
  }
  if (!visible || state.tech_epoch != epoch_) return changed;
  if (refresh || now >= next_sample_ ||
      (tab_ == 1 &&
       (changed || (input && input->kind == MenuInput::Shortcut)))) {
    Sample(trainer, refresh);
    next_sample_ = now + (tab_ == 1 ? 300ms : tab_ == 0 ? 150ms : 100ms);
    if (refresh && tab_ == 1) {
      frame_.notice = L"已刷新当前地图科技";
      notice_until_ = now + 1500ms;
    }
  }
  if (changed || (input && (input->kind == MenuInput::Confirm ||
                            input->kind == MenuInput::Click ||
                            input->kind == MenuInput::Shortcut))) {
    Compose(trainer.state());
  } else {
    Compose(state);
  }
  return changed;
}

void OverlayMenu::IndexCatalog() {
  index_.clear();
  const auto previous = owner_ < owners_.size() ? owners_[owner_] : L"";
  owners_ = {L"全部阵营"};
  owner_ = 0;
  if (!catalog_) return;
  index_.reserve(catalog_->entries.size());
  for (const auto& entry : catalog_->entries) {
    auto& record = index_.emplace_back();
    record.text = Fold(Wide(entry.id) + L" " + Wide(entry.name) + L" " +
                       Wide(entry.kind) + L" " + Kind(entry.kind) + L" " +
                       Wide(entry.owners) + L" " + Wide(entry.sides));
    for (const auto* list : {&entry.sides, &entry.owners}) {
      std::string_view ids(*list);
      while (!ids.empty()) {
        const auto comma = ids.find(',');
        auto name = Wide(ids.substr(0, comma));
        if (!std::ranges::contains(owners_, name)) owners_.push_back(name);
        record.owners.push_back(std::move(name));
        if (comma == ids.npos) break;
        ids.remove_prefix(comma + 1);
      }
    }
  }
  const auto found = std::ranges::find(owners_, previous);
  if (found != owners_.end()) owner_ = found - owners_.begin();
}

void OverlayMenu::ComposeCatalog(const State& state) {
  last_grants_ = state.catalog_unlocks;
  std::vector<const TechEntry*> matches;
  const auto query = Fold(search_);
  for (size_t i = 0; i < index_.size(); ++i) {
    const auto& entry = catalog_->entries[i];
    const auto& record = index_[i];
    if ((scope_ == 1 && !present_.contains(entry.id)) ||
        (scope_ == 2 &&
         !std::ranges::contains(state.catalog_unlocks, entry.id)) ||
        (scope_ == 3 && !grants_.contains(entry.id)) ||
        (category_ && entry.kind != kKinds[category_]) ||
        (owner_ && !std::ranges::contains(record.owners, owners_[owner_])) ||
        !record.text.contains(query))
      continue;
    if (entry.id == current_id_) position_ = static_cast<int>(matches.size());
    matches.push_back(&entry);
  }
  count_ = static_cast<int>(matches.size());
  position_ = std::clamp(position_, 0, std::max(0, count_ - 1));
  const int base = ViewStart();
  const int visible = frame_.layout.Capacity(tab_);
  const std::string selected = count_ ? matches[position_]->id : "";
  if (current_id_ != selected) {
    clicked_id_.clear();
    detail_page_ = 0;
  }
  current_id_ = selected;
  frame_.scope = kScopes[scope_];
  frame_.search = search_;
  frame_.subtitle = std::format(L"{} / {}", count_ ? position_ + 1 : 0, count_);
  frame_.kind_filter = category_ ? Kind(kKinds[category_]) : L"全部类别";
  frame_.owner_filter = owners_.empty() ? L"全部阵营" : owners_[owner_];
  frame_.detail_button.clear();
  ComposeDropdown();
  frame_.stats.clear();
  frame_.owners.clear();
  frame_.requirements.clear();
  frame_.footer = L"输入名称或 ID 搜索   ·   双击或 Enter 确认   ·   Del 清空";
  for (int i = base; i < std::min(count_, base + visible); ++i) {
    const auto& entry = *matches[i];
    ids_.push_back(entry.id);
    const bool listed = std::ranges::contains(state.catalog_unlocks, entry.id);
    const bool active = listed || grants_.contains(entry.id);
    auto label = Wide(entry.id) + L"   " + Wide(entry.name);
    const auto found = present_.find(entry.id);
    auto suffix =
        found == present_.end() ? L"" : std::format(L" ×{}", found->second);
    frame_.rows.push_back({std::move(label),
                           (listed   ? L"列表解锁"
                            : active ? L"已解锁"
                                     : Kind(entry.kind)) +
                               suffix,
                           active});
  }
  if (!count_) {
    frame_.stats = L"可点击上方筛选项更改条件";
    return;
  }
  const auto& item = *matches[position_];
  const auto found = present_.find(item.id);
  const int live = found == present_.end() ? 0 : found->second;
  const bool listed = std::ranges::contains(state.catalog_unlocks, item.id);
  frame_.action =
      (listed ? L"撤销列表解锁  ·  " : L"解锁建造  ·  ") + Wide(item.id);
  auto owners =
      (item.sides.empty() ? L"" : Wide(item.sides) + L"  ") + Wide(item.owners);
  auto prerequisites =
      item.prerequisite.empty() ? L"无" : Wide(item.prerequisite);
  const int limit = (frame_.layout.W() - 110) / 9;
  const auto owner_lines = DetailLines(owners, limit);
  const auto prerequisite_lines = DetailLines(prerequisites, limit);
  const size_t pages = std::max(owner_lines.size(), prerequisite_lines.size());
  detail_page_ %= pages;
  if (pages > 1)
    frame_.detail_button =
        std::format(L"详情 {}/{}  ›", detail_page_ + 1, pages);
  auto portion = [&](const std::vector<std::wstring>& lines) {
    return lines[detail_page_ < lines.size() ? detail_page_ : 0];
  };
  frame_.stats = std::format(
      L"{}{}   价格 {}   生命 {}   科技 {}   场上 {}",
      item.map_defined || item.map_listed ? L"地图 · " : L"", Kind(item.kind),
      item.cost, item.strength, item.tech_level, live);
  frame_.owners = L"阵营    " + portion(owner_lines);
  frame_.requirements = L"前置    " + portion(prerequisite_lines);
}

void OverlayMenu::Compose(const State& state) {
  auto& rows = frame_.rows;
  rows.clear();
  ids_.clear();
  frame_.tab = tab_;
  frame_.action.clear();
  frame_.cursor = -1;
  if (tab_ == 0) {
    count_ = static_cast<int>(std::size(kOptions));
    const int base = ViewStart();
    frame_.subtitle = L"点击整行操作，有快捷键的功能也可在面板隐藏时使用";
    frame_.footer = L"拖动标题栏移动   ·   拖右下角调整大小   ·   Tab 切页";
    for (int i = base;
         i < std::min(base + frame_.layout.Capacity(tab_), count_); ++i) {
      const auto& option = kOptions[i];
      const auto action = option.action;
      const bool toggle = action == Action::Toggle || action == Action::Production ||
                          action == Action::Harvest ||
                          action == Action::OreValue ||
                          action == Action::InstantBuild || action == Action::AutoRepair;
      const bool active = action == Action::Production ? fields_.production :
                          action == Action::Harvest ? fields_.harvest :
                          action == Action::OreValue ? fields_.ore_value :
                          action == Action::InstantBuild ? instant_build_ :
                          action == Action::AutoRepair ? fields_.auto_repair :
                          action == Action::Toggle && state.ckbox_states.at(option.label).activate;
      const bool bound = option.key && (option.action != Action::Unit || state.selection_shortcut);
      std::wstring shortcut;
      if (bound) {
        shortcut = L"Alt+";
        shortcut += static_cast<wchar_t>(option.key);
      }
      auto name = active && option.label == FnLabel::kAutoClear
          ? std::format(L"自动清场 · {} 个单位", state.clearing_count)
          : std::wstring(option.name);
      if (active && option.label == FnLabel::kBuildingSweep)
        name = std::format(L"清理敌方建筑 · {} 个单位", state.sweep_count);
      if (active && option.label == FnLabel::kTankSpin)
        name = std::format(L"坦克旋转 · {} 辆", state.spinning_count);
      if (action == Action::Text && typing_) name = L"文字  " + motto_ + L"  ▏";
      rows.push_back({std::move(name),
                      action == Action::Text && typing_ ? L"预览" :
                      action == Action::SellAI ? L"选取" :
                      action == Action::Recall && !state.aircraft_recall.available ? L"不可用" :
                      !toggle  ? L"执行"
                      : active ? L"开启"
                               : L"关闭",
                      active, shortcut});
    }
    return;
  }
  if (tab_ == 1) {
    ComposeCatalog(state);
    return;
  }
  if (tab_ == 2) {
    count_ = static_cast<int>(selection_.units.size());
    ViewStart();
    frame_.cursor = -1;
    frame_.subtitle =
        std::format(L"已选 {}   受损 {}   基础总价 {}", selection_.total,
                    selection_.damaged, selection_.total_cost);
    frame_.footer = L"点击上一个或下一个   ·   方向键和滚轮也能切换单位";
    if (preview_) {
      frame_.subtitle = L"隐身单位  ·  本机查看";
      frame_.footer = L"仅查看信息   ·   未改变游戏选区";
    }
    ComposeDropdown();
    if (!count_) return;
    const auto& unit = selection_.units[position_];
    if (WeaponUnit()) {
      const auto choice = Wide(unit.weapon_options[unit.weapon_mode]);
      frame_.action = L"武器选择  ·  " + choice.substr(0, choice.find(L" · "));
      if (unit.weapon_temporary) {
        frame_.footer = frame_.dropdown < 0
            ? L"本局仅该 AI 单位 · 关闭 Proxy 后保留 · 选自动恢复"
            : L"本局仅该 AI 单位 · 点击选用 · 选自动恢复 · Esc 取消";
      } else {
        frame_.footer = frame_.dropdown < 0
            ? L"记住同型号设置   ·   己方同型号同步"
            : L"点击选用   ·   上下键选择，回车确认   ·   Esc 取消";
      }
    }
    rows.push_back({Wide(unit.id) + L"   " + Wide(unit.name),
                    std::format(L"{} / {}", position_ + 1, count_), true});
    rows.push_back({L"当前武器", unit.weapon.empty() ? L"—" : Wide(unit.weapon),
                    !frame_.action.empty()});
    rows.push_back({L"阵营", Wide(unit.owner)});
    rows.push_back(
        {L"生命值", std::format(L"{} / {}", unit.health, unit.max_health)});
    const auto rank = unit.rank < 0    ? L"—"
                      : unit.rank == 2 ? L"精英"
                      : unit.rank == 1 ? L"老兵"
                                       : L"新兵";
    rows.push_back(
        {L"等级 / 弹药", std::format(L"{}     弹药 {}", rank,
                                     Capacity(unit.ammo, unit.max_ammo))});
    rows.push_back(
        {L"载员 / 驻军",
         std::format(L"载员 {}     驻军 {}",
                     Capacity(unit.passengers, unit.capacity),
                     Capacity(unit.garrison, unit.garrison_capacity))});
    rows.push_back({L"任务", Mission(unit.mission)});
    rows.push_back({L"位置", std::format(L"({}, {})", unit.x, unit.y)});
    rows.push_back({L"目标", Wide(unit.target)});
    rows.push_back({L"目的地", Wide(unit.destination)});
    return;
  }
  frame_.subtitle =
      std::format(L"资金 {}    发电 {}    耗电 {}", production_.money,
                  production_.power_output, production_.power_drain);
  std::vector<OverlayRow> orders;
  int projects = 0, waiting = 0;
  for (const auto& factory : production_.factories) {
    const auto* status =
        factory.done ? (factory.kind == "building" ? L"等待放置" : L"生产完成")
        : factory.id.empty() ? L"等待生产"
        : factory.manual     ? L"手动暂停"
        : factory.on_hold    ? L"资金不足"
        : factory.suspended  ? L"暂停"
                             : L"生产中";
    int queued = 0;
    for (const auto& item : factory.queue) queued += item.count;
    if (!factory.id.empty()) ++projects;
    waiting += queued;
    const auto product = factory.id.empty()
                             ? L"等待生产"
                             : Wide(factory.name) + L"  " + Wide(factory.id);
    orders.push_back(
        {Kind(factory.kind) + L"   " + product,
         std::format(L"{} {}%", status, factory.progress * 100 / 54),
         true,
         {},
         factory.progress * 100 / 54});
    int next = 1;
    for (const auto& item : factory.queue) {
      orders.push_back(
          {std::format(L"   {}. {}  {}", next, Wide(item.name), Wide(item.id)),
           std::format(L"×{}   排队共 {}", item.count, queued)});
      next += item.count;
    }
  }
  count_ = static_cast<int>(orders.size());
  position_ = std::clamp(position_, 0, std::max(count_ - 1, 0));
  const int base = ViewStart();
  rows.assign(
      orders.begin() + base,
      orders.begin() + std::min(count_, base + frame_.layout.Capacity(tab_)));
  frame_.summary =
      std::format(L"当前项目 {}    ·    排队共 {} 件", projects, waiting);
  frame_.footer =
      L"当前阵营   " + Wide(production_.owner) + L"    ·    只读监控";
}

}
