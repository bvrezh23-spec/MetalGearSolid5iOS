// Windowed macOS host for the same translated code, for testing without a phone.

#include <objc/message.h>
#include <objc/runtime.h>

#include <cstdint>
#include <string>
#include <vector>

#include <rex/app/title_app.h>

#include "generated/default/mgs5_init.h"
#include "install_content.h"
#include "renderer_options.h"

void StartInputScript();  // input_script.cpp
void ResetGameFixes();    // game_fixes.cpp

// macOS slows the timers of an app whose window is covered (App Nap): the game's sound mixer, which
// sleeps 1 ms between looks at the play position, then woke every 11 ms and fell behind. Tests run
// with the window behind others, so this asks for NSActivityUserInitiated | LatencyCritical.
static void PreventAppNap() {
  const auto cls = [](const char* name) { return reinterpret_cast<id>(objc_getClass(name)); };
  const id info = reinterpret_cast<id (*)(id, SEL)>(objc_msgSend)(
      cls("NSProcessInfo"), sel_registerName("processInfo"));
  const id reason = reinterpret_cast<id (*)(id, SEL, const char*)>(objc_msgSend)(
      cls("NSString"), sel_registerName("stringWithUTF8String:"), "game running");
  const id activity = reinterpret_cast<id (*)(id, SEL, uint64_t, id)>(objc_msgSend)(
      info, sel_registerName("beginActivityWithOptions:reason:"), 0xFF00FFFFFFULL, reason);
  reinterpret_cast<id (*)(id, SEL)>(objc_msgSend)(activity, sel_registerName("retain"));
}

class Mgs5App : public rex::app::TitleApp {
 public:
  Mgs5App() : TitleApp("mgs5", kPPCImageConfig) {
    mgs5::ConfigureShaders(std::getenv("MGS5_BACKGROUND_SHADERS") != nullptr &&
                          std::string(std::getenv("MGS5_BACKGROUND_SHADERS")) == "1");
    const char* rate = std::getenv("MGS5_FRAME_RATE");
    mgs5::SetFrameRate(rate != nullptr ? std::atoi(rate) : 30);
  }

 protected:
  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    PreventAppNap();
    mgs5::InstallDiscContent(title, root.Get());
    ResetGameFixes();
    StartInputScript();
    return TitleApp::OnTitleLaunch(title);
  }

  // Choosing Metal Gear Online ends this title to start mgo_x360.xex, which is not translated. The
  // headless runtime would otherwise wait at its exit prompt behind a still picture.
  void OnTitleExit(rex::kernel::TitleExitReason reason) override {
    REXLOG_INFO("Title ended ({}), closing the game", rex::kernel::GetTitleExitReasonName(reason));
    rex::app::RequestShutdown(0);
  }
};

int main(int argc, char** argv) {
  std::vector<std::string> settings{"--runtime.title_memory_mb=0"};
  settings.insert(settings.end(), argv + 1, argv + argc);
  Mgs5App game;
  if (game.Init(rex::CLIArgList::Parse(settings)) && game.LaunchTitle()) {
    game.Run();
  }
  return game.Shutdown();
}
