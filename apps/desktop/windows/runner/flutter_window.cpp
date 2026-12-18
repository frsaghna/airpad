#include "flutter_window.h"

#include <flutter/standard_method_codec.h>

#include <cctype>
#include <optional>
#include <string>
#include <vector>

#include "flutter/generated_plugin_registrant.h"

namespace {

const flutter::EncodableValue* FindMapValue(const flutter::EncodableMap& map,
                                            const char* key) {
  auto it = map.find(flutter::EncodableValue(key));
  if (it == map.end()) {
    return nullptr;
  }
  return &it->second;
}

std::optional<std::string> GetString(const flutter::EncodableMap& map,
                                     const char* key) {
  const auto* val = FindMapValue(map, key);
  if (val == nullptr) {
    return std::nullopt;
  }
  if (const auto* str = std::get_if<std::string>(val)) {
    return *str;
  }
  return std::nullopt;
}

std::optional<double> GetDouble(const flutter::EncodableMap& map,
                                const char* key) {
  const auto* val = FindMapValue(map, key);
  if (val == nullptr) {
    return std::nullopt;
  }
  if (const auto* d = std::get_if<double>(val)) {
    return *d;
  }
  if (const auto* i32 = std::get_if<int32_t>(val)) {
    return static_cast<double>(*i32);
  }
  if (const auto* i64 = std::get_if<int64_t>(val)) {
    return static_cast<double>(*i64);
  }
  return std::nullopt;
}

int GetInt(const flutter::EncodableMap& map,
           const char* key,
           int default_value) {
  const auto* val = FindMapValue(map, key);
  if (val == nullptr) {
    return default_value;
  }
  if (const auto* i32 = std::get_if<int32_t>(val)) {
    return *i32;
  }
  if (const auto* i64 = std::get_if<int64_t>(val)) {
    return static_cast<int>(*i64);
  }
  if (const auto* d = std::get_if<double>(val)) {
    return static_cast<int>(*d);
  }
  return default_value;
}

std::vector<std::string> GetStringList(const flutter::EncodableMap& map,
                                       const char* key) {
  std::vector<std::string> out;
  const auto* val = FindMapValue(map, key);
  if (val == nullptr) {
    return out;
  }
  if (const auto* list = std::get_if<flutter::EncodableList>(val)) {
    out.reserve(list->size());
    for (const auto& item : *list) {
      if (const auto* s = std::get_if<std::string>(&item)) {
        out.push_back(*s);
      }
    }
  }
  return out;
}

}  // namespace

FlutterWindow::FlutterWindow(const flutter::DartProject& project)
    : project_(project) {}

FlutterWindow::~FlutterWindow() {}

bool FlutterWindow::OnCreate() {
  if (!Win32Window::OnCreate()) {
    return false;
  }

  RECT frame = GetClientArea();

  // The size here must match the window dimensions to avoid unnecessary surface
  // creation / destruction in the startup path.
  flutter_controller_ = std::make_unique<flutter::FlutterViewController>(
      frame.right - frame.left, frame.bottom - frame.top, project_);
  // Ensure that basic setup of the controller was successful.
  if (!flutter_controller_->engine() || !flutter_controller_->view()) {
    return false;
  }
  RegisterPlugins(flutter_controller_->engine());
  SetupMethodChannel();
  SetChildContent(flutter_controller_->view()->GetNativeWindow());

  flutter_controller_->engine()->SetNextFrameCallback([&]() {
    this->Show();
  });

  // Flutter can complete the first frame before the "show window" callback is
  // registered. The following call ensures a frame is pending to ensure the
  // window is shown. It is a no-op if the first frame hasn't completed yet.
  flutter_controller_->ForceRedraw();

  return true;
}

