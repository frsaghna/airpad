#ifndef RUNNER_FLUTTER_WINDOW_H_
#define RUNNER_FLUTTER_WINDOW_H_

#include <flutter/encodable_value.h>
#include <flutter/flutter_view_controller.h>
#include <flutter/method_channel.h>

#include <memory>

#include "win32_window.h"
#include "win_input_injector.h"

// A window that does nothing but host a Flutter view and handle native input
// injection method calls from Dart.
class FlutterWindow : public Win32Window {
 public:
  // Creates a new FlutterWindow hosting a Flutter view running |project|.
  explicit FlutterWindow(const flutter::DartProject& project);
  virtual ~FlutterWindow();

 protected:
  // Win32Window:
  bool OnCreate() override;
  void OnDestroy() override;
  LRESULT MessageHandler(HWND window,
                         UINT const message,
                         WPARAM const wparam,
                         LPARAM const lparam) noexcept override;

 private:
  void SetupMethodChannel();
  void HandleInjectEvent(const flutter::EncodableMap& event_data);

  // The project to run.
  flutter::DartProject project_;

  // The Flutter instance hosted by this window.
  std::unique_ptr<flutter::FlutterViewController> flutter_controller_;

  // Channel for receiving input events and window commands from Dart.
  std::unique_ptr<flutter::MethodChannel<flutter::EncodableValue>>
      inject_channel_;

  // Native Win32 input injector.
  WinInputInjector injector_;
};

#endif  // RUNNER_FLUTTER_WINDOW_H_
