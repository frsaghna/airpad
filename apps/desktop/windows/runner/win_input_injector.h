#ifndef RUNNER_WIN_INPUT_INJECTOR_H_
#define RUNNER_WIN_INPUT_INJECTOR_H_

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

// Native Win32 input injector backed by SendInput.
// Translates Airpad protocol events into OS mouse, scroll, keyboard,
// Unicode text, and media key events.
class WinInputInjector {
 public:
  WinInputInjector() = default;
  ~WinInputInjector();

  WinInputInjector(const WinInputInjector&) = delete;
  WinInputInjector& operator=(const WinInputInjector&) = delete;

  void MovePointer(double dx, double dy);
  void Scroll(double dx, double dy);
  void SetButtonState(const std::string& button, bool is_down);
  void ClickButton(const std::string& button, int count);
  void HandleKey(const std::string& code,
                 const std::string& state,
                 const std::vector<std::string>& mods);
  void InsertText(const std::string& utf8_text);
  void HandleMediaAction(const std::string& action);
  void ReleaseAll();

  static std::optional<uint16_t> MapKeyCode(const std::string& code);
  static std::optional<uint16_t> MapModifierName(const std::string& name);
  static bool IsExtendedKey(uint16_t vk);

 private:
  void SendMouseFlags(uint32_t flags, int32_t dx = 0, int32_t dy = 0,
                      uint32_t mouse_data = 0);
  void SendKeyVk(uint16_t vk, bool is_down);

  bool is_left_down_ = false;
  bool is_right_down_ = false;
  bool is_middle_down_ = false;
  double accum_dx_ = 0.0;
  double accum_dy_ = 0.0;
  double scroll_accum_x_ = 0.0;
  double scroll_accum_y_ = 0.0;
  std::unordered_set<uint16_t> pressed_keys_;
};

#endif  // RUNNER_WIN_INPUT_INJECTOR_H_
