// System Settings > Config: the game's settings (rex::cvar registry), by category.
// Adapted for ReXGlue SDK v0.10.0.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <rex/cvar.h>

#include "audio.h"
#include "guide_dialog.h"

namespace rexglue_guide {

using namespace ui;
using assets::Sound;

namespace {

// Whether `category` is `parent` or inside it ("gpu/d3d12" is in "gpu").
bool Within(const std::string& category, const std::string& parent) {
  if (parent.empty()) return true;
  return category == parent ||
         (category.size() > parent.size() && category.compare(0, parent.size(), parent) == 0 &&
          category[parent.size()] == '/');
}

std::string LastPart(const std::string& path) {
  const size_t slash = path.rfind('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string CategoryOf(const rex::cvar::FlagEntry& f) {
  std::string category = f.category;
  std::replace(category.begin(), category.end(), '.', '/');
  return category;
}

bool IsNumber(rex::cvar::FlagType type) {
  using rex::cvar::FlagType;
  return type == FlagType::Int32 || type == FlagType::Int64 || type == FlagType::Uint32 ||
         type == FlagType::Uint64 || type == FlagType::Double;
}

std::string Shown(const rex::cvar::FlagEntry& f, const std::string& value) {
  using rex::cvar::FlagType;
  if (f.type == FlagType::Boolean) return value == "true" || value == "1" ? "On" : "Off";
  if (f.type == FlagType::Double) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", std::strtod(value.c_str(), nullptr));
    return buf;
  }
  if (f.type == FlagType::String && value.empty()) return "None";
  return value;
}

}  // namespace

void GuideDialog::ConfigRows(std::vector<Row>& rows, Page& page) {
  const std::string& here = page.arg;
  std::map<std::string, int> subcategories;
  std::vector<const rex::cvar::FlagEntry*> settings;
  for (const std::string& flag_name : rex::cvar::ListFlags()) {
    const rex::cvar::FlagEntry* f = rex::cvar::GetFlagInfo(flag_name);
    if (!f || f->type == rex::cvar::FlagType::Command || f->is_debug_only) continue;
    if (config_.show_setting && !config_.show_setting(f->name)) continue;
    const std::string category = CategoryOf(*f);
    if (!Within(category, here)) continue;
    if (category == here) {
      settings.push_back(f);
    } else {
      const size_t from = here.empty() ? 0 : here.size() + 1;
      const size_t slash = category.find('/', from);
      ++subcategories[category.substr(0, slash)];
    }
  }

  for (const auto& [path, count] : subcategories) {
    rows.push_back({.label = LastPart(path),
                    .detail = std::to_string(count) + (count == 1 ? " setting" : " settings"),
                    .activate = [this, path] { Push({PageKind::kConfig, LastPart(path), path}); }});
  }

  std::sort(settings.begin(), settings.end(),
            [](const auto* a, const auto* b) { return a->name < b->name; });
  std::vector<std::string> names;
  for (const rex::cvar::FlagEntry* f : settings) {
    using rex::cvar::FlagType;
    using rex::cvar::Lifecycle;
    const std::string name = f->name;
    names.push_back(name);
    const std::string value = rex::cvar::GetFlagByName(name);
    const rex::cvar::Constraints& c = f->constraints;
    Row row{.label = f->description.empty() ? name : f->description, .detail = Shown(*f, value)};
    row.sub = name;
    if (f->lifecycle == Lifecycle::kRequiresRestart) row.sub += "  -  applies after a restart";
    if (f->lifecycle == Lifecycle::kInitOnly) {
      row.sub += "  -  set at startup";
      row.disabled = true;
      rows.push_back(std::move(row));
      continue;
    }
    if (f->type == FlagType::Boolean) {
      row.activate = [this, name, value] {
        ChangeSetting(name, value == "true" || value == "1" ? "false" : "true");
      };
    } else if (!c.allowed_values.empty()) {
      row.activate = [this, name, value, allowed = c.allowed_values] {
        auto it = std::find(allowed.begin(), allowed.end(), value);
        ChangeSetting(name, it == allowed.end() || ++it == allowed.end() ? allowed.front() : *it);
      };
    } else if (IsNumber(f->type) && c.min && c.max && *c.max > *c.min) {
      const double lo = *c.min, hi = *c.max;
      const bool whole = f->type != FlagType::Double;
      row.slider = float(std::clamp((std::strtod(value.c_str(), nullptr) - lo) / (hi - lo), 0.0, 1.0));
      row.slider_step = whole && hi - lo <= 50.0 ? float(1.0 / (hi - lo)) : 0.02f;
      row.set_slider = [this, name, lo, hi, whole](float t) {
        const double v = lo + (hi - lo) * double(t);
        char buf[64];
        if (whole) std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(std::llround(v)));
        else std::snprintf(buf, sizeof(buf), "%.3f", v);
        ChangeSetting(name, buf, false);
      };
    } else {
      row.activate = [this, name, value, label = row.label] {
        OpenKeyboard({label, name, value, false, 256, [this, name](std::optional<std::string> text) {
                        if (text) ChangeSetting(name, *text);
                      }});
      };
    }
    rows.push_back(std::move(row));
  }

  if (!names.empty()) {
    rows.push_back({.label = "Reset to Defaults", .activate = [this, names] {
                      ShowMessage({"Reset to Defaults", "Put every setting on this page back to its default?",
                                   {"Reset", "Cancel"}, 0, [this, names](int i) {
                                     if (i != 0) return;
                                     for (const std::string& name : names) rex::cvar::ResetToDefault(name);
                                     SaveSettings();
                                   }});
                    }});
  }
  if (rows.empty()) rows.push_back({.label = "No settings here", .disabled = true});
}

void GuideDialog::ChangeSetting(const std::string& name, const std::string& value, bool notify) {
  if (!rex::cvar::SetFlagByName(name, value)) {
    if (notify) ShowMessage({"Config", "That value isn't allowed for " + name + ".", {"OK"}});
    return;
  }
  SaveSettings();
  const auto* found = rex::cvar::GetFlagInfo(name);
  if (notify && found && found->lifecycle == rex::cvar::Lifecycle::kRequiresRestart) {
    const std::string& help = found->description;
    ShowToast({.glyph = Glyph::kInfo, .line1 = "Restart to apply", .line2 = help.empty() ? name : help});
  }
}

void GuideDialog::SaveSettings() {
  settings_dirty_ = true;
  settings_changed_at_ = time_;
}

void GuideDialog::FlushSettings(bool now) {
  if (!settings_dirty_ || (!now && (time_ - settings_changed_at_ < 0.5f || list_.dragging_slider >= 0))) return;
  settings_dirty_ = false;
  if (config_.save_settings) {
    config_.save_settings();
  } else if (!config_.config_file.empty()) {
    rex::cvar::SaveConfig(config_.config_file);
  }
}

}  // namespace rexglue_guide
