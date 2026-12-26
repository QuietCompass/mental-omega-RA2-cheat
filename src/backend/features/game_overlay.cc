#include "backend/features/game_overlay.h"

#include <array>
#include <deque>
#include <format>
#include <utility>

#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "CCFileClass.h"
#include "MessageListClass.h"
#include "SessionClass.h"
#include <imm.h>
#include "Surface.h"
#include "Unsorted.h"
#include "WWMouseClass.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/config.h"
#include "backend/preferences.h"
#include "backend/features/instant_build.h"
#include "backend/features/auto_repair.h"
#include "backend/features/coast_deployment.h"
#include "backend/features/building_sale.h"
#include "backend/features/fake_buildings.h"
#include "backend/features/crate_display.h"
#include "backend/features/disguise_badges.h"
#include "backend/features/field_assist.h"
#include "backend/features/hidden_unit_display.h"
#include "backend/features/intent_lines.h"
#include "backend/features/battle_warning.h"
#include "backend/features/live_inspection.h"
#include "backend/features/overlay_canvas.h"
#include "backend/features/ore_display.h"
#include "backend/features/overlay_menu.h"
#include "backend/features/proxy_input.h"
#include "backend/hook/memory_api.h"
#include "backend/hook/trainer.h"
#include "base/thread.h"
#include "protocol/model.h"

namespace yrtr::backend::features {

struct GameOverlay::Impl {
  hook::MemoryAPI& memory;
  const Config& config;
  Preferences& preferences;
  HWND window = nullptr;
  PanelPlacement placement;
  Control drag = Control::None;
  int anchor_x = 0, anchor_y = 0, wheel_delta = 0;
  bool docked = false, pointer_dirty = false;
  uint32_t epoch = 0;
  bool open = false, prepared = false, drawn = false, failed = false;
  bool mouse_down = false, right_down = false, ignore_pick = false;
  bool hinted = false, toggle_down = false, unsaved_notified = false;
  OverlayMenu::Clock::time_point check_draw_at{}, toast_until_{};
  proxy::KeyRoutes keys;
  std::deque<MenuInput> inputs;
  OverlayMenu menu;
  OverlayCanvas canvas;
  IntentLines intents;
  overview::Pointer overview_pointer;
  std::optional<overview::Request> overview_request;
  FakeBuildings fake_buildings;
  CrateDisplay crates;
  arc::Display ballistics;
  ore::Hover ore_hover;
  instant::InstantBuild instant_build;
  bool instant_wanted = false;
  OverlayMenu::Clock::time_point instant_retry{};
  repair::AutoRepair auto_repair;
  disguise::Badges disguises;
  std::vector<disguise::Badge> alerts;
  FieldAssist field;
  FormationDeployment deployment;
  BuildingSale sale;
  HiddenUnitDisplay& hidden_units;
  std::optional<hidden::Pick> preview;
  OverlayMenu::Clock::time_point next_preview{};
  static inline Impl* active = nullptr;
  static constexpr UINT_PTR kSubclass = 0x4D4F;

  Impl(hook::MemoryAPI& api, const Config& cfg, HiddenUnitDisplay& units, Preferences& prefs)
      : memory(api), config(cfg), preferences(prefs), instant_build(api),
        instant_wanted(prefs.Toggle("InstantBuild", false)), hidden_units(units) {
    menu.LoadFields(preferences);
  }

  ~Impl() {
    if (active == this) {
      active = nullptr;
      if (window) RemoveWindowSubclass(window, WindowProc, kSubclass);
      memory.RestoreHook(hook::kHpGameOverlay);
    }
  }

  bool Install() {
    if (window) return true;
    HWND target = yrpp::Game::hWnd;
    if (failed || !target ||
        GetWindowThreadProcessId(target, nullptr) != GetCurrentThreadId()) {
      return false;
    }
    if (!memory.HookCall(hook::kHpGameOverlay, DrawMessagesAndOverlay) ||
        !SetWindowSubclass(target, WindowProc, kSubclass, 0)) {
      memory.RestoreHook(hook::kHpGameOverlay);
      failed = true;
      LOG_F(WARNING,
            "Game overlay unavailable: render or window binding failed");
      return false;
    }
    active = this;
    window = target;
    LOG_F(INFO, "In-game overlay ready; key={}", config.overlay_key());
    return true;
  }

