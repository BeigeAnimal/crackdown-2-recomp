// crackdown2 - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>

#include <rex/cvar.h>
#include <rex/rex_app.h>
#include <rex/ui/immediate_drawer.h>
#include <rexglue_guide/guide.h>

#include "host_tuning.h"
#include "ap/bridge.h"

REXCVAR_DECLARE(bool, input_all_pads_user0);

class Crackdown2App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Crackdown2App>(new Crackdown2App(ctx, "crackdown2",
        PPCImageConfig));
  }

  // After cvars are parsed and logging is up: pick the GPU plugin.
  void OnPostInitLogging() override { crackdown2::ApplyGpuPluginDefault(); }

  // No-argument starts: portable mode and the default game folder.
  void OnConfigurePaths(rex::PathConfig& paths) override { crackdown2::ApplyStartupDefaults(paths); }

  // Load RexLiveless Guide fonts into the ImGui atlas before it is built.
  void OnConfigureFonts(ImFontAtlas* atlas) override {
    rexglue_guide::ConfigureFonts(atlas);
  }

  // Install the RexLiveless Guide overlay on top of the app's dialogs.
  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    if (!drawer) return;
    rexglue_guide::AddCredit("Pacific City Recompiled", "Crackdown 2 Recomp");
    rexglue_guide::Config cfg;
    cfg.title_name = "Crackdown 2";
    cfg.data_dir = user_data_root() / "guide";
    cfg.app_context = &app_context();
    cfg.on_quit = [this] {
      if (window()) window()->RequestClose();
    };
    cfg.player_for_controller = [](int controller) {
      return REXCVAR_GET(input_all_pads_user0) ? 0 : controller;
    };
    cfg.create_texture = [this](uint32_t width, uint32_t height, const uint8_t* rgba) -> ImTextureID {
      FlushRetiredTextures(false);
      auto* imm = immediate_drawer();
      if (!imm || !rgba || !width || !height) return ImTextureID(0);
      auto tex = imm->CreateTexture(width, height, rex::ui::ImmediateTextureFilter::kLinear, false, rgba);
      return reinterpret_cast<ImTextureID>(tex.release());
    };
    cfg.destroy_texture = [this](ImTextureID texture) {
      if (!texture) return;
      std::lock_guard lock(retired_textures_mutex_);
      retired_textures_.emplace_back(reinterpret_cast<rex::ui::ImmediateTexture*>(texture));
      FlushRetiredTexturesLocked(false);
    };
    rexglue_guide::Install(*drawer, std::move(cfg));
  }

  // After the GPU plugin has loaded, right before the guest starts.
  void OnPreLaunchModule() override {
    crackdown2::ApplyGameDefaults();
    crackdown2::ApplyInputDefaults(runtime());
    crackdown2::DumpGuestImage(runtime());
    SetGuestFrameStats(&crackdown2::GuestFrameStats);
    crackdown2::ap::Initialize(user_data_root());
  }

  // Close button / Alt+F4: the SDK then hard-exits, so flush the frame log now.
  bool OnWindowCloseRequested() override {
    rexglue_guide::Shutdown();
    FlushRetiredTextures(true);
    crackdown2::FlushFrameLog();
    crackdown2::ap::Shutdown();
    return true;
  }

  void OnShutdown() override {
    rexglue_guide::Shutdown();
    FlushRetiredTextures(true);
  }

 private:
  void FlushRetiredTextures(bool all) {
    std::lock_guard lock(retired_textures_mutex_);
    FlushRetiredTexturesLocked(all);
  }

  // Keep a small ring of retired textures alive so frames still in flight on the
  // GPU finish sampling them before they are freed.
  void FlushRetiredTexturesLocked(bool all) {
    const size_t keep = all ? 0 : 16;
    while (retired_textures_.size() > keep) {
      retired_textures_.pop_front();
    }
  }

  std::mutex retired_textures_mutex_;
  std::deque<std::unique_ptr<rex::ui::ImmediateTexture>> retired_textures_;
};
