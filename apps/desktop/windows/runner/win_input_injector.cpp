#include "win_input_injector.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string_view>

namespace {

std::string ToLowerAscii(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  for (char ch : input) {
    out.push_back(
        static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  }
  return out;
}

INPUT MakeKeyInput(uint16_t vk, bool is_down) {
  INPUT input{};
  input.type = INPUT_KEYBOARD;
  input.ki.wVk = vk;
  input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
  DWORD flags = 0;
  if (WinInputInjector::IsExtendedKey(vk)) {
    flags |= KEYEVENTF_EXTENDEDKEY;
  }
  if (!is_down) {
    flags |= KEYEVENTF_KEYUP;
  }
  input.ki.dwFlags = flags;
  return input;
}

INPUT MakeUnicodeInput(WORD utf16_unit, bool is_down) {
  INPUT input{};
  input.type = INPUT_KEYBOARD;
  input.ki.wVk = 0;
  input.ki.wScan = utf16_unit;
  input.ki.dwFlags =
      KEYEVENTF_UNICODE | (is_down ? 0 : KEYEVENTF_KEYUP);
  return input;
}

}  // namespace

WinInputInjector::~WinInputInjector() {
  ReleaseAll();
}

void WinInputInjector::SendMouseFlags(uint32_t flags,
                                      int32_t dx,
                                      int32_t dy,
                                      uint32_t mouse_data) {
  INPUT input{};
  input.type = INPUT_MOUSE;
  input.mi.dx = static_cast<LONG>(dx);
  input.mi.dy = static_cast<LONG>(dy);
  input.mi.mouseData = static_cast<DWORD>(mouse_data);
  input.mi.dwFlags = static_cast<DWORD>(flags);
  SendInput(1, &input, sizeof(INPUT));
}

void WinInputInjector::SendKeyVk(uint16_t vk, bool is_down) {
  INPUT input = MakeKeyInput(vk, is_down);
  SendInput(1, &input, sizeof(INPUT));
}

void WinInputInjector::MovePointer(double dx, double dy) {
  accum_dx_ += dx;
  accum_dy_ += dy;

  const double ix = std::trunc(accum_dx_);
  const double iy = std::trunc(accum_dy_);
  accum_dx_ -= ix;
  accum_dy_ -= iy;

  const auto move_x = static_cast<int32_t>(ix);
  const auto move_y = static_cast<int32_t>(iy);
  if (move_x != 0 || move_y != 0) {
    SendMouseFlags(MOUSEEVENTF_MOVE, move_x, move_y, 0);
  }
}

void WinInputInjector::Scroll(double dx, double dy) {
  // Match Linux uinput scaling: 10 logical pixels == 1 wheel notch (WHEEL_DELTA = 120).
  constexpr double kScale = static_cast<double>(WHEEL_DELTA) / 10.0;
  constexpr int32_t kMaxWheelStep = 10 * WHEEL_DELTA;

  scroll_accum_x_ += dx * kScale;
  scroll_accum_y_ += dy * kScale;

  const double ix = std::trunc(scroll_accum_x_);
  const double iy = std::trunc(scroll_accum_y_);
  scroll_accum_x_ -= ix;
  scroll_accum_y_ -= iy;

  const int32_t wx = std::clamp(static_cast<int32_t>(ix), -kMaxWheelStep, kMaxWheelStep);
  const int32_t wy = std::clamp(static_cast<int32_t>(iy), -kMaxWheelStep, kMaxWheelStep);

  if (wx != 0) {
    SendMouseFlags(MOUSEEVENTF_HWHEEL, 0, 0, static_cast<uint32_t>(wx));
  }
  if (wy != 0) {
    SendMouseFlags(MOUSEEVENTF_WHEEL, 0, 0, static_cast<uint32_t>(wy));
  }
}

void WinInputInjector::SetButtonState(const std::string& button, bool is_down) {
  const std::string lower = ToLowerAscii(button);
  uint32_t flag = 0;

  if (lower == "left") {
    is_left_down_ = is_down;
    flag = is_down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
  } else if (lower == "right") {
    is_right_down_ = is_down;
    flag = is_down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
  } else if (lower == "middle") {
    is_middle_down_ = is_down;
    flag = is_down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
  } else {
    return;
  }

  SendMouseFlags(flag);
}

void WinInputInjector::ClickButton(const std::string& button, int count) {
  const std::string lower = ToLowerAscii(button);
  uint32_t down_flag = 0;
  uint32_t up_flag = 0;

  if (lower == "left") {
    down_flag = MOUSEEVENTF_LEFTDOWN;
    up_flag = MOUSEEVENTF_LEFTUP;
  } else if (lower == "right") {
    down_flag = MOUSEEVENTF_RIGHTDOWN;
    up_flag = MOUSEEVENTF_RIGHTUP;
  } else if (lower == "middle") {
    down_flag = MOUSEEVENTF_MIDDLEDOWN;
    up_flag = MOUSEEVENTF_MIDDLEUP;
  } else {
    return;
  }

  const int repeat = std::clamp(count, 1, 5);
  std::vector<INPUT> inputs;
  inputs.reserve(static_cast<size_t>(repeat) * 2);

  for (int i = 0; i < repeat; ++i) {
    INPUT down{};
    down.type = INPUT_MOUSE;
    down.mi.dwFlags = down_flag;
    inputs.push_back(down);

    INPUT up{};
    up.type = INPUT_MOUSE;
    up.mi.dwFlags = up_flag;
    inputs.push_back(up);
  }

  SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

void WinInputInjector::HandleKey(const std::string& code,
                                 const std::string& state,
                                 const std::vector<std::string>& mods) {
  const auto vk_opt = MapKeyCode(code);
  if (!vk_opt.has_value()) {
    return;
  }
  const uint16_t vk = *vk_opt;
  const std::string lower_state = ToLowerAscii(state);

  if (lower_state == "press" || lower_state == "click") {
    std::vector<uint16_t> temp_mods;
    std::vector<INPUT> batch;

    for (const auto& mod : mods) {
      const auto mod_vk = MapModifierName(mod);
      if (mod_vk.has_value() && pressed_keys_.find(*mod_vk) == pressed_keys_.end()) {
        if (std::find(temp_mods.begin(), temp_mods.end(), *mod_vk) == temp_mods.end()) {
          temp_mods.push_back(*mod_vk);
          batch.push_back(MakeKeyInput(*mod_vk, true));
        }
      }
    }

    batch.push_back(MakeKeyInput(vk, true));
    batch.push_back(MakeKeyInput(vk, false));

    for (auto it = temp_mods.rbegin(); it != temp_mods.rend(); ++it) {
      batch.push_back(MakeKeyInput(*it, false));
    }

    SendInput(static_cast<UINT>(batch.size()), batch.data(), sizeof(INPUT));
  } else if (lower_state == "down") {
    for (const auto& mod : mods) {
      const auto mod_vk = MapModifierName(mod);
      if (mod_vk.has_value() && pressed_keys_.insert(*mod_vk).second) {
        SendKeyVk(*mod_vk, true);
      }
    }
    pressed_keys_.insert(vk);
    SendKeyVk(vk, true);
  } else if (lower_state == "up") {
    pressed_keys_.erase(vk);
    SendKeyVk(vk, false);

    for (const auto& mod : mods) {
      const auto mod_vk = MapModifierName(mod);
      if (mod_vk.has_value() && pressed_keys_.erase(*mod_vk) > 0) {
        SendKeyVk(*mod_vk, false);
      }
    }
  }
}

void WinInputInjector::InsertText(const std::string& utf8_text) {
  if (utf8_text.empty()) {
    return;
  }

  const int wide_len = MultiByteToWideChar(
      CP_UTF8, 0, utf8_text.data(), static_cast<int>(utf8_text.size()),
      nullptr, 0);
  if (wide_len <= 0) {
    return;
  }

  std::wstring utf16(static_cast<size_t>(wide_len), L'\0');
  MultiByteToWideChar(
      CP_UTF8, 0, utf8_text.data(), static_cast<int>(utf8_text.size()),
      utf16.data(), wide_len);

  std::vector<INPUT> inputs;
  inputs.reserve(utf16.size() * 2);

  for (size_t i = 0; i < utf16.size(); ++i) {
    const wchar_t ch = utf16[i];
    if (ch == L'\r') {
      if (i + 1 < utf16.size() && utf16[i + 1] == L'\n') {
        continue;
      }
      inputs.push_back(MakeKeyInput(VK_RETURN, true));
      inputs.push_back(MakeKeyInput(VK_RETURN, false));
    } else if (ch == L'\n') {
      inputs.push_back(MakeKeyInput(VK_RETURN, true));
      inputs.push_back(MakeKeyInput(VK_RETURN, false));
    } else if (ch == L'\t') {
      inputs.push_back(MakeKeyInput(VK_TAB, true));
      inputs.push_back(MakeKeyInput(VK_TAB, false));
    } else {
      const WORD unit = static_cast<WORD>(ch);
      inputs.push_back(MakeUnicodeInput(unit, true));
      inputs.push_back(MakeUnicodeInput(unit, false));
    }
  }

  if (!inputs.empty()) {
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
  }
}

void WinInputInjector::HandleMediaAction(const std::string& action) {
  const std::string lower = ToLowerAscii(action);
  uint16_t vk = 0;

  if (lower == "play_pause") {
    vk = VK_MEDIA_PLAY_PAUSE;
  } else if (lower == "next_track") {
    vk = VK_MEDIA_NEXT_TRACK;
  } else if (lower == "prev_track") {
    vk = VK_MEDIA_PREV_TRACK;
  } else if (lower == "volume_up") {
    vk = VK_VOLUME_UP;
  } else if (lower == "volume_down") {
    vk = VK_VOLUME_DOWN;
  } else if (lower == "volume_mute") {
    vk = VK_VOLUME_MUTE;
  } else {
    return;
  }

  INPUT inputs[2] = {MakeKeyInput(vk, true), MakeKeyInput(vk, false)};
  SendInput(2, inputs, sizeof(INPUT));
}

void WinInputInjector::ReleaseAll() {
  if (is_left_down_) {
    SendMouseFlags(MOUSEEVENTF_LEFTUP);
    is_left_down_ = false;
  }
  if (is_right_down_) {
    SendMouseFlags(MOUSEEVENTF_RIGHTUP);
    is_right_down_ = false;
  }
  if (is_middle_down_) {
    SendMouseFlags(MOUSEEVENTF_MIDDLEUP);
    is_middle_down_ = false;
  }

  if (!pressed_keys_.empty()) {
    std::vector<INPUT> inputs;
    inputs.reserve(pressed_keys_.size());
    for (uint16_t vk : pressed_keys_) {
      inputs.push_back(MakeKeyInput(vk, false));
    }
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
    pressed_keys_.clear();
  }

  accum_dx_ = 0.0;
  accum_dy_ = 0.0;
  scroll_accum_x_ = 0.0;
  scroll_accum_y_ = 0.0;
}

bool WinInputInjector::IsExtendedKey(uint16_t vk) {
  switch (vk) {
    case VK_INSERT:
    case VK_DELETE:
    case VK_HOME:
    case VK_END:
    case VK_PRIOR:
    case VK_NEXT:
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN:
    case VK_LWIN:
    case VK_RWIN:
    case VK_RCONTROL:
    case VK_RMENU:
    case VK_MEDIA_NEXT_TRACK:
    case VK_MEDIA_PREV_TRACK:
    case VK_MEDIA_PLAY_PAUSE:
    case VK_VOLUME_MUTE:
    case VK_VOLUME_DOWN:
    case VK_VOLUME_UP:
      return true;
    default:
      return false;
  }
}

std::optional<uint16_t> WinInputInjector::MapModifierName(const std::string& name) {
  const std::string lower = ToLowerAscii(name);
  if (lower == "ctrl" || lower == "control") return static_cast<uint16_t>(VK_LCONTROL);
  if (lower == "alt" || lower == "option") return static_cast<uint16_t>(VK_LMENU);
  if (lower == "shift") return static_cast<uint16_t>(VK_LSHIFT);
  if (lower == "meta" || lower == "super" || lower == "cmd" ||
      lower == "command" || lower == "win") {
    return static_cast<uint16_t>(VK_LWIN);
  }
  return std::nullopt;
}

std::optional<uint16_t> WinInputInjector::MapKeyCode(const std::string& code) {
  if (code == " ") {
    return static_cast<uint16_t>(VK_SPACE);
  }

  const std::string lower = ToLowerAscii(code);

  // Single letter ("a"-"z") or Web/DOM code ("keya"-"keyz")
  if (lower.size() == 1 && lower[0] >= 'a' && lower[0] <= 'z') {
    return static_cast<uint16_t>('A' + (lower[0] - 'a'));
  }
  if (lower.size() == 4 && lower.rfind("key", 0) == 0 &&
      lower[3] >= 'a' && lower[3] <= 'z') {
    return static_cast<uint16_t>('A' + (lower[3] - 'a'));
  }

  // Single digit ("0"-"9") or Web/DOM code ("digit0"-"digit9")
  if (lower.size() == 1 && lower[0] >= '0' && lower[0] <= '9') {
    return static_cast<uint16_t>(lower[0]);
  }
  if (lower.size() == 6 && lower.rfind("digit", 0) == 0 &&
      lower[5] >= '0' && lower[5] <= '9') {
    return static_cast<uint16_t>(lower[5]);
  }

  // Function keys F1-F12
  if (lower.size() >= 2 && lower[0] == 'f') {
    if (lower.size() == 2 && lower[1] >= '1' && lower[1] <= '9') {
      return static_cast<uint16_t>(VK_F1 + (lower[1] - '1'));
    }
    if (lower == "f10") return static_cast<uint16_t>(VK_F10);
    if (lower == "f11") return static_cast<uint16_t>(VK_F11);
    if (lower == "f12") return static_cast<uint16_t>(VK_F12);
  }

  // Special & editing keys
  if (lower == "enter" || lower == "return") return static_cast<uint16_t>(VK_RETURN);
  if (lower == "tab") return static_cast<uint16_t>(VK_TAB);
  if (lower == "space") return static_cast<uint16_t>(VK_SPACE);
  if (lower == "backspace") return static_cast<uint16_t>(VK_BACK);
  if (lower == "delete" || lower == "forwarddelete" || lower == "del") return static_cast<uint16_t>(VK_DELETE);
  if (lower == "insert") return static_cast<uint16_t>(VK_INSERT);
  if (lower == "escape" || lower == "esc") return static_cast<uint16_t>(VK_ESCAPE);
  if (lower == "capslock") return static_cast<uint16_t>(VK_CAPITAL);

  // Punctuation / OEM keys
  if (lower == "minus" || lower == "-") return static_cast<uint16_t>(VK_OEM_MINUS);
  if (lower == "equal" || lower == "=") return static_cast<uint16_t>(VK_OEM_PLUS);
  if (lower == "bracketleft" || lower == "[") return static_cast<uint16_t>(VK_OEM_4);
  if (lower == "bracketright" || lower == "]") return static_cast<uint16_t>(VK_OEM_6);
  if (lower == "backslash" || lower == "\\") return static_cast<uint16_t>(VK_OEM_5);
  if (lower == "semicolon" || lower == ";") return static_cast<uint16_t>(VK_OEM_1);
  if (lower == "quote" || lower == "'") return static_cast<uint16_t>(VK_OEM_7);
  if (lower == "backquote" || lower == "`") return static_cast<uint16_t>(VK_OEM_3);
  if (lower == "comma" || lower == ",") return static_cast<uint16_t>(VK_OEM_COMMA);
  if (lower == "period" || lower == ".") return static_cast<uint16_t>(VK_OEM_PERIOD);
  if (lower == "slash" || lower == "/") return static_cast<uint16_t>(VK_OEM_2);

  // Modifiers
  if (lower == "controlleft" || lower == "ctrl" || lower == "control") return static_cast<uint16_t>(VK_LCONTROL);
  if (lower == "controlright" || lower == "rightctrl" || lower == "rightcontrol") return static_cast<uint16_t>(VK_RCONTROL);
  if (lower == "shiftleft" || lower == "shift") return static_cast<uint16_t>(VK_LSHIFT);
  if (lower == "shiftright" || lower == "rightshift") return static_cast<uint16_t>(VK_RSHIFT);
  if (lower == "altleft" || lower == "alt" || lower == "option") return static_cast<uint16_t>(VK_LMENU);
  if (lower == "altright" || lower == "rightalt" || lower == "rightoption") return static_cast<uint16_t>(VK_RMENU);
  if (lower == "metaleft" || lower == "meta" || lower == "super" ||
      lower == "command" || lower == "cmd" || lower == "win") {
    return static_cast<uint16_t>(VK_LWIN);
  }
  if (lower == "metaright" || lower == "rightmeta" || lower == "rightsuper") {
    return static_cast<uint16_t>(VK_RWIN);
  }

  // Arrows & navigation
  if (lower == "arrowleft" || lower == "left") return static_cast<uint16_t>(VK_LEFT);
  if (lower == "arrowright" || lower == "right") return static_cast<uint16_t>(VK_RIGHT);
  if (lower == "arrowup" || lower == "up") return static_cast<uint16_t>(VK_UP);
  if (lower == "arrowdown" || lower == "down") return static_cast<uint16_t>(VK_DOWN);
  if (lower == "home") return static_cast<uint16_t>(VK_HOME);
  if (lower == "end") return static_cast<uint16_t>(VK_END);
  if (lower == "pageup") return static_cast<uint16_t>(VK_PRIOR);
  if (lower == "pagedown") return static_cast<uint16_t>(VK_NEXT);

  return std::nullopt;
}