  static void __fastcall DrawMessagesAndOverlay(
      const yrpp::MessageListClass* messages) {
    auto* self = active;
    const bool visible = self && IsWithinGameLoopThread() &&
                         yrpp::Game::IsActive && !messages->IsEdit &&
                         GetForegroundWindow() == self->window;
    if (visible) {
      self->intents.Draw(yrpp::DSurface::Composite, self->sale.Active() ? self->sale.Markers() : self->deployment.Markers(),
                         self->fake_buildings.Badges(), self->field.Bars(),
                         self->alerts, self->ballistics.Items());
      self->ore_hover.Draw(yrpp::DSurface::Composite);
    }
    messages->Draw();
    if (!visible || !self->prepared) return;
    self->drawn = self->canvas.Draw(yrpp::DSurface::Composite,
                                    self->placement.x, self->placement.y);
  }

  void Open() {
    if (open) return;
    open = true;
    docked = false;
    menu.Resample();
    prepared = drawn = false;
    check_draw_at = OverlayMenu::Clock::now() + std::chrono::seconds(2);
  }

  void Toast(std::wstring text, OverlayMenu::Clock::time_point now) {
    if (text.empty()) return;
    canvas.Prepare(OverlayFrame{
        .layout = placement.size, .notice = std::move(text), .toast = true});
    prepared = true;
    drawn = false;
    toast_until_ = now + std::chrono::milliseconds(2500);
    check_draw_at = now + std::chrono::seconds(2);
  }

  void CheckPreferences(bool visible) {
    if (!preferences.Unsaved()) {
      unsaved_notified = false;
      return;
    }
    if (unsaved_notified || !visible || !epoch || deployment.Active() || sale.Active()) return;
    const auto now = OverlayMenu::Clock::now();
    std::wstring notice = L"更改仅本次生效，偏好未能写入";
    if (open) {
      if (!menu.frame().notice.empty()) notice += L"  ·  " + menu.frame().notice;
      menu.Notice(std::move(notice), now);
      canvas.Prepare(menu.frame());
      prepared = true;
    } else {
      Toast(std::move(notice), now);
    }
    unsaved_notified = true;
  }

  void ClearPreview() {
    preview.reset();
    hidden_units.Previewing(false);
    menu.ClearPreview();
  }

  void Close() {
    deployment.Cancel();
    sale.Cancel();
    ClearPreview();
    hidden_units.Take();
    open = prepared = drawn = docked = pointer_dirty = false;
    drag = Control::None;
    wheel_delta = 0;
    check_draw_at = toast_until_ = {};
    inputs.clear();
    overview_pointer.held.reset();
    overview_request.reset();
    menu.CancelClick();
  }

  void Queue(MenuInput::Kind kind, int value = 0) {
    if (inputs.size() < 128) inputs.push_back({kind, value});
  }

  bool Key(UINT key, bool alt, bool repeat) {
    if (sale.Active() && key == VK_ESCAPE) {
      sale.Cancel();
      Toast(L"已取消出售 AI 建筑", OverlayMenu::Clock::now());
      return true;
    }
    if (deployment.Active() && (key == VK_ESCAPE ||
        (alt && deployment.CancelKey(key) &&
         !((GetKeyState(VK_SHIFT) | GetKeyState(VK_CONTROL)) & 0x8000)))) {
      if (!repeat) {
        Toast(deployment.CancelMessage(), OverlayMenu::Clock::now());
      }
      return true;
    }
    if (deployment.Sending() && !repeat) deployment.Cancel();
    const bool shift = GetKeyState(VK_SHIFT) & 0x8000;
    if ((GetKeyState(VK_CONTROL) | GetKeyState(VK_LWIN) |
         GetKeyState(VK_RWIN)) &
        0x8000)
      return false;
    if (alt) {
      if (shift) return false;
      auto command =
          MenuInput::AltKey(static_cast<int>(key), config.selection_shortcut());
      if (!command) return false;
      if (command->OpensPanel() && config.overlay_key().empty())
        return false;
      if (!repeat) {
        deployment.Cancel();
        sale.Cancel();
        if (command->OpensPanel()) Open();
        Queue(command->kind, command->value);
      }
      return true;
    }
    const auto toggle = config.overlay_key() == "Home" ? VK_HOME : VK_INSERT;
    if (!shift && key == static_cast<UINT>(toggle) &&
        !config.overlay_key().empty()) {
      if (!repeat && !toggle_down) {
        toggle_down = true;
        deployment.Cancel();
        sale.Cancel();
        if (open)
          Close();
        else
          Open();
      }
      return true;
    }
    if (key == VK_ESCAPE && docked) {
      Close();
      return true;
    }
    if (!open) return false;
    if (key == VK_ESCAPE) {
      if (menu.tab() == 2 && menu.frame().dropdown >= 0) {
        if (!repeat) Queue(MenuInput::Dismiss);
      } else Close();
      return true;
    }
    if (!drawn) return false;
    switch (key) {
      case VK_LEFT:
      case VK_RIGHT:
        if (!repeat) Queue(MenuInput::Navigate, key == VK_RIGHT ? 1 : -1);
        break;
      case VK_UP:
      case VK_DOWN:
        Queue(MenuInput::Move, key == VK_DOWN ? 1 : -1);
        break;
      case VK_PRIOR:
      case VK_NEXT:
        Queue(MenuInput::Page, key == VK_NEXT ? 1 : -1);
        break;
      case VK_HOME:
      case VK_END:
        if (!repeat) Queue(MenuInput::Jump, key == VK_HOME ? -1 : 1);
        break;
      case VK_RETURN:
        if (!repeat) Queue(MenuInput::Confirm);
        break;
      case VK_SPACE:
        if ((menu.tab() == 1 || menu.Typing()) && menu.frame().dropdown < 0)
          Queue(MenuInput::Type, ' ');
        else if (menu.tab() == 0 || menu.frame().dropdown >= 0) {
          if (!repeat) Queue(MenuInput::Confirm);
        } else
          return false;
        break;
      case VK_TAB:
        if (!repeat) Queue(MenuInput::Cycle, shift ? -1 : 1);
        break;
      case VK_F1:
      case VK_F2:
      case VK_F3:
      case VK_F4:
      case VK_F5:
        if (menu.tab() != 1) return false;
        if (!repeat)
          Queue(key == VK_F1   ? MenuInput::Scope
                : key == VK_F2 ? MenuInput::Category
                : key == VK_F3 ? MenuInput::Owner
                : key == VK_F4 ? MenuInput::Details
                               : MenuInput::Refresh);
        break;
      default:
        if (menu.tab() != 1 && !menu.Typing()) return false;
        if (key == VK_BACK)
          Queue(MenuInput::Erase);
        else if (key == VK_DELETE)
          Queue(MenuInput::Clear);
        else if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9'))
          Queue(MenuInput::Type, static_cast<int>(key));
        else if (key == VK_OEM_MINUS)
          Queue(MenuInput::Type, shift ? '_' : '-');
        else if (key == VK_OEM_PERIOD)
          Queue(MenuInput::Type, '.');
        else
          return false;
    }
    return true;
  }