void FlutterWindow::SetupMethodChannel() {
  inject_channel_ =
      std::make_unique<flutter::MethodChannel<flutter::EncodableValue>>(
          flutter_controller_->engine()->messenger(),
          "com.airpad.desktop/inject",
          &flutter::StandardMethodCodec::GetInstance());

  inject_channel_->SetMethodCallHandler(
      [this](
          const flutter::MethodCall<flutter::EncodableValue>& call,
          std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>>
              result) {
        const std::string& method = call.method_name();
        if (method == "checkPermissions") {
          result->Success(flutter::EncodableValue(true));
        } else if (method == "injectEvent") {
          if (const auto* event_map =
                  std::get_if<flutter::EncodableMap>(call.arguments())) {
            HandleInjectEvent(*event_map);
            result->Success(flutter::EncodableValue(true));
          } else {
            result->Error("INVALID_ARGS", "Expected event map");
          }
        } else if (method == "releaseAll") {
          injector_.ReleaseAll();
          result->Success(flutter::EncodableValue(true));
        } else if (method == "startDragging") {
          HWND hwnd = GetHandle();
          if (hwnd != nullptr) {
            ReleaseCapture();
            SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
          }
          result->Success(flutter::EncodableValue(true));
        } else if (method == "minimizeWindow") {
          HWND hwnd = GetHandle();
          if (hwnd != nullptr) {
            ShowWindow(hwnd, SW_MINIMIZE);
          }
          result->Success(flutter::EncodableValue(true));
        } else {
          result->NotImplemented();
        }
      });
}

void FlutterWindow::HandleInjectEvent(const flutter::EncodableMap& event_data) {
  const auto type_opt = GetString(event_data, "type");
  if (!type_opt.has_value()) {
    return;
  }
  const std::string& type = *type_opt;

  if (type == "move") {
    const auto dx = GetDouble(event_data, "dx");
    const auto dy = GetDouble(event_data, "dy");
    if (dx.has_value() && dy.has_value()) {
      injector_.MovePointer(*dx, *dy);
    }
  } else if (type == "scroll") {
    const auto dx = GetDouble(event_data, "dx");
    const auto dy = GetDouble(event_data, "dy");
    if (dx.has_value() && dy.has_value()) {
      injector_.Scroll(*dx, *dy);
    }
  } else if (type == "button") {
    const auto button = GetString(event_data, "button");
    const auto state = GetString(event_data, "state");
    if (button.has_value() && state.has_value()) {
      std::string lower_state = *state;
      for (char& ch : lower_state) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      }
      injector_.SetButtonState(*button, lower_state == "down");
    }
  } else if (type == "click") {
    const auto button = GetString(event_data, "button");
    if (button.has_value()) {
      const int count = GetInt(event_data, "count", 1);
      injector_.ClickButton(*button, count);
    }
  } else if (type == "key") {
    const auto code = GetString(event_data, "code");
    const auto state = GetString(event_data, "state");
    if (code.has_value() && state.has_value()) {
      const auto mods = GetStringList(event_data, "mods");
      injector_.HandleKey(*code, *state, mods);
    }
  } else if (type == "text") {
    const auto value = GetString(event_data, "value");
    if (value.has_value()) {
      injector_.InsertText(*value);
    }
  } else if (type == "media") {
    const auto action = GetString(event_data, "action");
    if (action.has_value()) {
      injector_.HandleMediaAction(*action);
    }
  }
}

void FlutterWindow::OnDestroy() {
  injector_.ReleaseAll();
  inject_channel_.reset();
  if (flutter_controller_) {
    flutter_controller_ = nullptr;
  }

  Win32Window::OnDestroy();
}

LRESULT
FlutterWindow::MessageHandler(HWND hwnd,
                              UINT const message,
                              WPARAM const wparam,
                              LPARAM const lparam) noexcept {
  // Give Flutter, including plugins, an opportunity to handle window messages.
  if (flutter_controller_) {
    std::optional<LRESULT> result =
        flutter_controller_->HandleTopLevelWindowProc(hwnd, message, wparam,
                                                      lparam);
    if (result) {
      return *result;
    }
  }

  switch (message) {
    case WM_FONTCHANGE:
      flutter_controller_->engine()->ReloadSystemFonts();
      break;
  }

  return Win32Window::MessageHandler(hwnd, message, wparam, lparam);
}
