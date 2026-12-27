#ifndef RUNNER_SHELL_PANELS_H_
#define RUNNER_SHELL_PANELS_H_

#include <windows.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct IWICImagingFactory;

namespace shell_panels {

struct AudioDeviceInfo {
  std::wstring id;
  std::wstring name;
  bool is_default = false;
};

struct ControlCenterSnapshot {
  std::vector<AudioDeviceInfo> audio_devices;
  bool ethernet_connected = false;
  bool wifi_available = false;
  bool wifi_radio_on = false;
  bool wifi_connected = false;
  std::wstring wifi_ssid;
  int wifi_signal = 0;
  bool bluetooth_available = false;
  bool bluetooth_on = false;
  bool clash_connected = false;
  std::string clash_mode;  // "rule", "global", "direct", or ""
  bool has_battery = false;
  int battery_percent = 100;
  bool ac_online = true;
};

struct ClashHotkeyConfig {
  bool enabled = true;
  std::string rule_hotkey;    // Empty => auto-read from Clash Verge / FlClash
  std::string global_hotkey;  // Empty => auto-read from Clash Verge / FlClash
  std::string direct_hotkey;  // Empty => auto-read from Clash Verge / FlClash
  std::string cycle_hotkey;   // Empty => auto-read FlClash HotAction.mode
};

struct ClashVergeHotkeyInfo {
  bool clash_running = false;
  bool global_hotkey_enabled = false;
  bool uipi_blocked = false;
  std::string client_name;  // "Clash Verge", "FlClash", or ""
  std::string rule_hotkey;
  std::string global_hotkey;
  std::string direct_hotkey;
  std::string cycle_hotkey;
};

struct UserDisplayInfo {
  std::wstring display_name;  // Friendly account name (e.g. "HKX BPL")
  std::wstring account_name;  // SAM account name (e.g. "BT334")
  std::wstring avatar_path;   // Absolute path to the Windows account picture
};

struct ClashProxyNodeInfo {
  std::string name;
  std::string type;
  bool selected = false;
};

struct ClashProxyGroupInfo {
  std::string name;
  std::string type;
  std::string selected;
  std::vector<ClashProxyNodeInfo> nodes;
};

struct ClashTrafficInfo {
  bool available = false;
  int64_t upload_bytes = 0;
  int64_t download_bytes = 0;
  int64_t total_bytes = 0;
  int64_t expire_sec = 0;
};

struct ClashPanelSnapshot {
  bool connected = false;
  std::string client_name;  // "Clash Verge" / "FlClash" / ""
  std::string mode;         // "rule" / "global" / "direct"
  bool controller_available = false;
  bool can_switch_nodes = false;
  bool controller_configured = false;  // user saved a manual override
  std::string controller_address;      // effective endpoint, e.g. 127.0.0.1:9090
  std::string default_group;
  std::string status_message;
  std::vector<ClashProxyGroupInfo> groups;
  ClashTrafficInfo traffic;
};

// User-supplied Clash external-controller connection settings.
struct ClashControllerConfigInfo {
  std::string controller;            // saved manual address (may be empty)
  std::string secret;                // saved manual secret (may be empty)
  bool override_set = false;         // true when a manual override is saved
  std::string effective_controller;  // endpoint currently in effect
  bool auto_detected = false;        // effective endpoint came from auto-detect
  std::string auto_detected_controller;  // auto-detected endpoint ignoring override
};

// Result of saving + probing a manual controller configuration.
struct ClashControllerTestResult {
  bool saved = false;
  bool reachable = false;
  std::string version;
  std::string message;
};

struct StartMenuAppEntry {
  std::wstring id;                  // Canonical unique id (AUMID or fallback)
  std::wstring aumid;               // System.AppUserModel.ID
  std::wstring name;                // Localized display name (SIGDN_NORMALDISPLAY)
  std::string launch_type;          // "win32" | "uwp" | "msix" | "shell"
  std::wstring shortcut_path;       // BestShortcut .lnk path (if any)
  std::wstring target_path;         // TargetParsingPath / install path
  std::wstring folder_name;         // SuiteDisplayName (>=2 non-aux items only)
  std::string folder_group_key;     // "#" or "A".."Z" for folder_name (empty if none)
  std::string group_key;            // "#" or "A".."Z"
  std::wstring sort_key;            // Stable locale-collated sort key
  std::wstring search_aliases;      // Space-separated aliases (exe/lnk/folder/pinyin)
  int64_t installed_time_sec = 0;   // Unix epoch seconds for "Recently Installed"
  bool is_recently_added = false;
  bool is_system_app = false;
  bool is_auxiliary = false;
  uint64_t thumbnail_cache_id = 0;
  std::vector<uint8_t> icon_prgba;  // icon_size x icon_size premultiplied RGBA
  bool icon_reused_from_cache = false;
};

struct StartMenuCachedIcon {
  uint64_t thumbnail_cache_id = 0;
  bool has_icon = false;
  std::vector<uint8_t> prgba;
};

using StartMenuIconCache =
    std::unordered_map<std::wstring, StartMenuCachedIcon>;

struct StartMenuScanResult {
  std::wstring user_name;
  std::vector<StartMenuAppEntry> apps;
  std::vector<size_t> recent_indices;
};

ControlCenterSnapshot QueryControlCenterSnapshot(
    const ClashHotkeyConfig& clash_hotkeys);
bool SetDefaultAudioOutputDevice(const std::wstring& device_id);
bool DisconnectActiveWifi();
bool SetWifiRadioEnabled(bool enabled);
bool SetBluetoothRadioEnabled(bool enabled);
bool SetClashProxyMode(const ClashHotkeyConfig& clash_hotkeys,
                       const std::string& mode);
ClashVergeHotkeyInfo QueryClashVergeHotkeyInfo();

std::wstring QueryCurrentUserName();
UserDisplayInfo QueryCurrentUserDisplayInfo();
bool QueryWindowsUpdatePending();
bool InitiatePowerActionWithUpdates(bool restart, bool install_updates);

// Enumerates FOLDERID_AppsFolder on a dedicated STA thread (with RoInitialize
// single-threaded), resolving localized display names, Pinyin group keys,
// true install timestamps (with first-seen persistence), and alpha-safe PRGBA
// icons via IShellItemImageFactory.
StartMenuScanResult EnumerateStartMenuAppsOnSta(int icon_size,
                                                bool force_refresh,
                                                StartMenuIconCache* icon_cache);

// Extracts an alpha-safe icon for a single FOLDERID_AppsFolder item by AUMID
// (must be called on an STA thread, such as the UI thread for pinned apps).
bool ExtractAppsFolderIconPrgba(const std::wstring& aumid,
                                int icon_size,
                                IWICImagingFactory* wic,
                                std::vector<uint8_t>* out_pixels);

// Extracts an alpha-safe icon for a pinned app/shortcut WITHOUT any shortcut
// arrow / link overlay badge. Resolves .lnk targets (and custom icon locations)
// first, then uses IShellItemImageFactory with SIIGBF_ICONONLY / ExtractIconEx.
bool ExtractPinnedIconPrgba(const std::wstring& exe_path,
                            const std::wstring& aumid,
                            const std::wstring& shortcut_path,
                            int icon_size,
                            IWICImagingFactory* wic,
                            std::vector<uint8_t>* out_pixels);

// Clash Verge Rev / FlClash linked proxy panel snapshot: groups, nodes,
// selected node, mode and subscription traffic counters.
ClashPanelSnapshot QueryClashPanelSnapshot(const ClashHotkeyConfig& hotkeys);

// Switches the selected node inside a proxy group. Uses the Clash external
// controller when available and falls back to the FlClash profile database.
bool SetClashProxyNode(const std::string& group, const std::string& node);

// Reads the saved manual external-controller override and the effective
// endpoint (manual override first, then auto-detection).
ClashControllerConfigInfo QueryClashControllerConfig();

// Saves (or clears, when `clear` is true) the manual external-controller
// address/secret and probes GET /version with the provided secret.
ClashControllerTestResult SaveClashControllerConfig(
    const std::string& controller,
    const std::string& secret,
    bool clear);

}  // namespace shell_panels

#endif  // RUNNER_SHELL_PANELS_H_