  void FitSurface() {
    auto* surface = yrpp::DSurface::Composite.get();
    if (!surface || !surface->IsDSurface()) return;
    const int w = surface->GetWidth(), h = surface->GetHeight();
    if (w >= kMinWidth && h >= kMinHeight && w <= 16384 && h <= 16384)
      placement.Fit(w, h);
  }

  Hit At(int x, int y) const {
    const auto& l = menu.frame().layout;
    return menu.frame().Pick(l.X(x - placement.x), l.Y(y - placement.y));
  }

  void Pointer(int x, int y) {
    const auto& f = menu.frame();
    const auto& l = f.layout;
    if (drag == Control::Title) {
      placement.Move(x - anchor_x, y - anchor_y);
    } else if (drag == Control::Grip) {
      placement.Resize(
          std::min(x - anchor_x, placement.screen_w - placement.x),
          std::min(y - anchor_y, placement.screen_h - placement.y));
    } else if (drag == Control::Thumb && f.Scrolls()) {
      const auto track = l.Track(f.tab);
      const auto thumb = l.Thumb(f.tab, f.first, f.total);
      const int travel = std::max(1, track.height - thumb.height);
      const int relative = l.Y(y - placement.y) - anchor_y - track.y;
      const int index = MulDiv(std::clamp(relative, 0, travel),
                               f.total - l.Capacity(f.tab), travel);
      if (!inputs.empty() && inputs.back().kind == MenuInput::Slide)
        inputs.back().value = index;
      else if (index != f.first)
        Queue(MenuInput::Slide, index);
    }
  }

  static overview::Context OverviewState(const State& state) {
    const auto& houses = state.house_control;
    return {state.tech_epoch, houses.available ? houses.original_house_id : 0,
            houses.available ? houses.current_house_id : 0,
            state.ckbox_states.at(FnLabel::kProxyUnitControl).activate};
  }

  static OverlayBox Viewport() {
    const yrpp::RectangleStruct& v = yrpp::DSurface::ViewBounds;
    return {v.X, v.Y, v.Width, v.Height};
  }

  bool OverMenu(int x, int y) const {
    if ((!open && !docked) || !drawn) return false;
    const auto& l = menu.frame().layout;
    return OverlayBox{placement.x, placement.y, docked ? 72 : l.width,
                      docked ? kToastHeight : l.height}.Contains(x, y);
  }

  bool OverviewMouse(UINT msg, int x, int y) {
    const auto* panel = intents.Overview();
    if (overview_pointer.held) {
      if (msg == WM_LBUTTONUP) {
        if (panel && !OverMenu(x,y))
          overview_request = overview_pointer.Release(*panel, Viewport(), x, y);
        overview_pointer.held.reset();
        mouse_down = false;
        pointer_dirty = ignore_pick = true;
        return true;
      }
      if (panel && msg == WM_MOUSEMOVE) {
        overview_pointer.Move(*panel, Viewport(), x, y);
        pointer_dirty = true;
      }
      return false;
    }
    if (!panel || mouse_down || OverMenu(x,y) || !panel->Bounds(Viewport()).Contains(x,y))
      return false;
    if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK) {
      right_down = true;
      return true;
    }
    if (msg != WM_LBUTTONDOWN && msg != WM_LBUTTONDBLCLK) return false;
    if (msg == WM_LBUTTONDOWN && !overview_request)
      overview_pointer.Press(*panel, Viewport(), x, y);
    mouse_down = ignore_pick = true;
    return true;
  }

  bool Mouse(UINT msg, WPARAM wp) {
    if (msg == WM_RBUTTONUP && right_down) {
      right_down = false;
      return true;
    }
    auto* mouse = yrpp::WWMouseClass::Instance.get();
    if (mouse && open && menu.tab() == 2 && menu.frame().dropdown >= 0 &&
        (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN) &&
        !OverMenu(mouse->GetX(), mouse->GetY())) Queue(MenuInput::Dismiss);
    if (mouse && !sale.Active() && !deployment.Active() &&
        OverviewMouse(msg, mouse->GetX(), mouse->GetY())) return true;
    if (sale.Active()) {
      if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK) {
        right_down = true;
        sale.Cancel();
        Toast(L"已取消出售 AI 建筑", OverlayMenu::Clock::now());
        return true;
      }
      if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
        if (!mouse) return true;
        const int x = mouse->GetX(), y = mouse->GetY();
        const yrpp::RectangleStruct& v = yrpp::DSurface::ViewBounds;
        if (!OverlayBox{v.X,v.Y,v.Width,v.Height}.Contains(x,y)) {
          sale.Cancel();
          prepared = false;
          return false;
        }
        mouse_down = ignore_pick = true;
        sale.Press(x,y);
        return true;
      }
      if (msg == WM_LBUTTONUP && sale.Pressed()) {
        sale.Release(mouse ? mouse->GetX() : -1, mouse ? mouse->GetY() : -1);
        mouse_down = false;
        return true;
      }
    }
    if (deployment.Sending() && (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN ||
        msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDBLCLK)) deployment.Cancel();
    if (deployment.Active()) {
      if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK) {
        right_down = true;
        Toast(deployment.CancelMessage(), OverlayMenu::Clock::now());
        return true;
      }
      if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
        if (!mouse) return true;
        const int x = mouse->GetX(), y = mouse->GetY();
        const yrpp::RectangleStruct& v = yrpp::DSurface::ViewBounds;
        if (!OverlayBox{v.X, v.Y, v.Width, v.Height}.Contains(x, y)) {
          deployment.Cancel();
          return false;
        }
        mouse_down = ignore_pick = true;
        deployment.Press(x, y);
        return true;
      }
      if (msg == WM_LBUTTONUP && deployment.Dragging()) {
        deployment.Release(mouse ? mouse->GetX() : -1, mouse ? mouse->GetY() : -1);
        mouse_down = false;
        return true;
      }
    }
    if (msg == WM_RBUTTONDOWN && preview) {
      const int x = mouse ? mouse->GetX() : -1;
      const int y = mouse ? mouse->GetY() : -1;
      if (!OverlayBox{placement.x, placement.y, placement.size.width,
                      placement.size.height}.Contains(x, y)) ClearPreview();
    }
    if (msg == WM_LBUTTONUP && mouse_down) {
      if (mouse && open) Pointer(mouse->GetX(), mouse->GetY());
      mouse_down = false;
      drag = Control::None;
      return true;
    }
    if ((!open && !docked) || !drawn || !mouse) return false;
    if (msg == WM_MOUSEMOVE) {
      if (open) pointer_dirty = true;
      return false;
    }
    const int x = mouse->GetX(), y = mouse->GetY();
    const auto& f = menu.frame();
    const auto& l = f.layout;
    if (!OverMenu(x, y)) return false;
    if (msg == WM_MOUSEWHEEL) {
      if (!open) return true;
      wheel_delta += GET_WHEEL_DELTA_WPARAM(wp);
      const int steps = wheel_delta / WHEEL_DELTA;
      wheel_delta %= WHEEL_DELTA;
      if (steps) Queue(MenuInput::Wheel, -steps * (menu.tab() == 1 ? 3 : 1));
      return true;
    }
    if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK) {
      right_down = true;
      if (f.dropdown >= 0) Queue(MenuInput::Dismiss);
      return true;
    }
    if (msg != WM_LBUTTONDOWN && msg != WM_LBUTTONDBLCLK) return false;
    mouse_down = ignore_pick = true;
    if (docked) {
      Open();
      return true;
    }
    const Hit hit = At(x, y);
    if (msg == WM_LBUTTONDBLCLK &&
        !(menu.tab() == 1 && hit.kind == Control::Row)) {
      if (hit.kind == Control::Title) placement.Reset();
      return true;
    }
    switch (hit.kind) {
      case Control::Close:
        Close();
        break;
      case Control::Dock:
        Close();
        docked = true;
        break;
      case Control::Reset:
        placement.Reset();
        break;
      case Control::Smaller:
      case Control::Larger: {
        const int sign = hit.kind == Control::Larger ? 1 : -1;
        placement.Resize(l.width + sign * 100, l.height + sign * 75);
        break;
      }
      case Control::Title:
      case Control::Grip:
      case Control::Thumb:
        drag = hit.kind;
        if (drag == Control::Thumb) {
          anchor_y = l.Y(y - placement.y) - l.Thumb(f.tab, f.first, f.total).y;
        } else {
          anchor_x = x - (drag == Control::Title ? placement.x : l.width);
          anchor_y = y - (drag == Control::Title ? placement.y : l.height);
        }
        break;
      default:
        if (auto event = MenuInput::Mouse(hit, f)) {
          if ((hit.kind == Control::Row || hit.kind == Control::Action) &&
              !inputs.empty())
            break;
          Queue(event->kind, event->value);
        }
        break;
    }
    pointer_dirty = true;
    return true;
  }

  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                     UINT_PTR id, DWORD_PTR) {
    auto* self = active;
    if (!self || self->window != hwnd)
      return DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == WM_CANCELMODE || msg == WM_NCDESTROY || msg == WM_KILLFOCUS ||
        (msg == WM_ACTIVATEAPP && !wp)) {
      self->Close();
      self->keys = {};
      self->toggle_down = false;
      self->mouse_down = self->right_down = false;
      self->ignore_pick = false;
      if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, WindowProc, id);
        self->window = nullptr;
      }
    } else if ((msg == WM_KEYUP || msg == WM_SYSKEYUP) && wp < 256 &&
               self->keys.Up(static_cast<unsigned>(wp))) {
      if (wp == VK_INSERT || wp == VK_HOME) self->toggle_down = false;
      return 0;
    } else if (self->epoch && yrpp::Game::IsActive &&
               GetForegroundWindow() == hwnd &&
               !yrpp::MessageListClass::Instance->IsEdit) {
      if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && wp < 256) {
        const bool alt = (lp & (1L << 29)) != 0 || (GetKeyState(VK_MENU) & 0x8000);
        const bool repeat = (lp & (1L << 30)) != 0;
        if (self->keys.Down(static_cast<unsigned>(wp), (lp >> 16) & 0x1ff,
                            repeat, self->hidden_units.ProxyControl(),
                            [&] { return self->Key(wp, alt, repeat); }, alt))
          return 0;
      }
      if (msg == WM_IME_COMPOSITION && (lp & GCS_RESULTSTR) && self->open &&
          self->drawn && (self->menu.tab() == 1 || self->menu.Typing())) {
        if (HIMC context = ImmGetContext(hwnd)) {
          wchar_t result[96]{};
          const LONG bytes = ImmGetCompositionStringW(context, GCS_RESULTSTR,
                                                      result, sizeof(result));
          ImmReleaseContext(hwnd, context);
          for (LONG i = 0; i < bytes / 2 && i < 96; ++i)
            self->Queue(MenuInput::Type, result[i]);
          return 0;
        }
      }
      if (msg == WM_CHAR || msg == WM_SYSCHAR) {
        if (msg == WM_CHAR && self->open && self->drawn &&
            (self->menu.tab() == 1 || self->menu.Typing()) && IsWindowUnicode(hwnd) && wp >= 128 &&
            wp <= 0xffff)
          self->Queue(MenuInput::Type, static_cast<int>(wp));
        const auto key = wp >= 'a' && wp <= 'z' ? wp - 'a' + 'A' : wp;
        if (self->keys.ConsumeChar(static_cast<unsigned>(key), (lp >> 16) & 0x1ff,
                                   self->open && self->drawn,
                                   self->menu.tab() == 1 || self->menu.Typing()))
          return 0;
      }
      if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && self->Mouse(msg, wp))
        return 0;
      if (msg == WM_MOUSEMOVE) {
        if (self->mouse_down) wp &= ~static_cast<WPARAM>(MK_LBUTTON);
        if (self->right_down) wp &= ~static_cast<WPARAM>(MK_RBUTTON);
      }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
  }

  void HandleBattlefieldClick(OverlayMenu::Clock::time_point now) {
    bool inspect = false;
    if (const auto click = hidden_units.Take()) {
      ClearPreview();
      if (click->pick.epoch != epoch) return;
      if (click->result == hidden::Result::Inspect) {
        preview = click->pick;
        inspect = true;
      } else if (!open && click->result == hidden::Result::Ground) {
        Toast(std::format(L"强制攻击地面  ({}, {})", click->x, click->y), now);
      } else if (!open && click->result == hidden::Result::Rejected) {
        Toast(L"无法对该位置强制攻击", now);
      }
    }
    if (!preview || (!inspect && now < next_preview)) return;
    auto sample = ReadHiddenPreview(*preview, epoch);
    if (sample.units.empty()) return ClearPreview();
    if (inspect) {
      Open();
      hidden_units.Previewing(true);
      Queue(MenuInput::Tab, 2);
    }
    menu.PreviewHidden(std::move(sample));
    next_preview = now + std::chrono::milliseconds(100);
  }

  void SyncEpoch(const State& state) {
    if (epoch != state.tech_epoch) {
      Close();
      sale.Reset();
      keys = {};
      epoch = state.tech_epoch;
      menu.Reset(epoch);
      instant_retry = {};
    }
    const auto& house = state.house_control;
    const auto owner = house.original_house_id;
    const bool own = epoch && yrpp::Game::IsActive && house.available && owner &&
                     house.current_house_id == owner;
    if (!instant_build.Sync(own ? epoch : 0, owner) && instant_wanted && own &&
        yrpp::SessionClass::IsSingleplayer() && OverlayMenu::Clock::now() >= instant_retry) {
      const auto result = instant_build.Toggle(epoch, owner);
      if (result == instant::Result::Incompatible) {
        instant_retry = OverlayMenu::Clock::time_point::max();
        LOG_F(WARNING, "Instant build preference unavailable for this session");
      } else if (result != instant::Result::On) {
        instant_retry = OverlayMenu::Clock::now() + std::chrono::seconds(1);
      }
    }
    menu.SetInstantBuild(instant_build.enabled(), state);
  }

  void OverviewInput(hook::ITrainer& trainer, const State& state, OverlayMenu::Clock::time_point now) {
    if (overview_pointer.held) {
      const auto* layout = intents.Overview();
      auto* mouse = yrpp::WWMouseClass::Instance.get();
      if (layout && mouse) overview_pointer.Move(*layout, Viewport(), mouse->GetX(), mouse->GetY());
      else overview_pointer.held.reset();
    }
    const auto request = std::exchange(overview_request, {});
    if (!request || !inputs.empty() || sale.Active() || deployment.Active() ||
        !state.ckbox_states.at(FnLabel::kPlayerOverview).activate ||
        !request->Valid(OverviewState(state), state.house_control.houses)) return;
    const auto action = request->button.action;
    if (action == overview::Action::Toggle || action == overview::Action::Enable) {
      if (auto proxy = MenuInput::AltKey('P', config.selection_shortcut()))
        Queue(proxy->kind, proxy->value);
      return;
    }
    const bool control = action == overview::Action::Control;
    const uint32_t target = control ? request->button.house : request->state.original;
    trainer.OnHouseControlEvent(control ? target : 0);
    SyncEpoch(state);
    const auto message = state.house_control.current_house_id != target ? L"阵营切换失败" :
        control ? L"已接管阵营 · 点击「归还」或「恢复」返回" : L"已恢复原阵营";
    if (open) menu.Notice(message, now);
    else Toast(message, now);
  }

  bool Tick(hook::ITrainer& trainer, State& state) {
    SyncEpoch(state);
    sale.Poll(epoch, state.house_control.original_house_id);
    const auto toggle = config.overlay_key() == "Home" ? VK_HOME : VK_INSERT;
    if (!epoch || GetForegroundWindow() != window ||
        yrpp::MessageListClass::Instance->IsEdit) {
      toggle_down = true;
      Close();
      return false;
    }
    const auto now = OverlayMenu::Clock::now();
    if (open || docked || !hinted || !inputs.empty() || hidden_units.Pending() || overview_request)
      FitSurface();
    OverviewInput(trainer, state, now);
    if (deployment.Active()) {
      if (auto outcome = deployment.Tick(epoch, now); !outcome.empty()) Toast(outcome, now);
    }
    const bool reveal = state.ckbox_states.at(FnLabel::kHiddenUnitDisplay).activate;
    if (auto notice = sale.Tick(epoch, state.house_control.original_house_id, reveal, now);
        !notice.empty()) {
      Toast(std::move(notice), now);
    } else if (!sale.Active() && !deployment.Active() && inputs.empty()) {
      auto report = sale.TakeReport();
      if (!report.empty()) {
        if (open) menu.Notice(std::move(report), now);
        else Toast(std::move(report), now);
      }
    }
    if (sale.Active()) hidden_units.Take();
    else HandleBattlefieldClick(now);
    const bool pressed =
        !config.overlay_key().empty() && (GetAsyncKeyState(toggle) & 0x8000);
    if (pressed && !toggle_down && !(GetAsyncKeyState(VK_MENU) & 0x8000))
      Key(toggle, false, false);
    toggle_down = pressed;
    if (!hinted && !open && inputs.empty() && !config.overlay_key().empty()) {
      hinted = true;
      Toast(config.overlay_key() == "Home"
                ? L"Home 快捷键面板   ·   Alt+K 科技库"
                : L"Insert 快捷键面板   ·   Alt+K 科技库",
            now);
    }
    if (check_draw_at != OverlayMenu::Clock::time_point{} &&
        (drawn || now >= check_draw_at)) {
      if (drawn)
        LOG_F(INFO, "In-game overlay drawn; panel={}", open);
      else
        LOG_F(WARNING,
              "In-game overlay not drawn: check render path and 16-bit "
              "Composite");
      check_draw_at = {};
    }
    if (!open && inputs.empty()) {
      if (!deployment.Active() && !sale.Active() && now >= toast_until_) {
        if (docked) {
          canvas.Prepare(
              OverlayFrame{.layout = placement.size, .docked = true});
          prepared = true;
        } else
          prepared = drawn = false;
      }
      pointer_dirty = false;
      return false;
    }
    if (open) {
      if (auto* mouse = yrpp::WWMouseClass::Instance.get())
        Pointer(mouse->GetX(), mouse->GetY());
      menu.Layout(placement.size);
    }
    bool changed = false;
    const bool had_input = !inputs.empty();
    int budget = 32;
    do {
      std::optional<MenuInput> input;
      if (!inputs.empty()) {
        input = inputs.front();
        inputs.pop_front();
      }
      const auto previous = menu.Fields();
      if (menu.Update(trainer, state, input, now, open)) {
        changed = true;
        menu.SaveFields(preferences, previous);
      }
      if (menu.TakeInstantBuildRequest()) {
        const auto result = instant_build.Toggle(epoch, state.house_control.original_house_id);
        menu.SetInstantBuild(instant_build.enabled(), state);
        using enum instant::Result;
        std::wstring message = result == On ? L"瞬间建造已开启  ·  正常扣费" :
                               result == Off ? L"瞬间建造已关闭" :
                               result == NotSolo ? L"瞬间建造仅限单机战役和遭遇战" :
                               result == NotOriginal ? L"需要使用本局原始己方阵营" :
                               L"工厂指令校验失败，瞬间建造未启用";
        if (result == On || result == Off) {
          instant_wanted = result == On;
          instant_retry = {};
          preferences.SetToggle("InstantBuild", instant_wanted);
        }
        menu.Notice(std::move(message), now);
      }
      if (menu.TakeSaleRequest()) {
        Close();
        Toast(sale.Begin(epoch, state.house_control.original_house_id, reveal), now);
        return changed;
      }
      if (auto request = menu.TakeBoarding())
        menu.Notice(field.BoardSelected(*request, epoch, state.house_control.original_house_id), now);
      if (auto request = menu.TakeFormationRequest()) {
        Close();
        Toast(deployment.Begin(*request, epoch, state.house_control.original_house_id, menu.Motto()), now);
        return changed;
      }
      if (epoch != state.tech_epoch) {
        const auto notice = menu.frame().notice;
        SyncEpoch(state);
        if (epoch) Toast(notice, now);
        return changed;
      }
    } while (!inputs.empty() && --budget);
    if (preview && menu.tab() != 2) ClearPreview();
    if (open) {
      if (auto* mouse = yrpp::WWMouseClass::Instance.get())
        menu.Hover(drag == Control::None ? At(mouse->GetX(), mouse->GetY())
                                         : Hit{drag});
      canvas.Prepare(menu.frame());
      prepared = true;
    } else if (had_input) {
      Toast(menu.frame().notice, now);
    }
    pointer_dirty = false;
    return changed;
  }
};

GameOverlay::GameOverlay(hook::MemoryAPI& memory, const Config& config,
                         HiddenUnitDisplay& units, Preferences& preferences)
    : impl_(std::make_unique<Impl>(memory, config, units, preferences)) {}
GameOverlay::~GameOverlay() = default;

bool GameOverlay::Update(hook::ITrainer& trainer, State& state,
                         const warning::Monitor& warnings) {
  if (!impl_->Install()) return false;
  state.game_overlay = !impl_->config.overlay_key().empty();
  state.overlay_key = impl_->config.overlay_key();
  state.selection_shortcut = impl_->config.selection_shortcut();
  try {
    const bool changed = impl_->Tick(trainer, state);
    impl_->hidden_units.SetEpoch(state.tech_epoch);
    if (!impl_->hidden_units.enabled()) impl_->ClearPreview();
    const bool visible = yrpp::Game::IsActive &&
                         GetForegroundWindow() == impl_->window &&
                         !yrpp::MessageListClass::Instance->IsEdit;
    const bool enabled = state.ckbox_states.at(FnLabel::kEnemyIntentLines).activate;
    const bool display = state.ckbox_states.at(FnLabel::kHiddenUnitDisplay).activate;
    impl_->intents.Update(visible && enabled, state.tech_epoch);
    const bool overview_enabled = state.ckbox_states.at(FnLabel::kPlayerOverview).activate;
    impl_->intents.UpdateFunds(visible && overview_enabled, Impl::OverviewState(state),
                               impl_->overview_pointer.position);
    impl_->intents.UpdateWarnings(
        visible && state.ckbox_states.at(FnLabel::kBattleWarning).activate, warnings);
    impl_->disguises.Update(visible && impl_->hidden_units.enabled(), state.tech_epoch, display);
    impl_->fake_buildings.Update(visible && impl_->hidden_units.enabled(),
                                 state.tech_epoch, display);
    impl_->crates.Update(visible && display, state.tech_epoch, display);
    const bool aim = !impl_->open && !impl_->sale.Active() && !impl_->deployment.Active() &&
                     (GetAsyncKeyState(VK_CONTROL) & 0x8000);
    impl_->ballistics.Update(visible && display, state.tech_epoch, display, aim);
    const OverlayBox panel = impl_->open || impl_->docked
        ? OverlayBox{impl_->placement.x, impl_->placement.y,
                     impl_->docked ? 72 : impl_->placement.size.width,
                     impl_->docked ? kToastHeight : impl_->placement.size.height}
        : OverlayBox{};
    impl_->ore_hover.Update(visible && impl_->menu.Fields().ore_value, state.tech_epoch,
                           display, panel);
    auto& alerts = impl_->alerts;
    alerts.clear();
    for (auto group : {impl_->disguises.Items(), impl_->intents.Forecast(),
                       impl_->intents.Alerts(), impl_->fake_buildings.Alerts(),
                       impl_->crates.Items()})
      alerts.insert(alerts.end(), group.begin(), group.end());
    impl_->auto_repair.Update(state.tech_epoch, state.house_control.original_house_id,
        impl_->menu.Fields().auto_repair,
        state.ckbox_states.at(FnLabel::kRepairGarrisonedBuildings).activate);
    auto fields = impl_->menu.Fields();
    fields.red = display;
    auto notice = impl_->field.Update(state.tech_epoch, state.house_control.original_house_id,
        fields, visible, display);
    if (!notice.empty()) {
      const auto now = OverlayMenu::Clock::now();
      if (impl_->open) impl_->menu.Notice(std::move(notice), now);
      else if (!impl_->deployment.Active() && !impl_->sale.Active()) impl_->Toast(std::move(notice), now);
    }
    impl_->CheckPreferences(visible);
    return changed;
  } catch (const std::exception& error) {
    impl_->sale.Reset();
    impl_->field.Clear();
    impl_->intents.Clear();
    impl_->intents.UpdateWarnings(false, warnings);
    impl_->intents.UpdateFunds(false, {});
    impl_->fake_buildings.Clear();
    impl_->crates.Clear();
    impl_->ballistics.Clear();
    impl_->ore_hover.Clear();
    impl_->disguises.Clear();
    impl_->alerts.clear();
    impl_->Close();
    LOG_F(WARNING, "Game overlay closed: {}", error.what());
    return false;
  }
}

bool GameOverlay::HasInput() const {
  return !impl_->inputs.empty() || impl_->overview_request || impl_->hidden_units.Pending() ||
         impl_->deployment.Pending() || impl_->sale.Pending();
}

bool GameOverlay::WantsFrame() const {
  return HasInput() || impl_->pointer_dirty || impl_->overview_pointer.held ||
         (impl_->open && !impl_->prepared) || impl_->drag != Control::None;
}

bool GameOverlay::CapturesMouse() {
  const bool capture = impl_->mouse_down || impl_->ignore_pick || impl_->sale.Active();
  impl_->ignore_pick = false;
  return capture;
}

}
