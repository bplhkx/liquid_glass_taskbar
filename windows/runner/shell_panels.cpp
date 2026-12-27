#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <windows.h>
#include <objbase.h>

#include "shell_panels.h"
#include "json_value.h"
#include "process_elevation.h"

#include <mmdeviceapi.h>
#include <propsys.h>
#include <propvarutil.h>
#include <reason.h>
#include <roapi.h>
#include <security.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <wincodec.h>
#include <windows.applicationmodel.h>
#include <windows.devices.radios.h>
#include <windows.foundation.collections.h>
#include <windows.globalization.collation.h>
#include <windows.management.deployment.h>
#include <winreg.h>
#include <wlanapi.h>
#include <wrl/client.h>
#include <wrl/event.h>
#include <wrl/wrappers/corewrappers.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <iterator>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace shell_panels {

namespace {

constexpr PROPERTYKEY kPkeyDeviceFriendlyName = {
    {0xa45c254e,
     0xdf1c,
     0x4efd,
     {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}},
    14};

struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8"))
    IPolicyConfig : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, void*, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR,
                                                        INT,
                                                        INT64*,
                                                        INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR,
                                                     const PROPERTYKEY&,
                                                     PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR,
                                                     const PROPERTYKEY&,
                                                     PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR wszDeviceId,
                                                       ERole eRole) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};

constexpr CLSID kClsidPolicyConfigClient = {
    0x870af99c,
    0x171d,
    0x4f9e,
    {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};

std::wstring ToLowerW(std::wstring s) {
  for (wchar_t& ch : s) {
    ch = static_cast<wchar_t>(std::towlower(ch));
  }
  return s;
}

std::wstring TrimWideLocal(std::wstring s) {
  while (!s.empty() && std::iswspace(s.front())) {
    s.erase(s.begin());
  }
  while (!s.empty() && std::iswspace(s.back())) {
    s.pop_back();
  }
  return s;
}

std::string WideToUtf8Local(const std::wstring& wide) {
  if (wide.empty()) return {};
  const int len = WideCharToMultiByte(
      CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0,
      nullptr, nullptr);
  if (len <= 0) return {};
  std::string out(static_cast<size_t>(len), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                      out.data(), len, nullptr, nullptr);
  return out;
}

std::wstring Utf8ToWideLocal(const std::string& utf8) {
  if (utf8.empty()) return {};
  const int len = MultiByteToWideChar(
      CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
  if (len <= 0) return {};
  std::wstring out(static_cast<size_t>(len), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                      out.data(), len);
  return out;
}

std::wstring ExtractFileStemW(const std::wstring& path) {
  if (path.empty()) return {};
  const size_t slash = path.find_last_of(L"\\/");
  std::wstring fname =
      (slash == std::wstring::npos) ? path : path.substr(slash + 1);
  const size_t dot = fname.find_last_of(L'.');
  if (dot != std::wstring::npos && dot > 0) {
    fname.erase(dot);
  }
  return TrimWideLocal(std::move(fname));
}

std::wstring ExtractFileExtLowerW(const std::wstring& path) {
  if (path.empty()) return {};
  const size_t slash = path.find_last_of(L"\\/");
  const size_t dot = path.find_last_of(L'.');
  if (dot == std::wstring::npos ||
      (slash != std::wstring::npos && dot < slash)) {
    return {};
  }
  return ToLowerW(path.substr(dot));
}

std::wstring ExtractFileNameLowerW(const std::wstring& path) {
  if (path.empty()) return {};
  const size_t slash = path.find_last_of(L"\\/");
  return ToLowerW((slash == std::wstring::npos) ? path : path.substr(slash + 1));
}

std::wstring ExpandEnvPathW(const std::wstring& raw) {
  if (raw.find(L'%') == std::wstring::npos) {
    return raw;
  }
  wchar_t expanded[MAX_PATH * 4] = {};
  const DWORD len =
      ExpandEnvironmentStringsW(raw.c_str(), expanded, ARRAYSIZE(expanded));
  if (len > 0 && len < ARRAYSIZE(expanded)) {
    return std::wstring(expanded);
  }
  return raw;
}

bool IsAuxiliaryWin32Shortcut(const std::wstring& display_name,
                              const std::wstring& shortcut_path,
                              const std::wstring& target_path,
                              const std::wstring& link_args) {
  const std::wstring lower_name = ToLowerW(display_name);
  const std::wstring lower_lnk_stem = ToLowerW(ExtractFileStemW(shortcut_path));

  static constexpr const wchar_t* kAuxTokens[] = {
      L"uninstall",
      L"卸载",
      L"readme",
      L"read me",
      L"help",
      L"帮助",
      L"manual",
      L"手册",
      L"license",
      L"许可",
      L"website",
      L"官网",
      L"homepage",
      L"visit ",
      L"release notes",
      L"documentation",
      L"module docs",
      L"文档",
      L"changelog",
      L"report a bug",
      L"repair",
      L"修复",
      L"updater",
      L"check for updates",
      L"追踪新版",
      L"检查更新",
      L"在线更新",
      L"自动更新",
      L"版本说明",
      L"发行说明",
      L"自述文件",
  };
  for (const wchar_t* tok : kAuxTokens) {
    if (lower_name.find(tok) != std::wstring::npos ||
        (!lower_lnk_stem.empty() &&
         lower_lnk_stem.find(tok) != std::wstring::npos)) {
      return true;
    }
  }

  const std::wstring target_ext = ExtractFileExtLowerW(target_path);
  static constexpr const wchar_t* kDocExts[] = {
      L".chm", L".txt", L".html", L".htm", L".pdf",
      L".url", L".rtf", L".md",   L".hlp",
  };
  for (const wchar_t* ext : kDocExts) {
    if (target_ext == ext) {
      return true;
    }
  }

  const std::wstring target_name = ExtractFileNameLowerW(target_path);
  if (!target_name.empty()) {
    if (target_name.find(L"unins") != std::wstring::npos ||
        target_name.find(L"uninstall") != std::wstring::npos ||
        target_name == L"hh.exe") {
      return true;
    }
    if (target_name == L"msiexec.exe") {
      const std::wstring args_lower = ToLowerW(link_args);
      if (args_lower.find(L"/x") != std::wstring::npos ||
          args_lower.find(L"-x") != std::wstring::npos) {
        return true;
      }
    }
  }
  return false;
}

int64_t FileTimeToUnixSeconds(const FILETIME& ft) {
  ULARGE_INTEGER uli{};
  uli.LowPart = ft.dwLowDateTime;
  uli.HighPart = ft.dwHighDateTime;
  constexpr uint64_t kEpochDiff100Ns = 116444736000000000ULL;
  if (uli.QuadPart <= kEpochDiff100Ns) {
    return 0;
  }
  return static_cast<int64_t>((uli.QuadPart - kEpochDiff100Ns) / 10000000ULL);
}

int64_t WinRtDateTimeToUnixSeconds(int64_t universal_time_100ns) {
  constexpr int64_t kEpochDiff100Ns = 116444736000000000LL;
  if (universal_time_100ns <= kEpochDiff100Ns) {
    return 0;
  }
  return (universal_time_100ns - kEpochDiff100Ns) / 10000000LL;
}

int64_t CurrentUnixSeconds() {
  FILETIME ft{};
  GetSystemTimeAsFileTime(&ft);
  return FileTimeToUnixSeconds(ft);
}

bool HasVisibleIconPixels(const std::vector<uint8_t>& prgba) {
  if (prgba.size() < 4u) return false;
  int visible_count = 0;
  for (size_t i = 3; i < prgba.size(); i += 4) {
    if (prgba[i] > 24) {
      if (++visible_count >= 16) {
        return true;
      }
    }
  }
  return false;
}

bool ConvertWicSourceToPrgba(IWICImagingFactory* wic,
                             IWICBitmapSource* source,
                             int target_size,
                             std::vector<uint8_t>* out_pixels) {
  if (!wic || !source || !out_pixels || target_size <= 0) {
    return false;
  }
  UINT src_w = 0;
  UINT src_h = 0;
  if (FAILED(source->GetSize(&src_w, &src_h)) || src_w == 0 || src_h == 0) {
    return false;
  }

  Microsoft::WRL::ComPtr<IWICBitmapSource> scaled_source = source;
  UINT scaled_w = src_w;
  UINT scaled_h = src_h;
  if (src_w != static_cast<UINT>(target_size) ||
      src_h != static_cast<UINT>(target_size)) {
    if (src_w == src_h) {
      scaled_w = static_cast<UINT>(target_size);
      scaled_h = static_cast<UINT>(target_size);
    } else {
      const double scale =
          std::min(static_cast<double>(target_size) / src_w,
                   static_cast<double>(target_size) / src_h);
      scaled_w = std::max<UINT>(1u, static_cast<UINT>(src_w * scale + 0.5));
      scaled_h = std::max<UINT>(1u, static_cast<UINT>(src_h * scale + 0.5));
    }
    Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(wic->CreateBitmapScaler(&scaler)) || !scaler ||
        FAILED(scaler->Initialize(source, scaled_w, scaled_h,
                                  WICBitmapInterpolationModeFant))) {
      return false;
    }
    scaled_source = scaler;
  }

  const UINT scaled_stride = scaled_w * 4u;
  const UINT scaled_bytes = scaled_stride * scaled_h;
  std::vector<uint8_t> temp_pixels(scaled_bytes, uint8_t{0});

  bool copied = false;
  Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
  if (SUCCEEDED(wic->CreateFormatConverter(&converter)) && converter &&
      SUCCEEDED(converter->Initialize(
          scaled_source.Get(), GUID_WICPixelFormat32bppPRGBA,
          WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) &&
      SUCCEEDED(converter->CopyPixels(nullptr, scaled_stride, scaled_bytes,
                                      temp_pixels.data()))) {
    copied = true;
  } else {
    Microsoft::WRL::ComPtr<IWICFormatConverter> bgra_conv;
    if (SUCCEEDED(wic->CreateFormatConverter(&bgra_conv)) && bgra_conv &&
        SUCCEEDED(bgra_conv->Initialize(
            scaled_source.Get(), GUID_WICPixelFormat32bppBGRA,
            WICBitmapDitherTypeNone, nullptr, 0.0,
            WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(bgra_conv->CopyPixels(nullptr, scaled_stride, scaled_bytes,
                                        temp_pixels.data()))) {
      const size_t count =
          static_cast<size_t>(scaled_w) * static_cast<size_t>(scaled_h);
      uint8_t* p = temp_pixels.data();
      for (size_t i = 0; i < count; ++i) {
        const uint8_t b = p[0];
        const uint8_t g = p[1];
        const uint8_t r = p[2];
        const uint8_t a = p[3];
        p[0] =
            static_cast<uint8_t>((static_cast<uint32_t>(r) * a + 127u) / 255u);
        p[1] =
            static_cast<uint8_t>((static_cast<uint32_t>(g) * a + 127u) / 255u);
        p[2] =
            static_cast<uint8_t>((static_cast<uint32_t>(b) * a + 127u) / 255u);
        p[3] = a;
        p += 4;
      }
      copied = true;
    }
  }

  if (!copied) {
    out_pixels->clear();
    return false;
  }

  if (scaled_w == static_cast<UINT>(target_size) &&
      scaled_h == static_cast<UINT>(target_size)) {
    *out_pixels = std::move(temp_pixels);
    return true;
  }

  // Center non-square bitmap inside target_size x target_size transparent canvas.
  const UINT dst_stride = static_cast<UINT>(target_size) * 4u;
  out_pixels->assign(static_cast<size_t>(dst_stride) * target_size, uint8_t{0});
  const UINT off_x = (static_cast<UINT>(target_size) - scaled_w) / 2u;
  const UINT off_y = (static_cast<UINT>(target_size) - scaled_h) / 2u;
  for (UINT y = 0; y < scaled_h; ++y) {
    const uint8_t* src_row = temp_pixels.data() + static_cast<size_t>(y) * scaled_stride;
    uint8_t* dst_row = out_pixels->data() +
                       static_cast<size_t>(off_y + y) * dst_stride +
                       static_cast<size_t>(off_x) * 4u;
    std::copy_n(src_row, scaled_stride, dst_row);
  }
  return true;
}

bool RasterizeHbitmapToPrgba(IWICImagingFactory* wic,
                             HBITMAP hbitmap,
                             int target_size,
                             std::vector<uint8_t>* out_pixels) {
  if (!wic || !hbitmap || !out_pixels || target_size <= 0) {
    return false;
  }
  BITMAP bm{};
  if (GetObjectW(hbitmap, sizeof(bm), &bm) == 0 || bm.bmWidth <= 0 ||
      bm.bmHeight <= 0) {
    return false;
  }

  // Inspect alpha channel via GetDIBits: IShellItemImageFactory returns
  // straight (non-premultiplied) 32bpp BGRA for almost all Win32/UWP/MSIX
  // items, and occasionally all-zero alpha for legacy 24bpp icons.
  // NEVER use WICBitmapUsePremultipliedAlpha here (corrupts straight alpha).
  bool has_nonzero_alpha = false;
  HDC screen_dc = GetDC(nullptr);
  if (screen_dc) {
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bm.bmWidth;
    bmi.bmiHeader.biHeight = -bm.bmHeight;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    std::vector<uint8_t> dib_bits(
        static_cast<size_t>(bm.bmWidth) * static_cast<size_t>(bm.bmHeight) * 4u,
        uint8_t{0});
    if (GetDIBits(screen_dc, hbitmap, 0, static_cast<UINT>(bm.bmHeight),
                  dib_bits.data(), &bmi, DIB_RGB_COLORS) > 0) {
      for (size_t i = 3; i < dib_bits.size(); i += 4) {
        if (dib_bits[i] != 0) {
          has_nonzero_alpha = true;
          break;
        }
      }
    }
    ReleaseDC(nullptr, screen_dc);
  }

  const WICBitmapAlphaChannelOption alpha_opt =
      has_nonzero_alpha ? WICBitmapUseAlpha : WICBitmapIgnoreAlpha;
  Microsoft::WRL::ComPtr<IWICBitmap> bitmap;
  if (FAILED(wic->CreateBitmapFromHBITMAP(hbitmap, nullptr, alpha_opt,
                                          &bitmap)) ||
      !bitmap) {
    return false;
  }
  return ConvertWicSourceToPrgba(wic, bitmap.Get(), target_size, out_pixels);
}

bool RasterizeIconOffThread(IWICImagingFactory* wic,
                            HICON hicon,
                            int target_size,
                            std::vector<uint8_t>* out_pixels) {
  if (!wic || !hicon || !out_pixels || target_size <= 0) {
    return false;
  }
  Microsoft::WRL::ComPtr<IWICBitmap> bitmap;
  if (FAILED(wic->CreateBitmapFromHICON(hicon, &bitmap)) || !bitmap) {
    return false;
  }
  return ConvertWicSourceToPrgba(wic, bitmap.Get(), target_size, out_pixels);
}

bool ExtractShellItemIconPrgba(IShellItem* item,
                               int icon_size,
                               IWICImagingFactory* wic,
                               const std::wstring& target_path,
                               const std::wstring& shortcut_path,
                               std::vector<uint8_t>* out_pixels) {
  if (!wic || !out_pixels || icon_size <= 0) {
    return false;
  }
  out_pixels->clear();

  if (item) {
    Microsoft::WRL::ComPtr<IShellItemImageFactory> img_factory;
    if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&img_factory))) &&
        img_factory) {
      const SIZE req{icon_size, icon_size};
      const SIIGBF attempts[2] = {
          static_cast<SIIGBF>(SIIGBF_BIGGERSIZEOK | SIIGBF_ICONONLY),
          SIIGBF_BIGGERSIZEOK,
      };
      for (SIIGBF flags : attempts) {
        HBITMAP hbmp = nullptr;
        if (SUCCEEDED(img_factory->GetImage(req, flags, &hbmp)) && hbmp) {
          std::vector<uint8_t> pixels;
          const bool ok =
              RasterizeHbitmapToPrgba(wic, hbmp, icon_size, &pixels);
          DeleteObject(hbmp);
          if (ok && HasVisibleIconPixels(pixels)) {
            *out_pixels = std::move(pixels);
            return true;
          }
        }
      }
    }
  }

  // Fallback to SHGetFileInfoW for any Win32 target/shortcut whose shell
  // image factory failed transiently.
  const std::wstring* sources[2] = {&target_path, &shortcut_path};
  for (const std::wstring* src : sources) {
    if (!src || src->empty()) continue;
    SHFILEINFOW sfi{};
    if (SHGetFileInfoW(src->c_str(), 0, &sfi, sizeof(sfi),
                       SHGFI_ICON | SHGFI_LARGEICON) &&
        sfi.hIcon) {
      std::vector<uint8_t> pixels;
      const bool ok =
          RasterizeIconOffThread(wic, sfi.hIcon, icon_size, &pixels);
      DestroyIcon(sfi.hIcon);
      if (ok && HasVisibleIconPixels(pixels)) {
        *out_pixels = std::move(pixels);
        return true;
      }
    }
  }
  return false;
}

bool EndsWithLnk(const std::wstring& path) {
  return path.size() >= 4 &&
         ToLowerW(path.substr(path.size() - 4)) == L".lnk";
}

// Resolves a .lnk to its best icon source file (custom icon location if set,
// otherwise the shortcut target). Falls back to |path| when resolution fails.
std::wstring ResolveShortcutIconSourcePath(const std::wstring& lnk_path) {
  if (!EndsWithLnk(lnk_path)) return lnk_path;
  IShellLinkW* link = nullptr;
  std::wstring resolved;
  if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_IShellLinkW,
                                 reinterpret_cast<void**>(&link))) &&
      link) {
    IPersistFile* pf = nullptr;
    if (SUCCEEDED(link->QueryInterface(IID_IPersistFile,
                                       reinterpret_cast<void**>(&pf))) &&
        pf) {
      if (SUCCEEDED(pf->Load(lnk_path.c_str(), STGM_READ))) {
        wchar_t icon_buf[MAX_PATH * 2] = {};
        int icon_index = 0;
        if (SUCCEEDED(link->GetIconLocation(icon_buf, ARRAYSIZE(icon_buf),
                                            &icon_index)) &&
            icon_buf[0] != L'\0') {
          wchar_t expanded[MAX_PATH * 4] = {};
          const DWORD n = ExpandEnvironmentStringsW(icon_buf, expanded,
                                                    ARRAYSIZE(expanded));
          const std::wstring icon_src =
              (n > 0 && n < ARRAYSIZE(expanded)) ? std::wstring(expanded)
                                                 : std::wstring(icon_buf);
          if (GetFileAttributesW(icon_src.c_str()) != INVALID_FILE_ATTRIBUTES) {
            resolved = icon_src;
          }
        }
        if (resolved.empty()) {
          wchar_t target_buf[MAX_PATH * 2] = {};
          if (SUCCEEDED(link->GetPath(target_buf, ARRAYSIZE(target_buf), nullptr,
                                      SLGP_RAWPATH)) &&
              target_buf[0] != L'\0') {
            wchar_t expanded[MAX_PATH * 4] = {};
            const DWORD n = ExpandEnvironmentStringsW(target_buf, expanded,
                                                      ARRAYSIZE(expanded));
            resolved = (n > 0 && n < ARRAYSIZE(expanded))
                           ? std::wstring(expanded)
                           : std::wstring(target_buf);
          }
        }
      }
      pf->Release();
    }
    link->Release();
  }
  if (resolved.empty() ||
      GetFileAttributesW(resolved.c_str()) == INVALID_FILE_ATTRIBUTES) {
    return lnk_path;
  }
  return resolved;
}

bool ExtractIconFileNoOverlayPrgba(const std::wstring& path,
                                   int icon_size,
                                   IWICImagingFactory* wic,
                                   std::vector<uint8_t>* out_pixels) {
  if (path.empty() || !wic || !out_pixels || icon_size <= 0) return false;
  if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
    return false;
  }
  out_pixels->clear();

  // 1) IShellItemImageFactory with SIIGBF_ICONONLY: the only shell API that
  // guarantees overlay-free icons and never paints the shortcut arrow badge.
  Microsoft::WRL::ComPtr<IShellItem> shell_item;
  if (SUCCEEDED(SHCreateItemFromParsingName(
          path.c_str(), nullptr, IID_PPV_ARGS(&shell_item))) &&
      shell_item) {
    std::vector<uint8_t> pixels;
    if (ExtractShellItemIconPrgba(shell_item.Get(), icon_size, wic, L"", L"",
                                  &pixels) &&
        HasVisibleIconPixels(pixels)) {
      *out_pixels = std::move(pixels);
      return true;
    }
  }

  // 2) ExtractIconExW resolves .exe/.dll/.ico resources directly (and follows
  // .lnk targets to the target icon without overlays).
  HICON large_icon = nullptr;
  if (ExtractIconExW(path.c_str(), 0, &large_icon, nullptr, 1) > 0 &&
      large_icon) {
    std::vector<uint8_t> pixels;
    const bool ok = RasterizeIconOffThread(wic, large_icon, icon_size, &pixels);
    DestroyIcon(large_icon);
    if (ok && HasVisibleIconPixels(pixels)) {
      *out_pixels = std::move(pixels);
      return true;
    }
  }

  // 3) Last resort: SHGetFileInfoW only for real files (never .lnk files, so
  // the link-arrow overlay can never sneak into a pinned icon).
  if (!EndsWithLnk(path)) {
    SHFILEINFOW sfi{};
    if (SHGetFileInfoW(path.c_str(), 0, &sfi, sizeof(sfi),
                       SHGFI_ICON | SHGFI_LARGEICON) &&
        sfi.hIcon) {
      std::vector<uint8_t> pixels;
      const bool ok = RasterizeIconOffThread(wic, sfi.hIcon, icon_size, &pixels);
      DestroyIcon(sfi.hIcon);
      if (ok && HasVisibleIconPixels(pixels)) {
        *out_pixels = std::move(pixels);
        return true;
      }
    }
  }
  return false;
}

void QueryAudioDevices(std::vector<AudioDeviceInfo>* out_devices) {
  if (!out_devices) return;
  out_devices->clear();

  Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                              CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&enumerator))) ||
      !enumerator) {
    return;
  }

  std::wstring default_id;
  Microsoft::WRL::ComPtr<IMMDevice> def_device;
  if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole,
                                                    &def_device)) &&
      def_device) {
    LPWSTR raw_id = nullptr;
    if (SUCCEEDED(def_device->GetId(&raw_id)) && raw_id) {
      default_id = raw_id;
      CoTaskMemFree(raw_id);
    }
  }

  Microsoft::WRL::ComPtr<IMMDeviceCollection> coll;
  if (FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE,
                                            &coll)) ||
      !coll) {
    return;
  }

  UINT count = 0;
  if (FAILED(coll->GetCount(&count))) {
    return;
  }

  for (UINT i = 0; i < count; ++i) {
    Microsoft::WRL::ComPtr<IMMDevice> dev;
    if (FAILED(coll->Item(i, &dev)) || !dev) continue;

    LPWSTR raw_id = nullptr;
    if (FAILED(dev->GetId(&raw_id)) || !raw_id) continue;
    std::wstring id(raw_id);
    CoTaskMemFree(raw_id);

    std::wstring friendly;
    Microsoft::WRL::ComPtr<IPropertyStore> props;
    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
      PROPVARIANT pv;
      PropVariantInit(&pv);
      if (SUCCEEDED(props->GetValue(kPkeyDeviceFriendlyName, &pv))) {
        if (pv.vt == VT_LPWSTR && pv.pwszVal) {
          friendly = pv.pwszVal;
        }
        PropVariantClear(&pv);
      }
    }
    if (friendly.empty()) {
      friendly = L"Audio Device";
    }

    AudioDeviceInfo info{};
    info.id = id;
    info.name = std::move(friendly);
    info.is_default = (!default_id.empty() && id == default_id);
    out_devices->push_back(std::move(info));
  }
}

void QueryWifiInfo(bool* out_available,
                   bool* out_connected,
                   std::wstring* out_ssid,
                   int* out_signal) {
  if (out_available) *out_available = false;
  if (out_connected) *out_connected = false;
  if (out_ssid) out_ssid->clear();
  if (out_signal) *out_signal = 0;

  DWORD negotiated = 0;
  HANDLE wlan = nullptr;
  if (WlanOpenHandle(2, nullptr, &negotiated, &wlan) != ERROR_SUCCESS ||
      !wlan) {
    return;
  }

  PWLAN_INTERFACE_INFO_LIST if_list = nullptr;
  if (WlanEnumInterfaces(wlan, nullptr, &if_list) == ERROR_SUCCESS && if_list) {
    if (if_list->dwNumberOfItems > 0 && out_available) {
      *out_available = true;
    }
    for (DWORD i = 0; i < if_list->dwNumberOfItems; ++i) {
      const WLAN_INTERFACE_INFO& info = if_list->InterfaceInfo[i];
      if (info.isState != wlan_interface_state_connected) {
        continue;
      }
      DWORD data_size = 0;
      PWLAN_CONNECTION_ATTRIBUTES conn = nullptr;
      WLAN_OPCODE_VALUE_TYPE op_type = wlan_opcode_value_type_invalid;
      if (WlanQueryInterface(wlan, &info.InterfaceGuid,
                             wlan_intf_opcode_current_connection, nullptr,
                             &data_size, reinterpret_cast<PVOID*>(&conn),
                             &op_type) == ERROR_SUCCESS &&
          conn) {
        if (out_connected) *out_connected = true;
        if (out_signal) {
          *out_signal = std::clamp<int>(
              static_cast<int>(conn->wlanAssociationAttributes.wlanSignalQuality),
              0, 100);
        }
        const DOT11_SSID& ssid = conn->wlanAssociationAttributes.dot11Ssid;
        if (ssid.uSSIDLength > 0 && out_ssid) {
          std::string raw(reinterpret_cast<const char*>(ssid.ucSSID),
                          ssid.uSSIDLength);
          int wlen = MultiByteToWideChar(CP_UTF8, 0, raw.data(),
                                         static_cast<int>(raw.size()), nullptr,
                                         0);
          if (wlen > 0) {
            std::wstring w(static_cast<size_t>(wlen), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, raw.data(),
                                static_cast<int>(raw.size()), w.data(), wlen);
            *out_ssid = std::move(w);
          }
        }
        WlanFreeMemory(conn);
        break;
      }
    }
    WlanFreeMemory(if_list);
  }
  WlanCloseHandle(wlan, nullptr);
}

struct StartMenuPropertyKeys {
  PROPERTYKEY aumid{};
  PROPERTYKEY host_env{};
  PROPERTYKEY installed_by{};
  PROPERTYKEY exclude_new_install{};
  PROPERTYKEY best_shortcut{};
  PROPERTYKEY pkg_family{};
  PROPERTYKEY pkg_install_path{};
  PROPERTYKEY suite_display_name{};
  PROPERTYKEY link_target_path{};
  PROPERTYKEY link_arguments{};
  PROPERTYKEY thumbnail_cache_id{};
};

const StartMenuPropertyKeys& GetStartMenuPropertyKeys() {
  static const StartMenuPropertyKeys keys = []() {
    auto resolve = [](const wchar_t* name, PROPERTYKEY fallback) {
      PROPERTYKEY out = fallback;
      if (FAILED(PSGetPropertyKeyFromName(name, &out))) {
        out = fallback;
      }
      return out;
    };
    constexpr GUID kFmtAum = {
        0x9F4C2855, 0x9F79, 0x4B39,
        {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}};
    constexpr GUID kFmtTile = {
        0x86D40B4D, 0x9069, 0x443C,
        {0x81, 0x9A, 0x2A, 0x54, 0x09, 0x0D, 0xCC, 0xEC}};
    constexpr GUID kFmtLinkTarget = {
        0xB9B4B3FC, 0x2B51, 0x4A42,
        {0xB5, 0xD8, 0x32, 0x41, 0x46, 0xAF, 0xCF, 0x25}};
    constexpr GUID kFmtLinkArgs = {
        0x436F2667, 0x14E2, 0x4FEB,
        {0xB3, 0x0A, 0x14, 0x6C, 0x53, 0xB5, 0xB6, 0x74}};
    constexpr GUID kFmtThumb = {
        0x446D16B1, 0x8DAD, 0x4870,
        {0xA7, 0x48, 0x40, 0x2E, 0xA4, 0x3D, 0x78, 0x8C}};

    StartMenuPropertyKeys k{};
    k.aumid = resolve(L"System.AppUserModel.ID", PROPERTYKEY{kFmtAum, 5});
    k.exclude_new_install = resolve(
        L"System.AppUserModel.ExcludeFromShowInNewInstall",
        PROPERTYKEY{kFmtAum, 8});
    k.best_shortcut =
        resolve(L"System.AppUserModel.BestShortcut", PROPERTYKEY{kFmtAum, 10});
    k.host_env = resolve(L"System.AppUserModel.HostEnvironment",
                         PROPERTYKEY{kFmtAum, 14});
    k.pkg_install_path = resolve(L"System.AppUserModel.PackageInstallPath",
                                 PROPERTYKEY{kFmtAum, 15});
    k.pkg_family = resolve(L"System.AppUserModel.PackageFamilyName",
                           PROPERTYKEY{kFmtAum, 17});
    k.installed_by =
        resolve(L"System.AppUserModel.InstalledBy", PROPERTYKEY{kFmtAum, 18});
    // Verified PID 16 for System.Tile.SuiteDisplayName (PID 15 is BadgeLogoPath).
    k.suite_display_name =
        resolve(L"System.Tile.SuiteDisplayName", PROPERTYKEY{kFmtTile, 16});
    k.link_target_path = resolve(L"System.Link.TargetParsingPath",
                                 PROPERTYKEY{kFmtLinkTarget, 2});
    k.link_arguments =
        resolve(L"System.Link.Arguments", PROPERTYKEY{kFmtLinkArgs, 100});
    k.thumbnail_cache_id =
        resolve(L"System.ThumbnailCacheId", PROPERTYKEY{kFmtThumb, 100});
    return k;
  }();
  return keys;
}

std::wstring ReadPropString(IPropertyStore* ps, const PROPERTYKEY& key) {
  if (!ps) return {};
  PROPVARIANT pv;
  PropVariantInit(&pv);
  std::wstring out;
  if (SUCCEEDED(ps->GetValue(key, &pv))) {
    if (pv.vt == VT_LPWSTR && pv.pwszVal) {
      out = pv.pwszVal;
    } else if (pv.vt == VT_BSTR && pv.bstrVal) {
      out = pv.bstrVal;
    } else if (pv.vt != VT_EMPTY && pv.vt != VT_NULL) {
      PWSTR alloc_str = nullptr;
      if (SUCCEEDED(PropVariantToStringAlloc(pv, &alloc_str)) && alloc_str) {
        out = alloc_str;
        CoTaskMemFree(alloc_str);
      }
    }
    PropVariantClear(&pv);
  }
  return out;
}

uint32_t ReadPropUInt32(IPropertyStore* ps,
                        const PROPERTYKEY& key,
                        uint32_t fallback = 0) {
  if (!ps) return fallback;
  PROPVARIANT pv;
  PropVariantInit(&pv);
  uint32_t out = fallback;
  if (SUCCEEDED(ps->GetValue(key, &pv))) {
    switch (pv.vt) {
      case VT_UI4:
        out = pv.ulVal;
        break;
      case VT_I4:
        out = pv.lVal >= 0 ? static_cast<uint32_t>(pv.lVal) : fallback;
        break;
      case VT_UI2:
        out = pv.uiVal;
        break;
      case VT_I2:
        out = pv.iVal >= 0 ? static_cast<uint32_t>(pv.iVal) : fallback;
        break;
      default:
        break;
    }
    PropVariantClear(&pv);
  }
  return out;
}

uint64_t ReadPropUInt64(IPropertyStore* ps,
                        const PROPERTYKEY& key,
                        uint64_t fallback = 0) {
  if (!ps) return fallback;
  PROPVARIANT pv;
  PropVariantInit(&pv);
  uint64_t out = fallback;
  if (SUCCEEDED(ps->GetValue(key, &pv))) {
    if (pv.vt == VT_UI8) {
      out = pv.uhVal.QuadPart;
    } else if (pv.vt == VT_I8 && pv.hVal.QuadPart >= 0) {
      out = static_cast<uint64_t>(pv.hVal.QuadPart);
    }
    PropVariantClear(&pv);
  }
  return out;
}

bool ReadPropBool(IPropertyStore* ps, const PROPERTYKEY& key) {
  if (!ps) return false;
  PROPVARIANT pv;
  PropVariantInit(&pv);
  bool out = false;
  if (SUCCEEDED(ps->GetValue(key, &pv))) {
    if (pv.vt == VT_BOOL) {
      out = (pv.boolVal != VARIANT_FALSE);
    } else if (pv.vt == VT_UI4) {
      out = (pv.ulVal != 0);
    } else if (pv.vt == VT_I4) {
      out = (pv.lVal != 0);
    }
    PropVariantClear(&pv);
  }
  return out;
}

std::wstring ReadBestShortcutPath(IPropertyStore* ps, const PROPERTYKEY& key) {
  if (!ps) return {};
  PROPVARIANT pv;
  PropVariantInit(&pv);
  std::wstring out;
  if (SUCCEEDED(ps->GetValue(key, &pv))) {
    const uint8_t* pidl_bytes = nullptr;
    size_t pidl_size = 0;
    if (pv.vt == (VT_VECTOR | VT_UI1) && pv.caub.pElems && pv.caub.cElems > 0) {
      pidl_bytes = pv.caub.pElems;
      pidl_size = pv.caub.cElems;
    } else if (pv.vt == VT_BLOB && pv.blob.pBlobData && pv.blob.cbSize > 0) {
      pidl_bytes = pv.blob.pBlobData;
      pidl_size = pv.blob.cbSize;
    }
    if (pidl_bytes && pidl_size >= sizeof(ITEMIDLIST)) {
      wchar_t path_buf[MAX_PATH * 4] = {};
      if (SHGetPathFromIDListEx(
              reinterpret_cast<PCIDLIST_ABSOLUTE>(pidl_bytes), path_buf,
              ARRAYSIZE(path_buf), GPFIDL_DEFAULT)) {
        out = path_buf;
      }
    }
    PropVariantClear(&pv);
  }
  return out;
}

struct PackagedAppMeta {
  int64_t installed_sec = 0;
  bool is_system_signature = false;
};

// Queries WinRT IPackageManager on an MTA thread (caller spawns an MTA thread
// when calling from STA).
std::unordered_map<std::wstring, PackagedAppMeta> QueryInstalledPackagesOnMta() {
  std::unordered_map<std::wstring, PackagedAppMeta> result;
  const HRESULT ro_hr = RoInitialize(RO_INIT_MULTITHREADED);
  const bool need_uninit = SUCCEEDED(ro_hr);

  using namespace ABI::Windows::ApplicationModel;
  using namespace ABI::Windows::Foundation;
  using namespace ABI::Windows::Foundation::Collections;
  using namespace ABI::Windows::Management::Deployment;

  Microsoft::WRL::ComPtr<IInspectable> insp;
  Microsoft::WRL::Wrappers::HStringReference pm_class(
      RuntimeClass_Windows_Management_Deployment_PackageManager);
  if (SUCCEEDED(RoActivateInstance(pm_class.Get(), &insp)) && insp) {
    Microsoft::WRL::ComPtr<IPackageManager> pm;
    if (SUCCEEDED(insp.As(&pm)) && pm) {
      Microsoft::WRL::ComPtr<IIterable<Package*>> iterable;
      if (SUCCEEDED(pm->FindPackagesByUserSecurityId(nullptr, &iterable)) &&
          iterable) {
        Microsoft::WRL::ComPtr<IIterator<Package*>> iter;
        if (SUCCEEDED(iterable->First(&iter)) && iter) {
          boolean has_current = FALSE;
          while (SUCCEEDED(iter->get_HasCurrent(&has_current)) && has_current) {
            Microsoft::WRL::ComPtr<IPackage> pkg;
            if (SUCCEEDED(iter->get_Current(&pkg)) && pkg) {
              boolean is_framework = FALSE;
              pkg->get_IsFramework(&is_framework);
              if (!is_framework) {
                Microsoft::WRL::ComPtr<IPackageId> pkg_id;
                if (SUCCEEDED(pkg->get_Id(&pkg_id)) && pkg_id) {
                  Microsoft::WRL::Wrappers::HString fam_hstr;
                  if (SUCCEEDED(pkg_id->get_FamilyName(
                          fam_hstr.GetAddressOf())) &&
                      fam_hstr.IsValid()) {
                    UINT32 fam_len = 0;
                    const wchar_t* fam_ptr = fam_hstr.GetRawBuffer(&fam_len);
                    if (fam_ptr && fam_len > 0) {
                      std::wstring fam_lower =
                          ToLowerW(std::wstring(fam_ptr, fam_len));
                      PackagedAppMeta meta{};
                      Microsoft::WRL::ComPtr<IPackage3> pkg3;
                      if (SUCCEEDED(pkg.As(&pkg3)) && pkg3) {
                        DateTime dt{};
                        if (SUCCEEDED(pkg3->get_InstalledDate(&dt))) {
                          meta.installed_sec =
                              WinRtDateTimeToUnixSeconds(dt.UniversalTime);
                        }
                      }
                      Microsoft::WRL::ComPtr<IPackage4> pkg4;
                      if (SUCCEEDED(pkg.As(&pkg4)) && pkg4) {
                        PackageSignatureKind sig = PackageSignatureKind_None;
                        if (SUCCEEDED(pkg4->get_SignatureKind(&sig))) {
                          meta.is_system_signature =
                              (sig == PackageSignatureKind_System);
                        }
                      }
                      auto it = result.find(fam_lower);
                      if (it == result.end()) {
                        result.emplace(std::move(fam_lower), meta);
                      } else {
                        it->second.is_system_signature =
                            it->second.is_system_signature ||
                            meta.is_system_signature;
                        if (meta.installed_sec > 0 &&
                            (it->second.installed_sec == 0 ||
                             meta.installed_sec < it->second.installed_sec)) {
                          it->second.installed_sec = meta.installed_sec;
                        }
                      }
                    }
                  }
                }
              }
            }
            boolean moved = FALSE;
            if (FAILED(iter->MoveNext(&moved)) || !moved) {
              break;
            }
          }
        }
      }
    }
  }

  if (need_uninit) {
    RoUninitialize();
  }
  return result;
}

// Loads preinstalled OS/OEM Store package family names from AppxAllUserStore
// (verified readable at Medium IL without elevation).
std::unordered_set<std::wstring> LoadPreinstalledAppxFamilies() {
  std::unordered_set<std::wstring> families;
  static constexpr const wchar_t* kSubkeys[] = {
      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Appx\\"
      L"AppxAllUserStore\\Applications",
      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Appx\\"
      L"AppxAllUserStore\\InboxApplications",
  };
  for (const wchar_t* subkey : kSubkeys) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkey, 0,
                      KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS ||
        !key) {
      continue;
    }
    DWORD idx = 0;
    wchar_t name_buf[512] = {};
    for (;;) {
      DWORD name_len = ARRAYSIZE(name_buf);
      const LSTATUS st = RegEnumKeyExW(key, idx++, name_buf, &name_len, nullptr,
                                       nullptr, nullptr, nullptr);
      if (st == ERROR_NO_MORE_ITEMS) {
        break;
      }
      if (st != ERROR_SUCCESS || name_len == 0) {
        continue;
      }
      std::wstring full_lower = ToLowerW(std::wstring(name_buf, name_len));
      families.insert(full_lower);
      const size_t first_us = full_lower.find(L'_');
      const size_t last_us = full_lower.rfind(L'_');
      if (first_us != std::wstring::npos && last_us != std::wstring::npos &&
          last_us > first_us && last_us + 1 < full_lower.size()) {
        std::wstring fam =
            full_lower.substr(0, first_us) + L"_" + full_lower.substr(last_us + 1);
        families.insert(std::move(fam));
      }
    }
    RegCloseKey(key);
  }
  return families;
}

int64_t ParseUninstallInstallDate(const std::wstring& yyyymmdd) {
  const std::wstring s = TrimWideLocal(yyyymmdd);
  if (s.size() != 8) return 0;
  for (wchar_t ch : s) {
    if (ch < L'0' || ch > L'9') return 0;
  }
  const int year = (s[0] - L'0') * 1000 + (s[1] - L'0') * 100 +
                   (s[2] - L'0') * 10 + (s[3] - L'0');
  const int month = (s[4] - L'0') * 10 + (s[5] - L'0');
  const int day = (s[6] - L'0') * 10 + (s[7] - L'0');
  if (year < 2000 || year > 2100 || month < 1 || month > 12 || day < 1 ||
      day > 31) {
    return 0;
  }
  SYSTEMTIME st{};
  st.wYear = static_cast<WORD>(year);
  st.wMonth = static_cast<WORD>(month);
  st.wDay = static_cast<WORD>(day);
  FILETIME ft{};
  if (!SystemTimeToFileTime(&st, &ft)) {
    return 0;
  }
  return FileTimeToUnixSeconds(ft);
}

std::wstring NormalizeRegPath(std::wstring raw) {
  raw = TrimWideLocal(std::move(raw));
  if (raw.size() >= 2 && raw.front() == L'"' && raw.back() == L'"') {
    raw = raw.substr(1, raw.size() - 2);
  }
  const size_t comma = raw.rfind(L',');
  if (comma != std::wstring::npos) {
    bool digits_after = (comma + 1 < raw.size());
    for (size_t i = comma + 1; i < raw.size(); ++i) {
      if (i == comma + 1 && raw[i] == L'-') continue;
      if (raw[i] < L'0' || raw[i] > L'9') {
        digits_after = false;
        break;
      }
    }
    if (digits_after) {
      raw.erase(comma);
    }
  }
  raw = TrimWideLocal(std::move(raw));
  if (raw.size() >= 2 && raw.front() == L'"' && raw.back() == L'"') {
    raw = raw.substr(1, raw.size() - 2);
  }
  while (raw.size() > 3 && (raw.back() == L'\\' || raw.back() == L'/')) {
    raw.pop_back();
  }
  return ToLowerW(ExpandEnvPathW(raw));
}

struct UninstallDateIndex {
  std::unordered_map<std::wstring, int64_t> by_name;
  std::unordered_map<std::wstring, int64_t> by_icon_path;
  std::vector<std::pair<std::wstring, int64_t>> install_locations;

  int64_t Lookup(const std::wstring& display_name,
                 const std::wstring& target_path) const {
    int64_t best = 0;
    auto consider = [&best](int64_t ts) {
      if (ts > 0 && (best == 0 || ts < best)) {
        best = ts;
      }
    };

    const std::wstring name_low = ToLowerW(display_name);
    if (!name_low.empty()) {
      auto it = by_name.find(name_low);
      if (it != by_name.end()) {
        consider(it->second);
      }
    }
    const std::wstring target_low = ToLowerW(target_path);
    if (!target_low.empty()) {
      auto it = by_icon_path.find(target_low);
      if (it != by_icon_path.end()) {
        consider(it->second);
      }
      for (const auto& loc : install_locations) {
        if (target_low.size() > loc.first.size() + 1 &&
            target_low.compare(0, loc.first.size(), loc.first) == 0 &&
            (target_low[loc.first.size()] == L'\\' ||
             target_low[loc.first.size()] == L'/')) {
          consider(loc.second);
        }
      }
    }
    return best;
  }
};

std::wstring ReadRegStringValue(HKEY key, const wchar_t* value_name) {
  DWORD type = 0;
  DWORD bytes = 0;
  if (RegQueryValueExW(key, value_name, nullptr, &type, nullptr, &bytes) !=
          ERROR_SUCCESS ||
      (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t) ||
      bytes > 4096) {
    return {};
  }
  std::wstring buf(bytes / sizeof(wchar_t), L'\0');
  if (RegQueryValueExW(key, value_name, nullptr, &type,
                       reinterpret_cast<BYTE*>(buf.data()), &bytes) !=
      ERROR_SUCCESS) {
    return {};
  }
  while (!buf.empty() && buf.back() == L'\0') {
    buf.pop_back();
  }
  return buf;
}

UninstallDateIndex LoadUninstallInstallDates() {
  UninstallDateIndex index{};
  struct RootSpec {
    HKEY root;
    const wchar_t* subkey;
    REGSAM flags;
  };
  static const RootSpec kRoots[] = {
      {HKEY_LOCAL_MACHINE,
       L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
       KEY_READ | KEY_WOW64_64KEY},
      {HKEY_LOCAL_MACHINE,
       L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
       KEY_READ | KEY_WOW64_64KEY},
      {HKEY_CURRENT_USER,
       L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", KEY_READ},
  };

  auto record_min = [](std::unordered_map<std::wstring, int64_t>* map,
                       const std::wstring& k, int64_t ts) {
    if (k.empty() || ts <= 0) return;
    auto it = map->find(k);
    if (it == map->end() || ts < it->second) {
      (*map)[k] = ts;
    }
  };

  std::unordered_map<std::wstring, int64_t> loc_map;
  for (const auto& spec : kRoots) {
    HKEY parent = nullptr;
    if (RegOpenKeyExW(spec.root, spec.subkey, 0, spec.flags, &parent) !=
            ERROR_SUCCESS ||
        !parent) {
      continue;
    }
    DWORD idx = 0;
    wchar_t child_name[256] = {};
    for (;;) {
      DWORD child_len = ARRAYSIZE(child_name);
      const LSTATUS st = RegEnumKeyExW(parent, idx++, child_name, &child_len,
                                       nullptr, nullptr, nullptr, nullptr);
      if (st == ERROR_NO_MORE_ITEMS) break;
      if (st != ERROR_SUCCESS || child_len == 0) continue;

      HKEY child = nullptr;
      if (RegOpenKeyExW(parent, child_name, 0, spec.flags, &child) !=
              ERROR_SUCCESS ||
          !child) {
        continue;
      }
      const int64_t ts =
          ParseUninstallInstallDate(ReadRegStringValue(child, L"InstallDate"));
      if (ts > 0) {
        const std::wstring disp_name =
            ToLowerW(TrimWideLocal(ReadRegStringValue(child, L"DisplayName")));
        const std::wstring disp_icon =
            NormalizeRegPath(ReadRegStringValue(child, L"DisplayIcon"));
        const std::wstring inst_loc =
            NormalizeRegPath(ReadRegStringValue(child, L"InstallLocation"));
        record_min(&index.by_name, disp_name, ts);
        record_min(&index.by_icon_path, disp_icon, ts);
        if (inst_loc.size() >= 6) {
          record_min(&loc_map, inst_loc, ts);
        }
      }
      RegCloseKey(child);
    }
    RegCloseKey(parent);
  }

  index.install_locations.reserve(loc_map.size());
  for (auto& kv : loc_map) {
    index.install_locations.emplace_back(std::move(kv.first), kv.second);
  }
  return index;
}

std::wstring GetStartAppsHistoryPath() {
  wchar_t local_app[MAX_PATH] = {};
  const DWORD len =
      GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, ARRAYSIZE(local_app));
  std::wstring dir;
  if (len > 0 && len < ARRAYSIZE(local_app)) {
    dir = std::wstring(local_app, len) + L"\\LiquidGlassTaskbar";
  } else {
    dir = L".";
  }
  CreateDirectoryW(dir.c_str(), nullptr);
  return dir + L"\\start_apps_history.json";
}

bool LoadStartAppsHistory(std::unordered_map<std::wstring, int64_t>* out_map) {
  if (!out_map) return false;
  out_map->clear();
  const std::wstring path = GetStartAppsHistoryPath();
  HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                            nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 ||
      size.QuadPart > 2 * 1024 * 1024) {
    CloseHandle(file);
    return true;
  }
  std::string content(static_cast<size_t>(size.QuadPart), '\0');
  DWORD read_bytes = 0;
  const BOOL ok = ReadFile(file, content.data(),
                           static_cast<DWORD>(content.size()), &read_bytes,
                           nullptr);
  CloseHandle(file);
  if (!ok) {
    return true;
  }
  content.resize(read_bytes);

  lg_json::Value root;
  if (!lg_json::Parse(content, &root) || !root.IsObject()) {
    return true;
  }
  for (const auto& member : root.AsObject()) {
    if (member.value.IsNumber()) {
      const int64_t ts = static_cast<int64_t>(member.value.AsNumber(0.0));
      if (ts > 0 && !member.key.empty()) {
        (*out_map)[ToLowerW(Utf8ToWideLocal(member.key))] = ts;
      }
    }
  }
  return true;
}

void SaveStartAppsHistory(
    const std::unordered_map<std::wstring, int64_t>& history) {
  lg_json::Value obj = lg_json::Value::Object();
  std::vector<std::pair<std::string, int64_t>> sorted_entries;
  sorted_entries.reserve(history.size());
  for (const auto& kv : history) {
    if (!kv.first.empty() && kv.second > 0) {
      sorted_entries.emplace_back(WideToUtf8Local(kv.first), kv.second);
    }
  }
  std::sort(sorted_entries.begin(), sorted_entries.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });
  for (const auto& kv : sorted_entries) {
    obj.Set(kv.first, lg_json::Value::Number(static_cast<double>(kv.second)));
  }

  const std::string json = lg_json::Serialize(obj, true) + "\n";
  const std::wstring path = GetStartAppsHistoryPath();
  const std::wstring tmp_path = path + L".tmp";
  HANDLE file = CreateFileW(tmp_path.c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return;
  }
  DWORD written = 0;
  const BOOL ok = WriteFile(file, json.data(), static_cast<DWORD>(json.size()),
                            &written, nullptr);
  CloseHandle(file);
  if (!ok || written != json.size()) {
    DeleteFileW(tmp_path.c_str());
    return;
  }
  MoveFileExW(tmp_path.c_str(), path.c_str(),
              MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

class NativeCharacterGrouper {
 public:
  NativeCharacterGrouper() {
    Microsoft::WRL::ComPtr<IInspectable> insp;
    Microsoft::WRL::Wrappers::HStringReference cls(
        RuntimeClass_Windows_Globalization_Collation_CharacterGroupings);
    if (SUCCEEDED(RoActivateInstance(cls.Get(), &insp)) && insp) {
      insp.As(&groupings_);
    }
  }

  std::string LookupGroupKey(const std::wstring& text) const {
    const std::wstring trimmed = TrimWideLocal(text);
    if (trimmed.empty()) {
      return "#";
    }
    if (groupings_) {
      HSTRING_HEADER hdr{};
      HSTRING hstr = nullptr;
      if (SUCCEEDED(WindowsCreateStringReference(
              trimmed.c_str(), static_cast<UINT32>(trimmed.size()), &hdr,
              &hstr))) {
        Microsoft::WRL::Wrappers::HString label;
        if (SUCCEEDED(groupings_->Lookup(hstr, label.GetAddressOf())) &&
            label.IsValid()) {
          UINT32 len = 0;
          const wchar_t* raw = label.GetRawBuffer(&len);
          if (raw && len > 0) {
            std::wstring s = TrimWideLocal(std::wstring(raw, len));
            // Strip zh-CN "拼音" prefix (U+62FC U+97F3).
            if (s.size() >= 2 && s[0] == L'\u62FC' && s[1] == L'\u97F3') {
              s = TrimWideLocal(s.substr(2));
            }
            if (s.size() == 1) {
              const wchar_t ch = s[0];
              if (ch >= L'A' && ch <= L'Z') {
                return std::string(1, static_cast<char>(ch));
              }
              if (ch >= L'a' && ch <= L'z') {
                return std::string(1, static_cast<char>(ch - L'a' + L'A'));
              }
            }
            return "#";
          }
        }
      }
    }
    // Safe ASCII fallback if CharacterGroupings activation failed.
    const wchar_t first = trimmed[0];
    if (first >= L'A' && first <= L'Z') {
      return std::string(1, static_cast<char>(first));
    }
    if (first >= L'a' && first <= L'z') {
      return std::string(1, static_cast<char>(first - L'a' + L'A'));
    }
    return "#";
  }

  std::wstring BuildPinyinInitials(const std::wstring& text) const {
    if (!groupings_ || text.empty()) {
      return {};
    }
    bool has_cjk = false;
    std::wstring initials;
    initials.reserve(text.size());
    for (wchar_t ch : text) {
      if ((ch >= 0x4E00 && ch <= 0x9FFF) || (ch >= 0x3400 && ch <= 0x4DBF)) {
        has_cjk = true;
        const std::string g = LookupGroupKey(std::wstring(1, ch));
        if (g.size() == 1 && g[0] >= 'A' && g[0] <= 'Z') {
          initials.push_back(static_cast<wchar_t>(g[0] - 'A' + 'a'));
        }
      } else if ((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') ||
                 (ch >= L'0' && ch <= L'9')) {
        initials.push_back(static_cast<wchar_t>(std::towlower(ch)));
      }
    }
    return has_cjk ? initials : std::wstring{};
  }

 private:
  Microsoft::WRL::ComPtr<
      ABI::Windows::Globalization::Collation::ICharacterGroupings>
      groupings_;
};

int GroupKeyRank(const std::string& group_key) {
  if (group_key.size() == 1 && group_key[0] >= 'A' && group_key[0] <= 'Z') {
    return 1 + (group_key[0] - 'A');
  }
  return 0;
}

bool IsSystemWin32TargetPath(const std::wstring& target_path) {
  if (target_path.empty()) return false;
  wchar_t win_dir_buf[MAX_PATH] = {};
  const UINT win_len = GetWindowsDirectoryW(win_dir_buf, ARRAYSIZE(win_dir_buf));
  if (win_len == 0 || win_len >= ARRAYSIZE(win_dir_buf)) {
    return false;
  }
  const std::wstring win_low = ToLowerW(std::wstring(win_dir_buf, win_len));
  const std::wstring t_low = ToLowerW(target_path);
  const std::wstring sys32 = win_low + L"\\system32\\";
  const std::wstring syswow = win_low + L"\\syswow64\\";
  if (t_low.rfind(sys32, 0) == 0 || t_low.rfind(syswow, 0) == 0 ||
      t_low == win_low + L"\\explorer.exe" ||
      t_low == win_low + L"\\regedit.exe") {
    return true;
  }
  return false;
}

int64_t GetFileCreationUnixSeconds(const std::wstring& path) {
  if (path.empty()) return 0;
  WIN32_FILE_ATTRIBUTE_DATA attr{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attr)) {
    return 0;
  }
  return FileTimeToUnixSeconds(attr.ftCreationTime);
}

bool QueryEthernetConnected() {
  PMIB_IF_TABLE2 table = nullptr;
  if (GetIfTable2(&table) != NO_ERROR || !table) {
    return false;
  }
  bool connected = false;
  for (ULONG i = 0; i < table->NumEntries; ++i) {
    const MIB_IF_ROW2& r = table->Table[i];
    if (r.OperStatus != IfOperStatusUp ||
        r.MediaConnectState != MediaConnectStateConnected ||
        !r.InterfaceAndOperStatusFlags.HardwareInterface ||
        r.InterfaceAndOperStatusFlags.FilterInterface) {
      continue;
    }
    if (r.Type == IF_TYPE_ETHERNET_CSMACD || r.Type == IF_TYPE_FASTETHER ||
        r.Type == IF_TYPE_FASTETHER_FX || r.Type == IF_TYPE_GIGABITETHERNET) {
      connected = true;
      break;
    }
  }
  FreeMibTable(table);
  return connected;
}

template <typename TOp, typename THandler>
bool WaitWinRtAsyncOp(TOp* op, DWORD timeout_ms = 4000) {
  if (!op) return false;
  HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!ev) return false;
  auto handler = Microsoft::WRL::Callback<THandler>(
      [ev](TOp*, ABI::Windows::Foundation::AsyncStatus) -> HRESULT {
        SetEvent(ev);
        return S_OK;
      });
  HRESULT hr = op->put_Completed(handler.Get());
  bool ok = false;
  if (SUCCEEDED(hr)) {
    ok = (WaitForSingleObject(ev, timeout_ms) == WAIT_OBJECT_0);
  }
  CloseHandle(ev);
  return ok;
}

void QueryWinRtRadios(bool* out_wifi_avail,
                      bool* out_wifi_on,
                      bool* out_bt_avail,
                      bool* out_bt_on) {
  if (out_wifi_avail) *out_wifi_avail = false;
  if (out_wifi_on) *out_wifi_on = false;
  if (out_bt_avail) *out_bt_avail = false;
  if (out_bt_on) *out_bt_on = false;

  const HRESULT ro_hr = RoInitialize(RO_INIT_MULTITHREADED);
  const bool need_uninit = SUCCEEDED(ro_hr);

  using namespace ABI::Windows::Devices::Radios;
  using namespace ABI::Windows::Foundation;
  using namespace ABI::Windows::Foundation::Collections;
  using RadioListOp = IAsyncOperation<IVectorView<Radio*>*>;
  using RadioListHandler = IAsyncOperationCompletedHandler<IVectorView<Radio*>*>;

  Microsoft::WRL::ComPtr<IRadioStatics> statics;
  Microsoft::WRL::Wrappers::HStringReference class_name(
      RuntimeClass_Windows_Devices_Radios_Radio);
  if (SUCCEEDED(RoGetActivationFactory(class_name.Get(),
                                       IID_PPV_ARGS(&statics))) &&
      statics) {
    Microsoft::WRL::ComPtr<RadioListOp> op;
    if (SUCCEEDED(statics->GetRadiosAsync(&op)) && op &&
        WaitWinRtAsyncOp<RadioListOp, RadioListHandler>(op.Get(), 2500)) {
      Microsoft::WRL::ComPtr<IVectorView<Radio*>> list;
      if (SUCCEEDED(op->GetResults(&list)) && list) {
        unsigned int count = 0;
        if (SUCCEEDED(list->get_Size(&count))) {
          for (unsigned int i = 0; i < count; ++i) {
            Microsoft::WRL::ComPtr<IRadio> radio;
            if (FAILED(list->GetAt(i, &radio)) || !radio) continue;
            RadioKind kind = RadioKind_Other;
            RadioState state = RadioState_Unknown;
            if (FAILED(radio->get_Kind(&kind)) ||
                FAILED(radio->get_State(&state))) {
              continue;
            }
            if (kind == RadioKind_WiFi) {
              if (out_wifi_avail) *out_wifi_avail = true;
              if (state == RadioState_On && out_wifi_on) *out_wifi_on = true;
            } else if (kind == RadioKind_Bluetooth) {
              if (out_bt_avail) *out_bt_avail = true;
              if (state == RadioState_On && out_bt_on) *out_bt_on = true;
            }
          }
        }
      }
    }
  }

  if (need_uninit) {
    RoUninitialize();
  }
}

bool SetWinRtRadioKindState(ABI::Windows::Devices::Radios::RadioKind target_kind,
                            bool enabled) {
  const HRESULT ro_hr = RoInitialize(RO_INIT_MULTITHREADED);
  const bool need_uninit = SUCCEEDED(ro_hr);
  bool changed = false;

  using namespace ABI::Windows::Devices::Radios;
  using namespace ABI::Windows::Foundation;
  using namespace ABI::Windows::Foundation::Collections;
  using AccessOp = IAsyncOperation<RadioAccessStatus>;
  using AccessHandler = IAsyncOperationCompletedHandler<RadioAccessStatus>;
  using RadioListOp = IAsyncOperation<IVectorView<Radio*>*>;
  using RadioListHandler = IAsyncOperationCompletedHandler<IVectorView<Radio*>*>;

  Microsoft::WRL::ComPtr<IRadioStatics> statics;
  Microsoft::WRL::Wrappers::HStringReference class_name(
      RuntimeClass_Windows_Devices_Radios_Radio);
  if (SUCCEEDED(RoGetActivationFactory(class_name.Get(),
                                       IID_PPV_ARGS(&statics))) &&
      statics) {
    Microsoft::WRL::ComPtr<AccessOp> access_op;
    if (SUCCEEDED(statics->RequestAccessAsync(&access_op)) && access_op) {
      WaitWinRtAsyncOp<AccessOp, AccessHandler>(access_op.Get(), 2500);
    }

    Microsoft::WRL::ComPtr<RadioListOp> list_op;
    if (SUCCEEDED(statics->GetRadiosAsync(&list_op)) && list_op &&
        WaitWinRtAsyncOp<RadioListOp, RadioListHandler>(list_op.Get(), 2500)) {
      Microsoft::WRL::ComPtr<IVectorView<Radio*>> list;
      if (SUCCEEDED(list_op->GetResults(&list)) && list) {
        unsigned int count = 0;
        if (SUCCEEDED(list->get_Size(&count))) {
          const RadioState desired = enabled ? RadioState_On : RadioState_Off;
          for (unsigned int i = 0; i < count; ++i) {
            Microsoft::WRL::ComPtr<IRadio> radio;
            if (FAILED(list->GetAt(i, &radio)) || !radio) continue;
            RadioKind kind = RadioKind_Other;
            if (FAILED(radio->get_Kind(&kind)) || kind != target_kind) {
              continue;
            }
            Microsoft::WRL::ComPtr<AccessOp> set_op;
            if (SUCCEEDED(radio->SetStateAsync(desired, &set_op)) && set_op &&
                WaitWinRtAsyncOp<AccessOp, AccessHandler>(set_op.Get(), 3500)) {
              RadioAccessStatus st = RadioAccessStatus_Unspecified;
              if (SUCCEEDED(set_op->GetResults(&st)) &&
                  st == RadioAccessStatus_Allowed) {
                changed = true;
              }
            }
          }
        }
      }
    }
  }

  if (need_uninit) {
    RoUninitialize();
  }
  return changed;
}

std::wstring GetClashVergeConfigDir() {
  PWSTR appdata = nullptr;
  if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr,
                                  &appdata)) ||
      !appdata) {
    return {};
  }
  std::wstring dir =
      std::wstring(appdata) + L"\\io.github.clash-verge-rev.clash-verge-rev";
  CoTaskMemFree(appdata);
  return dir;
}

std::wstring GetClashVergeYamlPath() {
  const std::wstring dir = GetClashVergeConfigDir();
  return dir.empty() ? std::wstring{} : (dir + L"\\clash-verge.yaml");
}

std::wstring GetVergeSettingsYamlPath() {
  const std::wstring dir = GetClashVergeConfigDir();
  return dir.empty() ? std::wstring{} : (dir + L"\\verge.yaml");
}

std::wstring GetClashConfigYamlPath() {
  const std::wstring dir = GetClashVergeConfigDir();
  return dir.empty() ? std::wstring{} : (dir + L"\\config.yaml");
}

std::string TrimAscii(std::string s) {
  while (!s.empty() &&
         std::isspace(static_cast<unsigned char>(s.front()))) {
    s.erase(s.begin());
  }
  while (!s.empty() &&
         std::isspace(static_cast<unsigned char>(s.back()))) {
    s.pop_back();
  }
  return s;
}

std::string StripYamlQuotes(std::string s) {
  s = TrimAscii(std::move(s));
  if (s.size() >= 2 &&
      ((s.front() == '"' && s.back() == '"') ||
       (s.front() == '\'' && s.back() == '\''))) {
    s = s.substr(1, s.size() - 2);
  }
  return TrimAscii(std::move(s));
}

ULONGLONG GetFileLastWriteTime64(const std::wstring& path) {
  if (path.empty()) return 0;
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
    return 0;
  }
  ULARGE_INTEGER uli{};
  uli.LowPart = data.ftLastWriteTime.dwLowDateTime;
  uli.HighPart = data.ftLastWriteTime.dwHighDateTime;
  return uli.QuadPart;
}

bool ReadTextFileWithShareRetry(const std::wstring& path,
                                size_t max_bytes,
                                std::string* out_content) {
  if (path.empty() || !out_content) return false;
  out_content->clear();
  for (int attempt = 0; attempt < 3; ++attempt) {
    // Always include FILE_SHARE_DELETE so reading never interferes with
    // atomic temp-file rename writes (e.g. FlClash AtomicFilePreferencesStore).
    HANDLE f = CreateFileW(
        path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
      const DWORD err = GetLastError();
      if ((err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED ||
           err == ERROR_FILE_NOT_FOUND) &&
          attempt < 2) {
        Sleep(10);
        continue;
      }
      return false;
    }
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart <= 0 ||
        static_cast<uint64_t>(sz.QuadPart) > max_bytes) {
      CloseHandle(f);
      return false;
    }
    std::string buf(static_cast<size_t>(sz.QuadPart), '\0');
    DWORD read_bytes = 0;
    const BOOL ok = ReadFile(f, buf.data(), static_cast<DWORD>(buf.size()),
                             &read_bytes, nullptr);
    CloseHandle(f);
    if (!ok || read_bytes == 0) {
      if (attempt < 2) {
        Sleep(10);
        continue;
      }
      return false;
    }
    buf.resize(read_bytes);
    *out_content = std::move(buf);
    return true;
  }
  return false;
}

bool ReadYamlModeFromFile(const std::wstring& yaml_path,
                          std::string* out_mode) {
  if (yaml_path.empty() || !out_mode) return false;
  std::string content;
  if (!ReadTextFileWithShareRetry(yaml_path, 1024 * 1024, &content)) {
    return false;
  }

  size_t pos = 0;
  while (pos < content.size()) {
    size_t eol = content.find('\n', pos);
    std::string line = (eol == std::string::npos)
                           ? content.substr(pos)
                           : content.substr(pos, eol - pos);
    pos = (eol == std::string::npos) ? content.size() : (eol + 1);
    if (line.rfind("mode:", 0) == 0) {
      std::string v = StripYamlQuotes(line.substr(5));
      for (char& ch : v) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      }
      if (v == "rule" || v == "global" || v == "direct" || v == "script") {
        *out_mode = std::move(v);
        return true;
      }
    }
  }
  return false;
}

bool ReadCurrentClashYamlMode(std::string* out_mode) {
  if (!out_mode) return false;
  const std::wstring cfg_path = GetClashConfigYamlPath();
  const std::wstring verge_path = GetClashVergeYamlPath();
  const ULONGLONG cfg_time = GetFileLastWriteTime64(cfg_path);
  const ULONGLONG verge_time = GetFileLastWriteTime64(verge_path);

  if (cfg_time >= verge_time) {
    if (ReadYamlModeFromFile(cfg_path, out_mode)) return true;
    return ReadYamlModeFromFile(verge_path, out_mode);
  }
  if (ReadYamlModeFromFile(verge_path, out_mode)) return true;
  return ReadYamlModeFromFile(cfg_path, out_mode);
}

void ReadClashVergeHotkeysFile(bool* out_global_enabled,
                               std::string* out_rule,
                               std::string* out_global,
                               std::string* out_direct) {
  if (out_global_enabled) *out_global_enabled = false;
  if (out_rule) out_rule->clear();
  if (out_global) out_global->clear();
  if (out_direct) out_direct->clear();

  const std::wstring path = GetVergeSettingsYamlPath();
  if (path.empty()) return;

  std::string content;
  if (!ReadTextFileWithShareRetry(path, 512 * 1024, &content)) {
    return;
  }

  bool global_hotkey_enabled = true;
  bool in_hotkeys = false;

  size_t pos = 0;
  while (pos < content.size()) {
    size_t eol = content.find('\n', pos);
    std::string raw_line = (eol == std::string::npos)
                               ? content.substr(pos)
                               : content.substr(pos, eol - pos);
    pos = (eol == std::string::npos) ? content.size() : (eol + 1);
    if (!raw_line.empty() && raw_line.back() == '\r') {
      raw_line.pop_back();
    }

    const std::string trimmed = TrimAscii(raw_line);
    if (trimmed.empty() || trimmed.front() == '#') {
      continue;
    }

    if (raw_line.rfind("enable_global_hotkey:", 0) == 0) {
      std::string v = StripYamlQuotes(raw_line.substr(21));
      for (char& ch : v) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      }
      if (v == "false") {
        global_hotkey_enabled = false;
      }
      in_hotkeys = false;
      continue;
    }

    if (raw_line.rfind("hotkeys:", 0) == 0) {
      std::string rest = TrimAscii(raw_line.substr(8));
      in_hotkeys = (rest.empty() || rest == "|");
      continue;
    }

    if (in_hotkeys) {
      if (trimmed.front() == '-') {
        std::string entry = StripYamlQuotes(trimmed.substr(1));
        auto capture = [&](const char* prefix, std::string* dst) {
          const size_t plen = std::strlen(prefix);
          if (dst && entry.rfind(prefix, 0) == 0) {
            std::string combo = TrimAscii(entry.substr(plen));
            if (!combo.empty()) {
              *dst = std::move(combo);
            }
          }
        };
        capture("clash_mode_rule,", out_rule);
        capture("clash_mode_global,", out_global);
        capture("clash_mode_direct,", out_direct);
      } else if (!std::isspace(static_cast<unsigned char>(raw_line.front()))) {
        in_hotkeys = false;
      }
    }
  }

  if (out_global_enabled) {
    *out_global_enabled = global_hotkey_enabled;
  }
}

bool ParseHotkeyComboToVks(const std::string& combo,
                           std::vector<WORD>* out_mods,
                           WORD* out_main_vk) {
  if (!out_mods || !out_main_vk) return false;
  out_mods->clear();
  *out_main_vk = 0;

  auto add_mod = [out_mods](WORD vk) {
    if (std::find(out_mods->begin(), out_mods->end(), vk) == out_mods->end()) {
      out_mods->push_back(vk);
    }
  };

  size_t pos = 0;
  while (pos <= combo.size()) {
    size_t plus = combo.find('+', pos);
    std::string tok;
    if (plus == std::string::npos) {
      tok = combo.substr(pos);
      pos = combo.size() + 1;
    } else if (plus == pos && pos + 1 == combo.size()) {
      tok = "+";
      pos = combo.size() + 1;
    } else {
      tok = combo.substr(pos, plus - pos);
      pos = plus + 1;
    }

    tok = TrimAscii(std::move(tok));
    if (tok.empty()) continue;
    for (char& ch : tok) {
      ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }

    if (tok == "CTRL" || tok == "CONTROL" || tok == "CMDORCTRL" ||
        tok == "COMMANDORCONTROL") {
      add_mod(VK_CONTROL);
      continue;
    }
    if (tok == "ALT" || tok == "OPTION") {
      add_mod(VK_MENU);
      continue;
    }
    if (tok == "SHIFT") {
      add_mod(VK_SHIFT);
      continue;
    }
    if (tok == "SUPER" || tok == "META" || tok == "WIN" || tok == "CMD" ||
        tok == "COMMAND") {
      add_mod(VK_LWIN);
      continue;
    }

    WORD vk = 0;
    if (tok.size() == 1 && tok[0] >= 'A' && tok[0] <= 'Z') {
      vk = static_cast<WORD>(tok[0]);
    } else if (tok.size() == 1 && tok[0] >= '0' && tok[0] <= '9') {
      vk = static_cast<WORD>(tok[0]);
    } else if (tok.size() == 4 && tok.rfind("KEY", 0) == 0 && tok[3] >= 'A' &&
               tok[3] <= 'Z') {
      vk = static_cast<WORD>(tok[3]);
    } else if (tok.size() == 6 && tok.rfind("DIGIT", 0) == 0 && tok[5] >= '0' &&
               tok[5] <= '9') {
      vk = static_cast<WORD>(tok[5]);
    } else if (tok.size() == 7 && tok.rfind("NUMPAD", 0) == 0 &&
               tok[6] >= '0' && tok[6] <= '9') {
      vk = static_cast<WORD>(VK_NUMPAD0 + (tok[6] - '0'));
    } else if (tok.size() >= 2 && tok[0] == 'F' &&
               std::isdigit(static_cast<unsigned char>(tok[1]))) {
      const long fn = std::strtol(tok.c_str() + 1, nullptr, 10);
      if (fn >= 1 && fn <= 24) {
        vk = static_cast<WORD>(VK_F1 + (fn - 1));
      }
    } else if (tok == "SPACE") {
      vk = VK_SPACE;
    } else if (tok == "TAB") {
      vk = VK_TAB;
    } else if (tok == "ENTER" || tok == "RETURN") {
      vk = VK_RETURN;
    } else if (tok == "BACKSPACE") {
      vk = VK_BACK;
    } else if (tok == "DELETE" || tok == "DEL") {
      vk = VK_DELETE;
    } else if (tok == "INSERT" || tok == "INS") {
      vk = VK_INSERT;
    } else if (tok == "HOME") {
      vk = VK_HOME;
    } else if (tok == "END") {
      vk = VK_END;
    } else if (tok == "PAGEUP" || tok == "PGUP") {
      vk = VK_PRIOR;
    } else if (tok == "PAGEDOWN" || tok == "PGDN") {
      vk = VK_NEXT;
    } else if (tok == "UP" || tok == "ARROWUP") {
      vk = VK_UP;
    } else if (tok == "DOWN" || tok == "ARROWDOWN") {
      vk = VK_DOWN;
    } else if (tok == "LEFT" || tok == "ARROWLEFT") {
      vk = VK_LEFT;
    } else if (tok == "RIGHT" || tok == "ARROWRIGHT") {
      vk = VK_RIGHT;
    } else if (tok == "COMMA" || tok == ",") {
      vk = VK_OEM_COMMA;
    } else if (tok == "PERIOD" || tok == ".") {
      vk = VK_OEM_PERIOD;
    } else if (tok == "SLASH" || tok == "/") {
      vk = VK_OEM_2;
    } else if (tok == "BACKSLASH" || tok == "\\") {
      vk = VK_OEM_5;
    } else if (tok == "SEMICOLON" || tok == ";") {
      vk = VK_OEM_1;
    } else if (tok == "QUOTE" || tok == "'") {
      vk = VK_OEM_7;
    } else if (tok == "BRACKETLEFT" || tok == "[") {
      vk = VK_OEM_4;
    } else if (tok == "BRACKETRIGHT" || tok == "]") {
      vk = VK_OEM_6;
    } else if (tok == "MINUS" || tok == "-") {
      vk = VK_OEM_MINUS;
    } else if (tok == "EQUAL" || tok == "=" || tok == "PLUS" || tok == "+") {
      vk = VK_OEM_PLUS;
    } else if (tok == "BACKQUOTE" || tok == "GRAVE" || tok == "`") {
      vk = VK_OEM_3;
    }

    if (vk != 0) {
      *out_main_vk = vk;
    }
  }
  return *out_main_vk != 0;
}

bool IsProcessPidElevated(DWORD pid) {
  if (pid == 0) return false;
  const bool self_elevated = process_elevation::IsCurrentProcessElevated();
  HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!proc) {
    // Medium-IL callers get ERROR_ACCESS_DENIED when probing a High-IL/SYSTEM
    // process owned by a privileged token.
    return !self_elevated && GetLastError() == ERROR_ACCESS_DENIED;
  }
  HANDLE tok = nullptr;
  bool elevated = false;
  if (OpenProcessToken(proc, TOKEN_QUERY, &tok) && tok) {
    TOKEN_ELEVATION te{};
    DWORD ret_len = 0;
    if (GetTokenInformation(tok, TokenElevation, &te, sizeof(te), &ret_len)) {
      elevated = (te.TokenIsElevated != 0);
    }
    CloseHandle(tok);
  } else if (!self_elevated && GetLastError() == ERROR_ACCESS_DENIED) {
    // Same-user High-IL process denies TOKEN_QUERY to a Medium-IL caller.
    elevated = true;
  }
  CloseHandle(proc);
  return elevated;
}

bool FindClashVergeHotkeyHost(DWORD* out_pid) {
  if (out_pid) *out_pid = 0;
  HWND hwnd = nullptr;
  while ((hwnd = FindWindowExW(nullptr, hwnd, L"global_hotkey_app", nullptr)) !=
         nullptr) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) continue;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) continue;
    wchar_t path[MAX_PATH] = {};
    DWORD len = ARRAYSIZE(path);
    bool match = false;
    if (QueryFullProcessImageNameW(proc, 0, path, &len) && len > 0) {
      std::wstring lower = ToLowerW(std::wstring(path, len));
      if (lower.find(L"clash-verge") != std::wstring::npos ||
          lower.find(L"clash verge") != std::wstring::npos) {
        match = true;
      }
    }
    CloseHandle(proc);
    if (match) {
      if (out_pid) *out_pid = pid;
      return true;
    }
  }
  return false;
}

bool FindFlClashProcess(DWORD* out_pid, std::wstring* out_exe_dir) {
  if (out_pid) *out_pid = 0;
  if (out_exe_dir) out_exe_dir->clear();
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) {
    return false;
  }
  PROCESSENTRY32W pe{};
  pe.dwSize = sizeof(pe);
  bool found = false;
  if (Process32FirstW(snap, &pe)) {
    do {
      const std::wstring exe = ToLowerW(std::wstring(pe.szExeFile));
      if (exe == L"flclash.exe") {
        found = true;
        if (out_pid) *out_pid = pe.th32ProcessID;
        if (out_exe_dir) {
          HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                    pe.th32ProcessID);
          if (proc) {
            wchar_t path[MAX_PATH] = {};
            DWORD len = ARRAYSIZE(path);
            if (QueryFullProcessImageNameW(proc, 0, path, &len) && len > 0) {
              std::wstring full(path, len);
              const size_t slash = full.find_last_of(L"\\/");
              if (slash != std::wstring::npos) {
                *out_exe_dir = full.substr(0, slash);
              }
            }
            CloseHandle(proc);
          }
        }
        break;
      }
    } while (Process32NextW(snap, &pe));
  }
  CloseHandle(snap);
  return found;
}

std::wstring ResolveFlClashPrefsPath(const std::wstring& exe_dir) {
  PWSTR appdata = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr,
                                     &appdata)) &&
      appdata) {
    std::wstring standard =
        std::wstring(appdata) + L"\\com.follow\\clash\\shared_preferences.json";
    CoTaskMemFree(appdata);
    if (GetFileAttributesW(standard.c_str()) != INVALID_FILE_ATTRIBUTES) {
      return standard;
    }
    if (!exe_dir.empty()) {
      const std::wstring portable1 = exe_dir + L"\\shared_preferences.json";
      if (GetFileAttributesW(portable1.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return portable1;
      }
      const std::wstring portable2 =
          exe_dir + L"\\data\\shared_preferences.json";
      if (GetFileAttributesW(portable2.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return portable2;
      }
    }
    return standard;
  }
  return {};
}

// Maps Flutter PhysicalKeyboardKey.usbHidUsage (USB HID Usage Page 0x07, as
// serialized by FlClash HotKeyAction.key) to canonical key token strings
// accepted by ParseHotkeyComboToVks(). Also handles legacy ASCII key IDs.
std::string FlClashKeyCodeToToken(uint64_t code) {
  if (code >= 0x00070004ULL && code <= 0x0007001DULL) {
    return std::string(1, static_cast<char>('A' + (code - 0x00070004ULL)));
  }
  if (code >= 0x0007001EULL && code <= 0x00070026ULL) {
    return std::string(1, static_cast<char>('1' + (code - 0x0007001EULL)));
  }
  if (code == 0x00070027ULL) return "0";
  if (code >= 0x0007003AULL && code <= 0x00070045ULL) {
    return "F" + std::to_string(1 + (code - 0x0007003AULL));
  }
  if (code >= 0x00070068ULL && code <= 0x00070073ULL) {
    return "F" + std::to_string(13 + (code - 0x00070068ULL));
  }
  if (code >= 0x00070059ULL && code <= 0x00070061ULL) {
    return "Numpad" + std::to_string(1 + (code - 0x00070059ULL));
  }
  switch (code) {
    case 0x00070028ULL:
      return "Enter";
    case 0x0007002AULL:
      return "Backspace";
    case 0x0007002BULL:
      return "Tab";
    case 0x0007002CULL:
      return "Space";
    case 0x0007002DULL:
      return "-";
    case 0x0007002EULL:
      return "=";
    case 0x0007002FULL:
      return "[";
    case 0x00070030ULL:
      return "]";
    case 0x00070031ULL:
      return "\\";
    case 0x00070033ULL:
      return ";";
    case 0x00070034ULL:
      return "'";
    case 0x00070035ULL:
      return "`";
    case 0x00070036ULL:
      return ",";
    case 0x00070037ULL:
      return ".";
    case 0x00070038ULL:
      return "/";
    case 0x00070049ULL:
      return "Insert";
    case 0x0007004AULL:
      return "Home";
    case 0x0007004BULL:
      return "PageUp";
    case 0x0007004CULL:
      return "Delete";
    case 0x0007004DULL:
      return "End";
    case 0x0007004EULL:
      return "PageDown";
    case 0x0007004FULL:
      return "Right";
    case 0x00070050ULL:
      return "Left";
    case 0x00070051ULL:
      return "Down";
    case 0x00070052ULL:
      return "Up";
    case 0x00070062ULL:
      return "Numpad0";
    default:
      break;
  }
  // Legacy LogicalKeyboardKey ASCII range fallback.
  if (code >= 0x20ULL && code <= 0x7EULL) {
    if (code == 0x20ULL) return "Space";
    const char ch =
        static_cast<char>(std::toupper(static_cast<unsigned char>(code)));
    return std::string(1, ch);
  }
  return {};
}

struct FlClashPrefs {
  bool loaded = false;
  ULONGLONG mtime = 0;
  std::string mode;  // "rule", "global", "direct"
  std::string rule_hotkey;
  std::string global_hotkey;
  std::string direct_hotkey;
  std::string cycle_hotkey;
  std::string external_controller;
  std::string secret;
  int64_t current_profile_id = 0;

  bool has_any_mode_hotkey() const {
    return !rule_hotkey.empty() || !global_hotkey.empty() ||
           !direct_hotkey.empty() || !cycle_hotkey.empty();
  }
};

// Reads an integer JSON value without double rounding (FlClash profile ids
// are 64-bit snowflake ids that exceed IEEE-754 double precision).
int64_t ExtractRawJsonInt64(const std::string& raw, const char* key) {
  if (!key) return 0;
  const std::string needle = std::string("\"") + key + "\"";
  size_t pos = raw.find(needle);
  if (pos == std::string::npos) return 0;
  pos += needle.size();
  // FlClash escapes the nested config JSON as a string, so skip \": and "\":
  for (int guard = 0; guard < 8 && pos < raw.size(); ++guard) {
    const char ch = raw[pos];
    if (ch == '\\' || ch == '"' || ch == ':' || std::isspace(
                                               static_cast<unsigned char>(ch))) {
      ++pos;
      continue;
    }
    break;
  }
  bool negative = false;
  if (pos < raw.size() && raw[pos] == '-') {
    negative = true;
    ++pos;
  }
  int64_t value = 0;
  bool any = false;
  while (pos < raw.size() &&
         std::isdigit(static_cast<unsigned char>(raw[pos]))) {
    any = true;
    value = value * 10 + (raw[pos] - '0');
    ++pos;
  }
  if (!any) return 0;
  return negative ? -value : value;
}

std::string NormalizeProxyMode(std::string m) {
  m = TrimAscii(std::move(m));
  for (char& ch : m) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  if (m == "rule" || m == "global" || m == "direct") {
    return m;
  }
  return {};
}

bool ReadFlClashPrefs(const std::wstring& exe_dir, FlClashPrefs* out) {
  if (!out) return false;
  *out = FlClashPrefs{};
  const std::wstring path = ResolveFlClashPrefsPath(exe_dir);
  if (path.empty()) return false;

  out->mtime = GetFileLastWriteTime64(path);
  std::string raw;
  // FlClash shared_preferences.json embeds profiles/rules metadata and can
  // exceed 1 MB on large subscriptions; cap safely at 8 MB.
  if (!ReadTextFileWithShareRetry(path, 8 * 1024 * 1024, &raw)) {
    return false;
  }

  lg_json::Value outer;
  if (!lg_json::Parse(raw, &outer) || !outer.IsObject()) {
    return false;
  }
  out->loaded = true;

  std::string config_str;
  if (outer.GetString("flutter.config", &config_str) && !config_str.empty()) {
    lg_json::Value cfg;
    if (lg_json::Parse(config_str, &cfg) && cfg.IsObject()) {
      if (const lg_json::Value* patch = cfg.Find("patchClashConfig");
          patch && patch->IsObject()) {
        std::string mode_raw;
        if (patch->GetString("mode", &mode_raw)) {
          out->mode = NormalizeProxyMode(mode_raw);
        }
        std::string controller;
        if (patch->GetString("external-controller", &controller)) {
          out->external_controller = TrimAscii(std::move(controller));
        }
        std::string secret;
        if (patch->GetString("secret", &secret)) {
          out->secret = TrimAscii(std::move(secret));
        }
      }
      out->current_profile_id = ExtractRawJsonInt64(raw, "currentProfileId");
      if (const lg_json::Value* actions = cfg.Find("hotKeyActions");
          actions && actions->IsArray()) {
        for (const lg_json::Value& item : actions->AsArray()) {
          if (!item.IsObject()) continue;
          std::string action;
          double key_num = 0.0;
          if (!item.GetString("action", &action) ||
              !item.GetNumber("key", &key_num) || key_num <= 0.0) {
            continue;
          }
          const lg_json::Value* mods_val = item.Find("modifiers");
          if (!mods_val || !mods_val->IsArray()) continue;

          bool has_ctrl = false;
          bool has_alt = false;
          bool has_shift = false;
          bool has_meta = false;
          for (const lg_json::Value& m : mods_val->AsArray()) {
            if (!m.IsString()) continue;
            std::string ms = TrimAscii(m.AsString());
            for (char& ch : ms) {
              ch = static_cast<char>(
                  std::tolower(static_cast<unsigned char>(ch)));
            }
            if (ms == "control" || ms == "ctrl") has_ctrl = true;
            if (ms == "alt" || ms == "option") has_alt = true;
            if (ms == "shift") has_shift = true;
            if (ms == "meta" || ms == "super" || ms == "win" ||
                ms == "command") {
              has_meta = true;
            }
          }
          if (!has_ctrl && !has_alt && !has_shift && !has_meta) {
            continue;
          }

          const uint64_t code = static_cast<uint64_t>(std::llround(key_num));
          const std::string key_tok = FlClashKeyCodeToToken(code);
          if (key_tok.empty()) continue;

          std::string combo;
          if (has_ctrl) combo += "Ctrl+";
          if (has_alt) combo += "Alt+";
          if (has_shift) combo += "Shift+";
          if (has_meta) combo += "Super+";
          combo += key_tok;

          if (action == "ruleMode") {
            out->rule_hotkey = std::move(combo);
          } else if (action == "globalMode") {
            out->global_hotkey = std::move(combo);
          } else if (action == "directMode") {
            out->direct_hotkey = std::move(combo);
          } else if (action == "mode") {
            out->cycle_hotkey = std::move(combo);
          }
        }
      }
    }
  }

  // Legacy FlClash fallback: mode stored under separate "flutter.clash_config".
  if (out->mode.empty()) {
    std::string clash_cfg_str;
    if (outer.GetString("flutter.clash_config", &clash_cfg_str) &&
        !clash_cfg_str.empty()) {
      lg_json::Value clash_cfg;
      if (lg_json::Parse(clash_cfg_str, &clash_cfg) && clash_cfg.IsObject()) {
        std::string mode_raw;
        if (clash_cfg.GetString("mode", &mode_raw)) {
          out->mode = NormalizeProxyMode(mode_raw);
        }
      }
    }
  }
  return true;
}

enum class ProxyClientKind {
  kNone,
  kClashVerge,
  kFlClash,
};

struct DetectedProxyClient {
  ProxyClientKind kind = ProxyClientKind::kNone;
  DWORD pid = 0;
  bool uipi_blocked = false;
  bool global_hotkey_enabled = false;
  std::wstring flclash_exe_dir;
  FlClashPrefs flclash_prefs{};
  std::string rule_hotkey;
  std::string global_hotkey;
  std::string direct_hotkey;
  std::string cycle_hotkey;
};

DetectedProxyClient DetectActiveProxyClient() {
  DWORD verge_pid = 0;
  const bool verge_running = FindClashVergeHotkeyHost(&verge_pid);

  DWORD flclash_pid = 0;
  std::wstring flclash_dir;
  const bool flclash_running = FindFlClashProcess(&flclash_pid, &flclash_dir);

  DetectedProxyClient out{};
  const bool self_elevated = process_elevation::IsCurrentProcessElevated();

  auto populate_verge = [&]() {
    out.kind = ProxyClientKind::kClashVerge;
    out.pid = verge_pid;
    out.uipi_blocked = !self_elevated && IsProcessPidElevated(verge_pid);
    ReadClashVergeHotkeysFile(&out.global_hotkey_enabled, &out.rule_hotkey,
                              &out.global_hotkey, &out.direct_hotkey);
  };

  auto populate_flclash = [&]() {
    out.kind = ProxyClientKind::kFlClash;
    out.pid = flclash_pid;
    out.flclash_exe_dir = flclash_dir;
    out.uipi_blocked = !self_elevated && IsProcessPidElevated(flclash_pid);
    out.global_hotkey_enabled = true;
    ReadFlClashPrefs(flclash_dir, &out.flclash_prefs);
    out.rule_hotkey = out.flclash_prefs.rule_hotkey;
    out.global_hotkey = out.flclash_prefs.global_hotkey;
    out.direct_hotkey = out.flclash_prefs.direct_hotkey;
    out.cycle_hotkey = out.flclash_prefs.cycle_hotkey;
  };

  if (verge_running && !flclash_running) {
    populate_verge();
    return out;
  }
  if (flclash_running && !verge_running) {
    populate_flclash();
    return out;
  }
  if (verge_running && flclash_running) {
    bool verge_enabled = false;
    std::string vr, vg, vd;
    ReadClashVergeHotkeysFile(&verge_enabled, &vr, &vg, &vd);
    const bool verge_has_keys =
        verge_enabled && (!vr.empty() || !vg.empty() || !vd.empty());

    FlClashPrefs fp{};
    ReadFlClashPrefs(flclash_dir, &fp);
    const bool fl_has_keys = fp.has_any_mode_hotkey();

    if (fl_has_keys && !verge_has_keys) {
      populate_flclash();
    } else {
      populate_verge();
    }
    return out;
  }

  // Neither process is running; probe saved configs for Settings preview.
  FlClashPrefs fp{};
  if (ReadFlClashPrefs(L"", &fp) && fp.has_any_mode_hotkey()) {
    out.global_hotkey_enabled = true;
    out.flclash_prefs = std::move(fp);
    out.rule_hotkey = out.flclash_prefs.rule_hotkey;
    out.global_hotkey = out.flclash_prefs.global_hotkey;
    out.direct_hotkey = out.flclash_prefs.direct_hotkey;
    out.cycle_hotkey = out.flclash_prefs.cycle_hotkey;
    return out;
  }
  ReadClashVergeHotkeysFile(&out.global_hotkey_enabled, &out.rule_hotkey,
                            &out.global_hotkey, &out.direct_hotkey);
  return out;
}

bool IsExtendedVirtualKey(WORD vk) {
  switch (vk) {
    case VK_LWIN:
    case VK_RWIN:
    case VK_RMENU:
    case VK_RCONTROL:
    case VK_INSERT:
    case VK_DELETE:
    case VK_HOME:
    case VK_END:
    case VK_PRIOR:
    case VK_NEXT:
    case VK_LEFT:
    case VK_UP:
    case VK_RIGHT:
    case VK_DOWN:
    case VK_DIVIDE:
      return true;
    default:
      return false;
  }
}

bool SendHotkeyCombo(const std::string& combo) {
  std::vector<WORD> mods;
  WORD main_vk = 0;
  if (!ParseHotkeyComboToVks(combo, &mods, &main_vk)) {
    return false;
  }

  static constexpr ULONG_PTR kInjectedKeyTag = 0x4C47544Bu;
  std::vector<INPUT> inputs;
  inputs.reserve(mods.size() * 2 + 2);
  auto push_key = [&inputs](WORD vk, bool key_up) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    DWORD flags = key_up ? KEYEVENTF_KEYUP : 0;
    if (IsExtendedVirtualKey(vk)) {
      flags |= KEYEVENTF_EXTENDEDKEY;
    }
    in.ki.dwFlags = flags;
    in.ki.dwExtraInfo = kInjectedKeyTag;
    inputs.push_back(in);
  };

  for (WORD m : mods) push_key(m, false);
  push_key(main_vk, false);
  push_key(main_vk, true);
  for (auto it = mods.rbegin(); it != mods.rend(); ++it) {
    push_key(*it, true);
  }

  return SendInput(static_cast<UINT>(inputs.size()), inputs.data(),
                   sizeof(INPUT)) == inputs.size();
}

int ProxyModeToCycleIndex(const std::string& mode) {
  // Matches FlClash enum Mode { rule, global, direct } and updateMode().
  if (mode == "rule") return 0;
  if (mode == "global") return 1;
  if (mode == "direct") return 2;
  return -1;
}

std::mutex g_flclash_cycle_cache_mutex;
std::string g_flclash_expected_mode;
ULONGLONG g_flclash_expected_until_ms = 0;
ULONGLONG g_flclash_expected_mtime = 0;

bool TrySwitchModeViaProxyHotkey(const ClashHotkeyConfig& hotkey_cfg,
                                 const std::string& mode) {
  if (!hotkey_cfg.enabled) {
    return false;
  }

  std::string custom_direct;
  if (mode == "rule") {
    custom_direct = TrimAscii(hotkey_cfg.rule_hotkey);
  } else if (mode == "global") {
    custom_direct = TrimAscii(hotkey_cfg.global_hotkey);
  } else if (mode == "direct") {
    custom_direct = TrimAscii(hotkey_cfg.direct_hotkey);
  } else {
    return false;
  }
  const std::string custom_cycle = TrimAscii(hotkey_cfg.cycle_hotkey);

  const DetectedProxyClient client = DetectActiveProxyClient();

  // Priority 1: Direct target mode hotkey (user custom override, Clash Verge,
  // or FlClash newer direct mode hotkeys ruleMode/globalMode/directMode).
  std::string direct_combo = custom_direct;
  if (direct_combo.empty() && client.kind != ProxyClientKind::kNone &&
      client.global_hotkey_enabled) {
    if (mode == "rule") {
      direct_combo = client.rule_hotkey;
    } else if (mode == "global") {
      direct_combo = client.global_hotkey;
    } else {
      direct_combo = client.direct_hotkey;
    }
  }

  if (!direct_combo.empty()) {
    if (custom_direct.empty() && client.kind == ProxyClientKind::kNone) {
      return false;
    }
    if (!SendHotkeyCombo(direct_combo)) {
      return false;
    }
    if (client.kind == ProxyClientKind::kClashVerge) {
      for (int attempt = 0; attempt < 6; ++attempt) {
        Sleep(50);
        std::string live_mode;
        if (ReadCurrentClashYamlMode(&live_mode) && live_mode == mode) {
          return true;
        }
      }
    } else if (client.kind == ProxyClientKind::kFlClash) {
      {
        std::lock_guard<std::mutex> lock(g_flclash_cycle_cache_mutex);
        g_flclash_expected_mode = mode;
        g_flclash_expected_until_ms = GetTickCount64() + 1200;
        g_flclash_expected_mtime = client.flclash_prefs.mtime;
      }
      for (int attempt = 0; attempt < 8; ++attempt) {
        Sleep(50);
        FlClashPrefs live{};
        if (ReadFlClashPrefs(client.flclash_exe_dir, &live) &&
            live.mode == mode) {
          return true;
        }
      }
    }
    return true;
  }

  // Priority 2: FlClash single cycle-mode hotkey (HotAction.mode:
  // rule -> global -> direct -> rule), required for FlClash v0.8.x and users
  // who bind only the unified "Switch Mode" shortcut.
  const std::string cycle_combo =
      !custom_cycle.empty() ? custom_cycle : client.cycle_hotkey;
  if (cycle_combo.empty() || client.kind != ProxyClientKind::kFlClash) {
    return false;
  }

  std::string cur_mode = client.flclash_prefs.mode;
  const ULONGLONG disk_mtime = client.flclash_prefs.mtime;
  {
    std::lock_guard<std::mutex> lock(g_flclash_cycle_cache_mutex);
    const ULONGLONG now_ms = GetTickCount64();
    if (now_ms < g_flclash_expected_until_ms &&
        disk_mtime == g_flclash_expected_mtime &&
        !g_flclash_expected_mode.empty()) {
      cur_mode = g_flclash_expected_mode;
    }
  }

  const int cur_idx = ProxyModeToCycleIndex(cur_mode);
  const int target_idx = ProxyModeToCycleIndex(mode);
  if (target_idx < 0) {
    return false;
  }
  if (cur_idx == target_idx) {
    return true;
  }
  // If current mode could not be read from disk yet, send 1 cycle press.
  const int steps = (cur_idx >= 0) ? ((target_idx - cur_idx + 3) % 3) : 1;
  for (int s = 0; s < steps; ++s) {
    if (!SendHotkeyCombo(cycle_combo)) {
      return false;
    }
    if (s + 1 < steps) {
      Sleep(110);
    }
  }

  {
    std::lock_guard<std::mutex> lock(g_flclash_cycle_cache_mutex);
    g_flclash_expected_mode = mode;
    g_flclash_expected_until_ms = GetTickCount64() + 1200;
    g_flclash_expected_mtime = disk_mtime;
  }

  for (int attempt = 0; attempt < 8; ++attempt) {
    Sleep(50);
    FlClashPrefs live{};
    if (ReadFlClashPrefs(client.flclash_exe_dir, &live) && live.mode == mode) {
      return true;
    }
  }
  return true;
}

// Implemented below in the external-controller REST section (WinHTTP). These
// let the proxy mode follow the real Clash runtime instead of relying only on
// optional global hotkeys + cached prefs.
bool QueryClashModeViaController(std::string* out_mode);
bool SetClashModeViaController(const std::string& mode);

void QueryClashProxyMode(const ClashHotkeyConfig& hotkey_cfg,
                         bool* out_connected,
                         std::string* out_mode) {
  if (out_connected) *out_connected = false;
  if (out_mode) out_mode->clear();
  if (!hotkey_cfg.enabled) {
    return;
  }

  const DetectedProxyClient client = DetectActiveProxyClient();
  if (client.kind == ProxyClientKind::kNone) {
    return;
  }

  // First ask the external controller (REST GET /configs): it is the ground
  // truth for the running core and works even when FlClash/Verge global
  // hotkeys are unbound.
  std::string controller_mode;
  if (QueryClashModeViaController(&controller_mode) &&
      !controller_mode.empty()) {
    if (out_connected) *out_connected = true;
    if (out_mode) *out_mode = std::move(controller_mode);
    return;
  }

  if (out_connected) *out_connected = true;

  if (client.kind == ProxyClientKind::kClashVerge) {
    std::string yaml_mode;
    if (ReadCurrentClashYamlMode(&yaml_mode)) {
      if (out_mode) *out_mode = std::move(yaml_mode);
    }
  } else if (client.kind == ProxyClientKind::kFlClash) {
    std::string mode = client.flclash_prefs.mode;
    {
      std::lock_guard<std::mutex> lock(g_flclash_cycle_cache_mutex);
      const ULONGLONG now_ms = GetTickCount64();
      if (now_ms < g_flclash_expected_until_ms &&
          client.flclash_prefs.mtime == g_flclash_expected_mtime &&
          !g_flclash_expected_mode.empty()) {
        mode = g_flclash_expected_mode;
      }
    }
    if (out_mode && !mode.empty()) {
      *out_mode = std::move(mode);
    }
  }
}

}  // namespace

ControlCenterSnapshot QueryControlCenterSnapshot(
    const ClashHotkeyConfig& clash_hotkeys) {
  ControlCenterSnapshot snap{};
  QueryAudioDevices(&snap.audio_devices);
  snap.ethernet_connected = QueryEthernetConnected();
  QueryWifiInfo(&snap.wifi_available, &snap.wifi_connected, &snap.wifi_ssid,
                &snap.wifi_signal);

  bool radio_wifi_avail = false;
  bool radio_wifi_on = false;
  QueryWinRtRadios(&radio_wifi_avail, &radio_wifi_on, &snap.bluetooth_available,
                   &snap.bluetooth_on);
  if (radio_wifi_avail) {
    snap.wifi_available = true;
    snap.wifi_radio_on = radio_wifi_on;
  } else {
    snap.wifi_radio_on = snap.wifi_connected;
  }

  QueryClashProxyMode(clash_hotkeys, &snap.clash_connected, &snap.clash_mode);

  SYSTEM_POWER_STATUS sps{};
  if (GetSystemPowerStatus(&sps)) {
    snap.ac_online = (sps.ACLineStatus != 0);
    snap.has_battery =
        (sps.BatteryFlag != 128 && sps.BatteryFlag != 255 &&
         sps.BatteryLifePercent <= 100);
    snap.battery_percent =
        snap.has_battery ? static_cast<int>(sps.BatteryLifePercent) : 100;
  }
  return snap;
}

bool SetWifiRadioEnabled(bool enabled) {
  return SetWinRtRadioKindState(
      ABI::Windows::Devices::Radios::RadioKind_WiFi, enabled);
}

bool SetBluetoothRadioEnabled(bool enabled) {
  return SetWinRtRadioKindState(
      ABI::Windows::Devices::Radios::RadioKind_Bluetooth, enabled);
}

bool SetClashProxyMode(const ClashHotkeyConfig& clash_hotkeys,
                       const std::string& mode) {
  if (mode != "rule" && mode != "global" && mode != "direct") {
    return false;
  }
  // Preferred path: external controller REST PATCH /configs {mode}. Works with
  // FlClash / Clash Verge Rev even when no global hotkey is registered.
  if (SetClashModeViaController(mode)) {
    return true;
  }
  // Legacy fallback: simulate the configured global hotkey + verify prefs.
  return TrySwitchModeViaProxyHotkey(clash_hotkeys, mode);
}

ClashVergeHotkeyInfo QueryClashVergeHotkeyInfo() {
  const DetectedProxyClient client = DetectActiveProxyClient();
  ClashVergeHotkeyInfo info{};
  info.clash_running = (client.kind != ProxyClientKind::kNone);
  info.global_hotkey_enabled = client.global_hotkey_enabled;
  info.uipi_blocked = client.uipi_blocked;
  if (client.kind == ProxyClientKind::kClashVerge) {
    info.client_name = "Clash Verge";
  } else if (client.kind == ProxyClientKind::kFlClash) {
    info.client_name = "FlClash";
  }
  info.rule_hotkey = client.rule_hotkey;
  info.global_hotkey = client.global_hotkey;
  info.direct_hotkey = client.direct_hotkey;
  info.cycle_hotkey = client.cycle_hotkey;
  return info;
}

// ---------------------------------------------------------------------------
// Clash linked proxy panel: external controller REST API (WinHTTP) +
// FlClash runtime YAML / SQLite profile store fallback.
// ---------------------------------------------------------------------------
namespace {

std::wstring GetFlClashDataDir() {
  PWSTR appdata = nullptr;
  if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr,
                                  &appdata)) ||
      !appdata) {
    return {};
  }
  std::wstring dir = std::wstring(appdata) + L"\\com.follow\\clash";
  CoTaskMemFree(appdata);
  return dir;
}

int HexDigitValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

void AppendUtf8CodePoint(std::string* out, uint32_t cp) {
  if (!out) return;
  if (cp <= 0x7Fu) {
    out->push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FFu) {
    out->push_back(static_cast<char>(0xC0u | (cp >> 6)));
    out->push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  } else if (cp <= 0xFFFFu) {
    out->push_back(static_cast<char>(0xE0u | (cp >> 12)));
    out->push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
    out->push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  } else if (cp <= 0x10FFFFu) {
    out->push_back(static_cast<char>(0xF0u | (cp >> 18)));
    out->push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
    out->push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
    out->push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  }
}

// Decodes a YAML double-quoted scalar body, including \UXXXXXXXX emoji escapes
// that FlClash/mihomo emits for proxy names.
std::string UnescapeYamlDoubleQuoted(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (c != '\\' || i + 1 >= s.size()) {
      out.push_back(c);
      continue;
    }
    const char esc = s[++i];
    switch (esc) {
      case 'n':
        out.push_back('\n');
        break;
      case 'r':
        out.push_back('\r');
        break;
      case 't':
        out.push_back('\t');
        break;
      case '"':
        out.push_back('"');
        break;
      case '\\':
        out.push_back('\\');
        break;
      case '/':
        out.push_back('/');
        break;
      case '0':
        out.push_back('\0');
        break;
      case 'x':
      case 'u':
      case 'U': {
        const size_t digits = (esc == 'x') ? 2u : ((esc == 'u') ? 4u : 8u);
        if (i + digits < s.size()) {
          uint32_t cp = 0;
          bool ok = true;
          for (size_t k = 1; k <= digits; ++k) {
            const int hv = HexDigitValue(s[i + k]);
            if (hv < 0) {
              ok = false;
              break;
            }
            cp = (cp << 4) | static_cast<uint32_t>(hv);
          }
          if (ok) {
            AppendUtf8CodePoint(&out, cp);
            i += digits;
            break;
          }
        }
        out.push_back(esc);
        break;
      }
      default:
        out.push_back(esc);
        break;
    }
  }
  return out;
}

std::string ParseYamlScalarText(const std::string& raw) {
  std::string v = TrimAscii(raw);
  if (v.empty()) return {};
  if (v.front() == '"') {
    size_t end = v.size();
    for (size_t i = 1; i < v.size(); ++i) {
      if (v[i] == '\\') {
        ++i;
        continue;
      }
      if (v[i] == '"') {
        end = i;
        break;
      }
    }
    return UnescapeYamlDoubleQuoted(v.substr(1, end > 0 ? end - 1 : 0));
  }
  if (v.front() == '\'') {
    size_t end = v.size();
    for (size_t i = 1; i < v.size(); ++i) {
      if (v[i] == '\'') {
        if (i + 1 < v.size() && v[i + 1] == '\'') {
          ++i;
          continue;
        }
        end = i;
        break;
      }
    }
    const std::string inner =
        v.substr(1, end > 0 ? end - 1 : 0);
    std::string out;
    out.reserve(inner.size());
    for (size_t i = 0; i < inner.size(); ++i) {
      if (inner[i] == '\'' && i + 1 < inner.size() && inner[i + 1] == '\'') {
        out.push_back('\'');
        ++i;
      } else {
        out.push_back(inner[i]);
      }
    }
    return out;
  }
  const size_t comment = v.find(" #");
  if (comment != std::string::npos) {
    v = TrimAscii(v.substr(0, comment));
  }
  const size_t tab_comment = v.find("\t#");
  if (tab_comment != std::string::npos) {
    v = TrimAscii(v.substr(0, tab_comment));
  }
  return v;
}

std::vector<std::string> ParseYamlFlowStringList(const std::string& inner) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < inner.size()) {
    while (i < inner.size() &&
           (inner[i] == ',' ||
            std::isspace(static_cast<unsigned char>(inner[i])))) {
      ++i;
    }
    if (i >= inner.size()) break;
    if (inner[i] == '"' || inner[i] == '\'') {
      const char quote = inner[i];
      size_t j = i + 1;
      while (j < inner.size()) {
        if (quote == '"' && inner[j] == '\\' && j + 1 < inner.size()) {
          j += 2;
          continue;
        }
        if (inner[j] == quote) {
          if (quote == '\'' && j + 1 < inner.size() &&
              inner[j + 1] == '\'') {
            j += 2;
            continue;
          }
          break;
        }
        ++j;
      }
      const std::string item =
          ParseYamlScalarText(inner.substr(i, j - i + 1));
      if (!item.empty()) out.push_back(item);
      i = (j < inner.size()) ? j + 1 : inner.size();
    } else {
      size_t j = inner.find(',', i);
      if (j == std::string::npos) j = inner.size();
      const std::string item =
          ParseYamlScalarText(inner.substr(i, j - i));
      if (!item.empty()) out.push_back(item);
      i = j + 1;
    }
  }
  return out;
}

bool ReadYamlTopLevelScalar(const std::wstring& path,
                            const char* key,
                            std::string* out) {
  if (path.empty() || !key || !out) return false;
  out->clear();
  std::string content;
  if (!ReadTextFileWithShareRetry(path, 8 * 1024 * 1024, &content)) {
    return false;
  }
  const size_t klen = std::strlen(key);
  size_t pos = 0;
  while (pos < content.size()) {
    const size_t eol = content.find('\n', pos);
    std::string line = (eol == std::string::npos)
                           ? content.substr(pos)
                           : content.substr(pos, eol - pos);
    pos = (eol == std::string::npos) ? content.size() : (eol + 1);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.size() <= klen || line.compare(0, klen, key) != 0) continue;
    if (line[klen] != ':') continue;
    const std::string value = ParseYamlScalarText(line.substr(klen + 1));
    if (!value.empty()) {
      *out = value;
      return true;
    }
  }
  return false;
}

struct YamlProxyGroup {
  std::string name;
  std::string type;
  std::vector<std::string> proxies;
};

bool ParseFlClashConfigGroups(const std::wstring& yaml_path,
                              std::vector<YamlProxyGroup>* out_groups) {
  if (!out_groups) return false;
  out_groups->clear();
  std::string content;
  if (!ReadTextFileWithShareRetry(yaml_path, 8 * 1024 * 1024, &content)) {
    return false;
  }
  bool in_groups = false;
  bool in_proxies = false;
  YamlProxyGroup current{};
  bool has_current = false;

  auto flush = [&]() {
    if (has_current && !current.name.empty()) {
      out_groups->push_back(std::move(current));
    }
    current = YamlProxyGroup{};
    has_current = false;
  };

  size_t pos = 0;
  while (pos < content.size()) {
    const size_t eol = content.find('\n', pos);
    std::string line = (eol == std::string::npos)
                           ? content.substr(pos)
                           : content.substr(pos, eol - pos);
    pos = (eol == std::string::npos) ? content.size() : (eol + 1);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;

    const bool indented =
        line[0] == ' ' || line[0] == '\t';
    if (!indented) {
      const bool is_groups = line.rfind("proxy-groups:", 0) == 0;
      if (in_groups && !is_groups) {
        flush();
      }
      in_groups = is_groups;
      in_proxies = false;
      continue;
    }
    if (!in_groups) continue;

    size_t indent = 0;
    while (indent < line.size() && line[indent] == ' ') ++indent;
    const std::string trimmed = TrimAscii(line);
    if (trimmed.empty() || trimmed[0] == '#') continue;

    if (indent == 2 && trimmed.rfind("- ", 0) == 0) {
      flush();
      has_current = true;
      const std::string rest = TrimAscii(trimmed.substr(2));
      if (rest.rfind("name:", 0) == 0) {
        current.name = ParseYamlScalarText(rest.substr(5));
      }
      in_proxies = false;
    } else if (indent == 4 && has_current) {
      if (trimmed.rfind("name:", 0) == 0) {
        current.name = ParseYamlScalarText(trimmed.substr(5));
        in_proxies = false;
      } else if (trimmed.rfind("type:", 0) == 0) {
        current.type = ParseYamlScalarText(trimmed.substr(5));
        for (char& ch : current.type) {
          ch = static_cast<char>(
              std::tolower(static_cast<unsigned char>(ch)));
        }
        if (current.type.size() > 24) current.type.resize(24);
        in_proxies = false;
      } else if (trimmed.rfind("proxies:", 0) == 0) {
        const std::string rest = TrimAscii(trimmed.substr(8));
        if (rest.size() >= 2 && rest.front() == '[') {
          const size_t close = rest.rfind(']');
          const std::string inner =
              rest.substr(1, close != std::string::npos && close > 1
                                 ? close - 1
                                 : rest.size() - 1);
          const auto items = ParseYamlFlowStringList(inner);
          current.proxies.insert(current.proxies.end(), items.begin(),
                                 items.end());
          in_proxies = false;
        } else {
          in_proxies = rest.empty();
        }
      } else {
        in_proxies = false;
      }
    } else if (indent >= 6 && in_proxies && trimmed.rfind("- ", 0) == 0) {
      const std::string item = ParseYamlScalarText(trimmed.substr(2));
      if (!item.empty()) current.proxies.push_back(item);
    }
  }
  flush();
  return !out_groups->empty();
}

struct sqlite3;
struct sqlite3_stmt;

// Dynamically loads the inbox Windows SQLite (winsqlite3.dll) so the runner
// links no third-party database dependency.
class WinSqliteApi {
 public:
  using OpenV2Fn = int (*)(const char*, sqlite3**, int, const char*);
  using CloseFn = int (*)(sqlite3*);
  using PrepareV2Fn = int (*)(sqlite3*, const char*, int, sqlite3_stmt**, const char**);
  using StepFn = int (*)(sqlite3_stmt*);
  using FinalizeFn = int (*)(sqlite3_stmt*);
  using ColumnTextFn = const unsigned char* (*)(sqlite3_stmt*, int);
  using ColumnBytesFn = int (*)(sqlite3_stmt*, int);
  using BindTextFn = int (*)(sqlite3_stmt*, int, const char*, int, void (*)(void*));
  using BindInt64Fn = int (*)(sqlite3_stmt*, int, int64_t);
  using BusyTimeoutFn = int (*)(sqlite3*, int);
  using ChangesFn = int (*)(sqlite3*);
  using ColumnInt64Fn = int64_t (*)(sqlite3_stmt*, int);

  HMODULE module = nullptr;
  OpenV2Fn open_v2 = nullptr;
  CloseFn close = nullptr;
  PrepareV2Fn prepare_v2 = nullptr;
  StepFn step = nullptr;
  FinalizeFn finalize = nullptr;
  ColumnTextFn column_text = nullptr;
  ColumnBytesFn column_bytes = nullptr;
  BindTextFn bind_text = nullptr;
  BindInt64Fn bind_int64 = nullptr;
  BusyTimeoutFn busy_timeout = nullptr;
  ChangesFn changes = nullptr;
  ColumnInt64Fn column_int64 = nullptr;

  bool Load() {
    if (module) return true;
    module = LoadLibraryW(L"winsqlite3.dll");
    if (!module) return false;
    auto load = [this](const char* name, auto* dst) -> bool {
      FARPROC proc = GetProcAddress(module, name);
      if (!proc) return false;
      *reinterpret_cast<FARPROC*>(dst) = proc;
      return true;
    };
    return load("sqlite3_open_v2", &open_v2) &&
           load("sqlite3_close", &close) &&
           load("sqlite3_prepare_v2", &prepare_v2) &&
           load("sqlite3_step", &step) &&
           load("sqlite3_finalize", &finalize) &&
           load("sqlite3_column_text", &column_text) &&
           load("sqlite3_column_bytes", &column_bytes) &&
           load("sqlite3_bind_text", &bind_text) &&
           load("sqlite3_bind_int64", &bind_int64) &&
           load("sqlite3_busy_timeout", &busy_timeout) &&
           load("sqlite3_changes", &changes) &&
           load("sqlite3_column_int64", &column_int64);
  }
};

std::string ReadSqliteTextColumn(WinSqliteApi* api,
                                 sqlite3_stmt* stmt,
                                 int col) {
  const unsigned char* text = api->column_text(stmt, col);
  const int bytes = api->column_bytes(stmt, col);
  if (!text || bytes <= 0) return {};
  return std::string(reinterpret_cast<const char*>(text),
                     static_cast<size_t>(bytes));
}

bool FlClashReadProfile(int64_t profile_id,
                        int64_t* out_id,
                        std::string* out_selected_map,
                        std::string* out_subscription_info,
                        std::string* out_current_group) {
  if (out_id) *out_id = 0;
  if (out_selected_map) out_selected_map->clear();
  if (out_subscription_info) out_subscription_info->clear();
  if (out_current_group) out_current_group->clear();

  WinSqliteApi api;
  if (!api.Load()) return false;
  const std::wstring db_path = GetFlClashDataDir() + L"\\database.sqlite";
  if (GetFileAttributesW(db_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
    return false;
  }
  const std::string db_utf8 = WideToUtf8Local(db_path);
  sqlite3* db = nullptr;
  // SQLITE_OPEN_READWRITE(2) | SQLITE_OPEN_URI(0x40)
  if (api.open_v2(db_utf8.c_str(), &db, 2 | 0x40, nullptr) != 0 || !db) {
    return false;
  }
  api.busy_timeout(db, 600);

  sqlite3_stmt* stmt = nullptr;
  const char* sql_with_id =
      "SELECT id, selected_map, subscription_info, current_group_name "
      "FROM profiles WHERE id = ?1 LIMIT 1";
  const char* sql_first =
      "SELECT id, selected_map, subscription_info, current_group_name "
      "FROM profiles ORDER BY \"order\" ASC LIMIT 1";
  const bool use_id = profile_id != 0;
  int rc = api.prepare_v2(db, use_id ? sql_with_id : sql_first, -1, &stmt,
                          nullptr);
  if (rc != 0 || !stmt) {
    api.close(db);
    return false;
  }
  if (use_id) {
    api.bind_int64(stmt, 1, profile_id);
  }
  bool ok = false;
  if (api.step(stmt) == 100) {  // SQLITE_ROW
    if (out_id) *out_id = api.column_int64(stmt, 0);
    if (out_selected_map) *out_selected_map = ReadSqliteTextColumn(&api, stmt, 1);
    if (out_subscription_info) {
      *out_subscription_info = ReadSqliteTextColumn(&api, stmt, 2);
    }
    if (out_current_group) {
      *out_current_group = ReadSqliteTextColumn(&api, stmt, 3);
    }
    ok = true;
  }
  api.finalize(stmt);
  api.close(db);
  return ok;
}

bool FlClashWriteSelectedMap(int64_t profile_id,
                             const std::string& selected_map_json) {
  if (profile_id == 0) return false;
  WinSqliteApi api;
  if (!api.Load()) return false;
  const std::wstring db_path = GetFlClashDataDir() + L"\\database.sqlite";
  const std::string db_utf8 = WideToUtf8Local(db_path);
  sqlite3* db = nullptr;
  if (api.open_v2(db_utf8.c_str(), &db, 2 | 0x40, nullptr) != 0 || !db) {
    return false;
  }
  api.busy_timeout(db, 1500);
  sqlite3_stmt* stmt = nullptr;
  const char* sql = "UPDATE profiles SET selected_map = ?1 WHERE id = ?2";
  bool ok = false;
  if (api.prepare_v2(db, sql, -1, &stmt, nullptr) == 0 && stmt) {
    const int len = static_cast<int>(selected_map_json.size());
    // SQLITE_TRANSIENT (-1 destructor) makes sqlite copy the bound text.
    api.bind_text(stmt, 1, selected_map_json.c_str(), len,
                  reinterpret_cast<void (*)(void*)>(-1));
    api.bind_int64(stmt, 2, profile_id);
    if (api.step(stmt) == 101 && api.changes(db) > 0) {  // SQLITE_DONE
      ok = true;
    }
    api.finalize(stmt);
  }
  api.close(db);
  return ok;
}

bool IsLoopbackHost(const std::string& host) {
  return host == "127.0.0.1" || host == "localhost" || host == "::1" ||
         host == "[::1]";
}

// Normalizes "127.0.0.1:9097" / ":9097" / "http://127.0.0.1:9097" into a
// loopback-only base URL. Returns empty for non-local hosts.
std::string NormalizeControllerBaseUrl(std::string raw) {
  raw = TrimAscii(std::move(raw));
  if (raw.empty()) return {};
  for (char& ch : raw) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  if (raw.rfind("https://", 0) == 0) return {};  // local controllers are HTTP
  if (raw.rfind("http://", 0) == 0) raw = raw.substr(7);
  const size_t slash = raw.find('/');
  if (slash != std::string::npos) raw = raw.substr(0, slash);
  if (raw.empty()) return {};
  std::string host;
  std::string port;
  if (raw.front() == ':') {
    host = "127.0.0.1";
    port = raw.substr(1);
  } else {
    const size_t colon = raw.rfind(':');
    if (colon == std::string::npos) {
      host = raw;
      port = "9090";
    } else {
      host = raw.substr(0, colon);
      port = raw.substr(colon + 1);
    }
  }
  if (host == "0.0.0.0" || host == "::" || host == "[::]" || host.empty()) {
    host = "127.0.0.1";
  }
  if (!IsLoopbackHost(host)) return {};
  for (char ch : port) {
    if (!std::isdigit(static_cast<unsigned char>(ch))) return {};
  }
  if (port.empty() || port.size() > 5) return {};
  if (host == "::1") host = "[::1]";
  return "http://" + host + ":" + port;
}

struct HttpClientResponse {
  int status = 0;
  std::string body;
};

// Minimal loopback-only HTTP/1.1 client over WinHTTP.
bool HttpRequestLocal(const std::string& base_url,
                      const std::string& method,
                      const std::string& path_and_query,
                      const std::string& secret,
                      const std::string& body,
                      HttpClientResponse* out) {
  if (!out) return false;
  *out = HttpClientResponse{};
  if (base_url.rfind("http://", 0) != 0) return false;
  std::string authority = base_url.substr(7);
  std::string host = authority;
  INTERNET_PORT port = INTERNET_DEFAULT_HTTP_PORT;
  const size_t colon = authority.rfind(':');
  if (colon != std::string::npos) {
    host = authority.substr(0, colon);
    const int p = std::atoi(authority.substr(colon + 1).c_str());
    if (p <= 0 || p > 65535) return false;
    port = static_cast<INTERNET_PORT>(p);
  }
  if (!IsLoopbackHost(host)) return false;

  const std::wstring whost = Utf8ToWideLocal(host);
  HINTERNET session = WinHttpOpen(L"LiquidGlassTaskbar/1.0",
                                  WINHTTP_ACCESS_TYPE_NO_PROXY,
                                  WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) return false;
  WinHttpSetTimeouts(session, 500, 500, 1200, 1200);
  HINTERNET connect = WinHttpConnect(session, whost.c_str(), port, 0);
  if (!connect) {
    WinHttpCloseHandle(session);
    return false;
  }
  const std::wstring wmethod = Utf8ToWideLocal(method);
  const std::wstring wpath = Utf8ToWideLocal(path_and_query);
  HINTERNET request = WinHttpOpenRequest(
      connect, wmethod.c_str(), wpath.c_str(), nullptr, WINHTTP_NO_REFERER,
      WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
  if (!request) {
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return false;
  }

  std::wstring headers;
  if (!secret.empty()) {
    headers = L"Authorization: Bearer " + Utf8ToWideLocal(secret) + L"\r\n";
  }
  if (!body.empty()) {
    headers += L"Content-Type: application/json\r\n";
  }
  const DWORD body_len = static_cast<DWORD>(body.size());
  const BOOL sent = WinHttpSendRequest(
      request,
      headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
      headers.empty() ? 0 : static_cast<DWORD>(headers.size()),
      body.empty() ? WINHTTP_NO_REQUEST_DATA
                   : const_cast<char*>(body.data()),
      body_len, body_len, 0);
  bool ok = sent && WinHttpReceiveResponse(request, nullptr);
  if (ok) {
    DWORD status = 0;
    DWORD status_size = sizeof(status);
    if (WinHttpQueryHeaders(
            request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
            WINHTTP_NO_HEADER_INDEX)) {
      out->status = static_cast<int>(status);
    }
    std::string response_body;
    for (;;) {
      DWORD avail = 0;
      if (!WinHttpQueryDataAvailable(request, &avail)) break;
      if (avail == 0) break;
      if (response_body.size() + avail > 4 * 1024 * 1024) break;
      std::string chunk(avail, '\0');
      DWORD read = 0;
      if (!WinHttpReadData(request, chunk.data(), avail, &read) || read == 0) {
        break;
      }
      response_body.append(chunk.data(), read);
    }
    out->body = std::move(response_body);
  }
  WinHttpCloseHandle(request);
  WinHttpCloseHandle(connect);
  WinHttpCloseHandle(session);
  return ok;
}

std::string PercentEncodePathSegment(const std::string& in) {
  static const char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(in.size() * 3);
  for (unsigned char ch : in) {
    if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
        (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' ||
        ch == '~') {
      out.push_back(static_cast<char>(ch));
    } else {
      out.push_back('%');
      out.push_back(kHex[(ch >> 4) & 0xF]);
      out.push_back(kHex[ch & 0xF]);
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// Manual external-controller override entered from the proxy panel ("填写控制
// 密钥"). Stored locally at %LOCALAPPDATA%\LiquidGlassTaskbar\clash_controller.json
// and preferred over auto-detected FlClash / Clash Verge controller settings.
// ---------------------------------------------------------------------------
struct ClashControllerOverride {
  bool set = false;
  std::string controller;
  std::string secret;
};

std::wstring GetShellPanelsAppDataDir() {
  wchar_t local_app[MAX_PATH] = {};
  const DWORD len =
      GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, ARRAYSIZE(local_app));
  if (len > 0 && len < ARRAYSIZE(local_app)) {
    std::wstring dir =
        std::wstring(local_app, len) + L"\\LiquidGlassTaskbar";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
  }
  return {};
}

std::wstring GetClashControllerOverridePath() {
  const std::wstring dir = GetShellPanelsAppDataDir();
  if (dir.empty()) return {};
  return dir + L"\\clash_controller.json";
}

ClashControllerOverride ReadClashControllerOverride() {
  ClashControllerOverride out{};
  const std::wstring path = GetClashControllerOverridePath();
  if (path.empty()) return out;
  std::string raw;
  if (!ReadTextFileWithShareRetry(path, 16 * 1024, &raw)) return out;
  lg_json::Value root;
  if (!lg_json::Parse(raw, &root) || !root.IsObject()) return out;
  bool enabled = false;
  if (!root.GetBool("enabled", &enabled) || !enabled) return out;
  std::string controller;
  std::string secret;
  root.GetString("controller", &controller);
  root.GetString("secret", &secret);
  out.controller = TrimAscii(std::move(controller));
  out.secret = TrimAscii(std::move(secret));
  out.set = true;
  return out;
}

bool WriteClashControllerOverride(const std::string& controller,
                                  const std::string& secret) {
  const std::wstring path = GetClashControllerOverridePath();
  if (path.empty()) return false;
  lg_json::Value root = lg_json::Value::Object();
  root.Set("enabled", lg_json::Value::Bool(true));
  root.Set("controller", lg_json::Value::String(controller));
  root.Set("secret", lg_json::Value::String(secret));
  const std::string json = lg_json::Serialize(root);
  const std::wstring tmp_path = path + L".tmp";
  HANDLE file = CreateFileW(tmp_path.c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const BOOL ok = WriteFile(file, json.data(), static_cast<DWORD>(json.size()),
                            &written, nullptr);
  CloseHandle(file);
  if (!ok || written != json.size()) {
    DeleteFileW(tmp_path.c_str());
    return false;
  }
  return MoveFileExW(tmp_path.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

void ClearClashControllerOverride() {
  const std::wstring path = GetClashControllerOverridePath();
  if (!path.empty()) DeleteFileW(path.c_str());
}

std::string DisplayControllerAddress(const std::string& base_url) {
  std::string out = base_url;
  if (out.rfind("http://", 0) == 0) out = out.substr(7);
  while (!out.empty() && out.back() == '/') out.pop_back();
  return out;
}

struct ClashControllerEndpoint {
  std::string base_url;
  std::string secret;
  bool valid() const { return !base_url.empty(); }
};

struct ClashControllerProbe {
  bool reachable = false;
  std::string version;
  std::string message;
};

// Probes GET /version on a loopback controller with the provided secret.
ClashControllerProbe ProbeClashController(const std::string& controller,
                                          const std::string& secret) {
  ClashControllerProbe out{};
  const std::string raw =
      controller.empty() ? std::string("127.0.0.1:9090") : controller;
  const std::string base = NormalizeControllerBaseUrl(raw);
  if (base.empty()) {
    out.message = "invalid_address";
    return out;
  }
  HttpClientResponse resp;
  const bool ok = HttpRequestLocal(base, "GET", "/version", secret, "", &resp);
  if (!ok) {
    out.message = "unreachable";
    return out;
  }
  if (resp.status == 401 || resp.status == 403) {
    out.message = "unauthorized";
    return out;
  }
  if (resp.status != 200) {
    out.message = "http_" + std::to_string(resp.status);
    return out;
  }
  out.reachable = true;
  out.message = "ok";
  lg_json::Value body;
  if (lg_json::Parse(resp.body, &body) && body.IsObject()) {
    body.GetString("version", &out.version);
  }
  return out;
}

ClashControllerEndpoint ResolveClashController(
    const DetectedProxyClient& client,
    bool allow_override = true) {
  ClashControllerEndpoint ep{};
  auto assign = [&ep](const std::string& controller, const std::string& secret) {
    const std::string base = NormalizeControllerBaseUrl(controller);
    if (base.empty()) return;
    ep.base_url = base;
    ep.secret = secret;
  };

  // 0) Explicit manual override saved from the proxy panel takes priority.
  if (allow_override) {
    const ClashControllerOverride override_cfg = ReadClashControllerOverride();
    if (override_cfg.set) {
      assign(override_cfg.controller.empty() ? "127.0.0.1:9090"
                                             : override_cfg.controller,
             override_cfg.secret);
      if (ep.valid()) return ep;
    }
  }

  if (!client.flclash_prefs.external_controller.empty()) {
    assign(client.flclash_prefs.external_controller, client.flclash_prefs.secret);
    if (ep.valid()) return ep;
  }

  const std::wstring flclash_cfg = GetFlClashDataDir() + L"\\config.yaml";
  std::string controller;
  std::string secret;
  if (ReadYamlTopLevelScalar(flclash_cfg, "external-controller", &controller)) {
    ReadYamlTopLevelScalar(flclash_cfg, "secret", &secret);
    assign(controller, secret);
    if (ep.valid()) return ep;
  }

  const std::wstring verge_dir = GetClashVergeConfigDir();
  if (!verge_dir.empty()) {
    const std::wstring candidates[3] = {
        verge_dir + L"\\clash-verge.yaml", verge_dir + L"\\verge.yaml",
        verge_dir + L"\\config.yaml"};
    for (const std::wstring& yaml_path : candidates) {
      controller.clear();
      secret.clear();
      if (!ReadYamlTopLevelScalar(yaml_path, "external-controller",
                                  &controller)) {
        continue;
      }
      ReadYamlTopLevelScalar(yaml_path, "secret", &secret);
      assign(controller, secret);
      if (ep.valid()) return ep;
    }
  }
  return ep;
}

// Ordered list of controller endpoints to try: the saved manual override
// first, then the auto-detected controller from FlClash / Clash Verge configs.
// A stale or mistyped override (for example FlClash's mixed-port 7890 instead
// of the external controller 9090) therefore can never take proxy control
// offline as long as the real controller is discoverable.
std::vector<ClashControllerEndpoint> ControllerEndpointsToTry(
    const DetectedProxyClient& client) {
  std::vector<ClashControllerEndpoint> eps;
  auto add = [&eps](const ClashControllerEndpoint& ep) {
    if (!ep.valid()) return;
    const std::string norm = NormalizeControllerBaseUrl(ep.base_url);
    for (const ClashControllerEndpoint& existing : eps) {
      if (NormalizeControllerBaseUrl(existing.base_url) == norm &&
          existing.secret == ep.secret) {
        return;
      }
    }
    eps.push_back(ep);
  };
  add(ResolveClashController(client));
  add(ResolveClashController(client, /*allow_override=*/false));
  return eps;
}

bool QueryClashModeAtEndpoint(const ClashControllerEndpoint& ep,
                              std::string* out_mode) {
  if (out_mode) out_mode->clear();
  if (!ep.valid()) return false;
  HttpClientResponse resp;
  if (!HttpRequestLocal(ep.base_url, "GET", "/configs", ep.secret, "", &resp) ||
      resp.status != 200) {
    return false;
  }
  lg_json::Value root;
  if (!lg_json::Parse(resp.body, &root) || !root.IsObject()) return false;
  std::string mode;
  if (!root.GetString("mode", &mode) || mode.empty()) return false;
  if (out_mode) *out_mode = mode;
  return true;
}

bool QueryClashModeViaController(std::string* out_mode) {
  if (out_mode) out_mode->clear();
  const DetectedProxyClient client = DetectActiveProxyClient();
  if (client.kind == ProxyClientKind::kNone) return false;
  for (const ClashControllerEndpoint& ep : ControllerEndpointsToTry(client)) {
    if (QueryClashModeAtEndpoint(ep, out_mode)) return true;
  }
  return false;
}

bool SetClashModeViaController(const std::string& mode) {
  if (mode != "rule" && mode != "global" && mode != "direct") return false;
  const DetectedProxyClient client = DetectActiveProxyClient();
  if (client.kind == ProxyClientKind::kNone) return false;
  lg_json::Value body = lg_json::Value::Object();
  body.Set("mode", lg_json::Value::String(mode));
  const std::string payload = lg_json::Serialize(body);
  for (const ClashControllerEndpoint& ep : ControllerEndpointsToTry(client)) {
    HttpClientResponse resp;
    if (!HttpRequestLocal(ep.base_url, "PATCH", "/configs", ep.secret, payload,
                          &resp)) {
      continue;
    }
    if (resp.status < 200 || resp.status >= 300) continue;
    // Confirm the core really switched (guards against silently ignored
    // writes) on the same endpoint before declaring success.
    std::string now_mode;
    if (!QueryClashModeAtEndpoint(ep, &now_mode) || now_mode.empty()) {
      return true;
    }
    if (now_mode == mode) return true;
  }
  return false;
}

void ParseTrafficJson(const std::string& json_text, ClashTrafficInfo* out) {
  if (!out) return;
  *out = ClashTrafficInfo{};
  if (json_text.empty()) return;
  lg_json::Value v;
  if (!lg_json::Parse(json_text, &v) || !v.IsObject()) return;
  double upload = 0.0;
  double download = 0.0;
  double total = 0.0;
  double expire = 0.0;
  v.GetNumber("upload", &upload);
  v.GetNumber("download", &download);
  v.GetNumber("total", &total);
  v.GetNumber("expire", &expire);
  if (upload < 0.0) upload = 0.0;
  if (download < 0.0) download = 0.0;
  if (total <= 0.0 && upload <= 0.0 && download <= 0.0) return;
  out->available = true;
  out->upload_bytes = static_cast<int64_t>(upload);
  out->download_bytes = static_cast<int64_t>(download);
  out->total_bytes = static_cast<int64_t>(total);
  out->expire_sec = static_cast<int64_t>(expire);
}

bool ParseControllerProxies(const std::string& json_text,
                            std::vector<ClashProxyGroupInfo>* out_groups) {
  if (!out_groups) return false;
  lg_json::Value root;
  if (!lg_json::Parse(json_text, &root) || !root.IsObject()) return false;
  const lg_json::Value* proxies = root.Find("proxies");
  if (!proxies || !proxies->IsObject()) return false;

  std::vector<ClashProxyGroupInfo> ordered;
  std::vector<ClashProxyGroupInfo> global_last;
  for (const lg_json::Member& member : proxies->AsObject()) {
    const lg_json::Value& p = member.value;
    if (!p.IsObject()) continue;
    const lg_json::Value* all = p.Find("all");
    if (!all || !all->IsArray()) continue;
    ClashProxyGroupInfo g{};
    std::string name;
    std::string type;
    std::string now;
    p.GetString("name", &name);
    if (name.empty()) name = member.key;
    p.GetString("type", &type);
    p.GetString("now", &now);
    g.name = name;
    g.type = type;
    g.selected = now;
    for (const lg_json::Value& n : all->AsArray()) {
      if (!n.IsString()) continue;
      ClashProxyNodeInfo node{};
      node.name = n.AsString();
      node.selected = (!now.empty() && node.name == now);
      g.nodes.push_back(std::move(node));
    }
    if (g.nodes.empty()) continue;
    if (name == "GLOBAL") {
      global_last.push_back(std::move(g));
    } else {
      ordered.push_back(std::move(g));
    }
  }
  ordered.insert(ordered.end(), std::make_move_iterator(global_last.begin()),
                 std::make_move_iterator(global_last.end()));
  *out_groups = std::move(ordered);
  return !out_groups->empty();
}

// Clash's GET /proxies returns its map sorted alphabetically by key, whereas
// FlClash displays proxy groups in the active profile's `proxy-groups` order.
// Re-shuffle the controller groups to match that YAML order so the panel list
// mirrors FlClash. GLOBAL stays last, and groups absent from the YAML keep
// their relative order after configured groups.
void ReorderFlClashGroupsByConfig(const DetectedProxyClient& client,
                                  std::vector<ClashProxyGroupInfo>* groups) {
  if (!groups || groups->size() < 2 ||
      client.kind != ProxyClientKind::kFlClash) {
    return;
  }
  std::vector<YamlProxyGroup> yaml_groups;
  const std::wstring cfg_path = GetFlClashDataDir() + L"\\config.yaml";
  if (!ParseFlClashConfigGroups(cfg_path, &yaml_groups) ||
      yaml_groups.empty()) {
    return;
  }
  auto rank_of = [&yaml_groups](const std::string& name) -> int {
    if (name == "GLOBAL") return 1000000;
    for (size_t i = 0; i < yaml_groups.size(); ++i) {
      if (yaml_groups[i].name == name) return static_cast<int>(i);
    }
    return 500000;
  };
  std::stable_sort(groups->begin(), groups->end(),
                   [&rank_of](const ClashProxyGroupInfo& a,
                              const ClashProxyGroupInfo& b) {
                     return rank_of(a.name) < rank_of(b.name);
                   });
}

void PopulateFlClashFileGroups(const DetectedProxyClient& client,
                               const std::string& selected_map_json,
                               ClashPanelSnapshot* snap) {
  if (!snap) return;
  const std::wstring cfg_path = GetFlClashDataDir() + L"\\config.yaml";
  std::vector<YamlProxyGroup> yaml_groups;
  if (!ParseFlClashConfigGroups(cfg_path, &yaml_groups)) return;

  lg_json::Value selected_map;
  const bool has_selected_map =
      lg_json::Parse(selected_map_json, &selected_map) &&
      selected_map.IsObject();

  for (const YamlProxyGroup& yg : yaml_groups) {
    if (yg.name.empty() || yg.proxies.empty()) continue;
    // Only selector groups can be switched by the user.
    if (!yg.type.empty() && yg.type != "select") continue;
    ClashProxyGroupInfo g{};
    g.name = yg.name;
    g.type = yg.type.empty() ? "select" : yg.type;
    std::string chosen;
    if (has_selected_map) {
      selected_map.GetString(yg.name, &chosen);
    }
    if (chosen.empty() ||
        std::find(yg.proxies.begin(), yg.proxies.end(), chosen) ==
            yg.proxies.end()) {
      chosen = yg.proxies.front();
    }
    g.selected = chosen;
    for (const std::string& p : yg.proxies) {
      ClashProxyNodeInfo node{};
      node.name = p;
      node.selected = (p == chosen);
      g.nodes.push_back(std::move(node));
    }
    snap->groups.push_back(std::move(g));
  }
  (void)client;
}

}  // namespace

ClashPanelSnapshot QueryClashPanelSnapshot(const ClashHotkeyConfig& hotkeys) {
  ClashPanelSnapshot snap{};
  if (!hotkeys.enabled) {
    snap.status_message = "disabled";
    return snap;
  }

  const DetectedProxyClient client = DetectActiveProxyClient();
  if (client.kind == ProxyClientKind::kNone) {
    snap.status_message = "未检测到 Clash Verge Rev / FlClash";
    return snap;
  }
  snap.connected = true;
  snap.client_name =
      client.kind == ProxyClientKind::kClashVerge ? "Clash Verge" : "FlClash";

  bool connected_tmp = false;
  QueryClashProxyMode(hotkeys, &connected_tmp, &snap.mode);

  // FlClash profile store: subscription traffic + selected node map + id.
  std::string selected_map_json;
  std::string subscription_info_json;
  std::string current_group_name;
  int64_t profile_id = 0;
  if (client.kind == ProxyClientKind::kFlClash ||
      client.flclash_prefs.current_profile_id != 0) {
    const int64_t wanted_id = client.flclash_prefs.current_profile_id;
    if (!FlClashReadProfile(wanted_id, &profile_id, &selected_map_json,
                            &subscription_info_json, &current_group_name) &&
        wanted_id != 0) {
      FlClashReadProfile(0, &profile_id, &selected_map_json,
                         &subscription_info_json, &current_group_name);
    }
  }
  ParseTrafficJson(subscription_info_json, &snap.traffic);

  // 1) Preferred: live Clash external controller REST API (manual override
  // first, then the auto-detected controller if the override fails).
  const std::vector<ClashControllerEndpoint> eps =
      ControllerEndpointsToTry(client);
  snap.controller_configured = ReadClashControllerOverride().set;
  snap.controller_address =
      !eps.empty() ? DisplayControllerAddress(eps.front().base_url)
                   : std::string();
  for (const ClashControllerEndpoint& ep : eps) {
    HttpClientResponse version_resp;
    if (!HttpRequestLocal(ep.base_url, "GET", "/version", ep.secret, "",
                          &version_resp) ||
        version_resp.status != 200) {
      continue;
    }
    HttpClientResponse proxies_resp;
    if (!HttpRequestLocal(ep.base_url, "GET", "/proxies", ep.secret, "",
                          &proxies_resp) ||
        proxies_resp.status != 200) {
      continue;
    }
    if (ParseControllerProxies(proxies_resp.body, &snap.groups)) {
      ReorderFlClashGroupsByConfig(client, &snap.groups);
      snap.controller_available = true;
      snap.can_switch_nodes = true;
      snap.status_message = "controller";
      snap.controller_address = DisplayControllerAddress(ep.base_url);
      break;
    }
  }

  // 2) Fallback: FlClash runtime config.yaml + SQLite selected_map.
  if (snap.groups.empty() && client.kind == ProxyClientKind::kFlClash) {
    PopulateFlClashFileGroups(client, selected_map_json, &snap);
    if (!snap.groups.empty()) {
      snap.can_switch_nodes = true;
      snap.status_message = "file";
    }
  }

  if (!snap.groups.empty()) {
    bool matched_default = false;
    for (const ClashProxyGroupInfo& g : snap.groups) {
      if (!current_group_name.empty() && g.name == current_group_name) {
        snap.default_group = g.name;
        matched_default = true;
        break;
      }
    }
    if (!matched_default) {
      for (const ClashProxyGroupInfo& g : snap.groups) {
        if (g.type == "select" || g.type == "Selector") {
          snap.default_group = g.name;
          matched_default = true;
          break;
        }
      }
    }
    if (!matched_default) snap.default_group = snap.groups.front().name;
  } else if (snap.status_message.empty()) {
    snap.status_message = client.kind == ProxyClientKind::kFlClash
                              ? "未读取到代理节点，请先在 FlClash 中启用配置"
                              : "Clash 外部控制器未开启，无法读取节点";
  }
  return snap;
}

bool SetClashProxyNode(const std::string& group, const std::string& node) {
  if (group.empty() || node.empty()) return false;
  const DetectedProxyClient client = DetectActiveProxyClient();
  if (client.kind == ProxyClientKind::kNone) return false;

  // 1) Live switch through the Clash external controller (override, then
  // auto-detected controller).
  lg_json::Value body = lg_json::Value::Object();
  body.Set("name", lg_json::Value::String(node));
  const std::string payload = lg_json::Serialize(body);
  const std::string path = "/proxies/" + PercentEncodePathSegment(group);
  for (const ClashControllerEndpoint& ep : ControllerEndpointsToTry(client)) {
    HttpClientResponse resp;
    if (HttpRequestLocal(ep.base_url, "PUT", path, ep.secret, payload,
                         &resp) &&
        resp.status >= 200 && resp.status < 300) {
      return true;
    }
  }

  // 2) FlClash profile store fallback (persisted selected_map).
  if (client.kind == ProxyClientKind::kFlClash) {
    int64_t profile_id = 0;
    std::string current_map;
    std::string info;
    std::string cur_group;
    if (FlClashReadProfile(client.flclash_prefs.current_profile_id,
                           &profile_id, &current_map, &info, &cur_group) &&
        profile_id != 0) {
      lg_json::Value map;
      if (!lg_json::Parse(current_map, &map) || !map.IsObject()) {
        map = lg_json::Value::Object();
      }
      map.Set(group, lg_json::Value::String(node));
      return FlClashWriteSelectedMap(profile_id, lg_json::Serialize(map));
    }
  }
  return false;
}

ClashControllerConfigInfo QueryClashControllerConfig() {
  ClashControllerConfigInfo info{};
  const ClashControllerOverride ov = ReadClashControllerOverride();
  info.override_set = ov.set;
  info.controller = ov.controller;
  info.secret = ov.secret;
  const DetectedProxyClient client = DetectActiveProxyClient();
  const ClashControllerEndpoint ep = ResolveClashController(client);
  if (ep.valid()) {
    info.effective_controller = DisplayControllerAddress(ep.base_url);
    info.auto_detected = !ov.set;
  }
  const ClashControllerEndpoint auto_ep =
      ResolveClashController(client, /*allow_override=*/false);
  if (auto_ep.valid()) {
    info.auto_detected_controller = DisplayControllerAddress(auto_ep.base_url);
  }
  return info;
}

ClashControllerTestResult SaveClashControllerConfig(
    const std::string& controller_in,
    const std::string& secret_in,
    bool clear) {
  ClashControllerTestResult res{};
  if (clear) {
    ClearClashControllerOverride();
    res.saved = true;
    res.message = "cleared";
    return res;
  }
  const std::string controller = TrimAscii(controller_in);
  const std::string secret = TrimAscii(secret_in);
  if (!controller.empty() && NormalizeControllerBaseUrl(controller).empty()) {
    res.saved = false;
    res.message = "invalid_address";
    return res;
  }
  // Probe the entered endpoint first. A frequent mistake is typing FlClash's
  // mixed-port (e.g. 7890) instead of its external controller (9090); if the
  // entered address is unreachable but the auto-detected controller accepts
  // the same secret, silently save the working auto-detected endpoint so
  // node/mode control actually works.
  std::string save_controller = controller;
  ClashControllerProbe probe = ProbeClashController(controller, secret);
  if (!probe.reachable && !secret.empty()) {
    const DetectedProxyClient client = DetectActiveProxyClient();
    const ClashControllerEndpoint auto_ep =
        ResolveClashController(client, /*allow_override=*/false);
    if (auto_ep.valid()) {
      const std::string auto_addr = DisplayControllerAddress(auto_ep.base_url);
      const std::string entered_norm = NormalizeControllerBaseUrl(
          controller.empty() ? "127.0.0.1:9090" : controller);
      if (!auto_addr.empty() &&
          NormalizeControllerBaseUrl(auto_addr) != entered_norm) {
        const ClashControllerProbe auto_probe =
            ProbeClashController(auto_addr, secret);
        if (auto_probe.reachable) {
          save_controller = auto_addr;
          probe = auto_probe;
        }
      }
    }
  }
  if (!WriteClashControllerOverride(save_controller, secret)) {
    res.saved = false;
    res.message = "write_failed";
    return res;
  }
  res.saved = true;
  res.reachable = probe.reachable;
  res.version = probe.version;
  res.message = probe.message;
  return res;
}

bool SetDefaultAudioOutputDevice(const std::wstring& device_id) {
  if (device_id.empty()) return false;
  Microsoft::WRL::ComPtr<IPolicyConfig> policy;
  if (FAILED(CoCreateInstance(kClsidPolicyConfigClient, nullptr, CLSCTX_ALL,
                              __uuidof(IPolicyConfig),
                              reinterpret_cast<void**>(
                                  policy.GetAddressOf()))) ||
      !policy) {
    return false;
  }
  HRESULT hr1 = policy->SetDefaultEndpoint(device_id.c_str(), eConsole);
  policy->SetDefaultEndpoint(device_id.c_str(), eMultimedia);
  policy->SetDefaultEndpoint(device_id.c_str(), eCommunications);
  return SUCCEEDED(hr1);
}

bool DisconnectActiveWifi() {
  DWORD negotiated = 0;
  HANDLE wlan = nullptr;
  if (WlanOpenHandle(2, nullptr, &negotiated, &wlan) != ERROR_SUCCESS ||
      !wlan) {
    return false;
  }
  bool disconnected = false;
  PWLAN_INTERFACE_INFO_LIST if_list = nullptr;
  if (WlanEnumInterfaces(wlan, nullptr, &if_list) == ERROR_SUCCESS && if_list) {
    for (DWORD i = 0; i < if_list->dwNumberOfItems; ++i) {
      if (if_list->InterfaceInfo[i].isState ==
          wlan_interface_state_connected) {
        if (WlanDisconnect(wlan, &if_list->InterfaceInfo[i].InterfaceGuid,
                           nullptr) == ERROR_SUCCESS) {
          disconnected = true;
        }
      }
    }
    WlanFreeMemory(if_list);
  }
  WlanCloseHandle(wlan, nullptr);
  return disconnected;
}

namespace {

std::wstring QueryCurrentUserSidString() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) || !token) {
    return {};
  }
  DWORD size = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &size);
  std::wstring sid_text;
  if (size > 0) {
    std::vector<uint8_t> buffer(size);
    if (GetTokenInformation(token, TokenUser, buffer.data(), size, &size)) {
      const auto* user = reinterpret_cast<const TOKEN_USER*>(buffer.data());
      LPWSTR raw = nullptr;
      if (ConvertSidToStringSidW(user->User.Sid, &raw) && raw) {
        sid_text = raw;
        LocalFree(raw);
      }
    }
  }
  CloseHandle(token);
  return sid_text;
}

bool IsRegularAccountPictureFile(const WIN32_FIND_DATAW& fd) {
  if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
  const std::wstring low = ToLowerW(std::wstring(fd.cFileName));
  if (low == L"desktop.ini") return false;
  if (low.size() < 4) return false;
  const std::wstring ext = low.substr(low.size() - 4);
  return ext == L".jpg" || ext == L".jpeg" || ext == L".png" ||
         ext == L".bmp";
}

std::wstring NewestAccountPictureInDir(const std::wstring& dir) {
  if (dir.empty()) return {};
  WIN32_FIND_DATAW fd{};
  HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (find == INVALID_HANDLE_VALUE) return {};
  std::wstring best;
  ULONGLONG best_time = 0;
  do {
    if (!IsRegularAccountPictureFile(fd)) continue;
    ULARGE_INTEGER stamp{};
    stamp.LowPart = fd.ftLastWriteTime.dwLowDateTime;
    stamp.HighPart = fd.ftLastWriteTime.dwHighDateTime;
    if (best.empty() || stamp.QuadPart > best_time) {
      best_time = stamp.QuadPart;
      best = dir + L"\\" + fd.cFileName;
    }
  } while (FindNextFileW(find, &fd));
  FindClose(find);
  return best;
}

// Resolves the signed-in user's Windows account picture, preferring the
// classic public AccountPictures folder registered by Windows Settings.
std::wstring FindAccountPicturePathForSid(const std::wstring& sid) {
  if (sid.empty()) return {};
  const std::wstring reg_path =
      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AccountPicture\\Users\\" +
      sid;
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, reg_path.c_str(), 0, KEY_READ, &key) ==
          ERROR_SUCCESS &&
      key) {
    static const wchar_t* kValueNames[] = {L"Image448", L"Image240",
                                           L"Image192", L"Image96",
                                           L"Image64", L"Image48",
                                           L"Image32"};
    for (const wchar_t* value_name : kValueNames) {
      wchar_t path_buf[1024] = {};
      DWORD bytes = sizeof(path_buf) - sizeof(wchar_t);
      DWORD type = 0;
      if (RegQueryValueExW(key, value_name, nullptr, &type,
                           reinterpret_cast<LPBYTE>(path_buf),
                           &bytes) == ERROR_SUCCESS &&
          (type == REG_SZ || type == REG_EXPAND_SZ) && path_buf[0] != L'\0') {
        std::wstring candidate(path_buf);
        if (type == REG_EXPAND_SZ) {
          wchar_t expanded[1024] = {};
          const DWORD n = ExpandEnvironmentStringsW(path_buf, expanded,
                                                    ARRAYSIZE(expanded));
          if (n > 0 && n < ARRAYSIZE(expanded)) candidate = expanded;
        }
        if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
          RegCloseKey(key);
          return candidate;
        }
      }
    }
    RegCloseKey(key);
  }

  PWSTR public_dir = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Public, 0, nullptr,
                                     &public_dir)) &&
      public_dir) {
    const std::wstring found = NewestAccountPictureInDir(
        std::wstring(public_dir) + L"\\AccountPictures\\" + sid);
    CoTaskMemFree(public_dir);
    if (!found.empty()) return found;
  }

  PWSTR appdata_dir = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr,
                                     &appdata_dir)) &&
      appdata_dir) {
    const std::wstring found = NewestAccountPictureInDir(
        std::wstring(appdata_dir) +
        L"\\Microsoft\\Windows\\AccountPictures\\" + sid);
    CoTaskMemFree(appdata_dir);
    if (!found.empty()) return found;
  }
  return {};
}

}  // namespace

std::wstring QueryCurrentUserName() {
  wchar_t buf[256] = {};
  DWORD len = ARRAYSIZE(buf);
  if (GetUserNameW(buf, &len) && len > 1) {
    return std::wstring(buf, len - 1);
  }
  return L"Windows User";
}

UserDisplayInfo QueryCurrentUserDisplayInfo() {
  UserDisplayInfo info{};
  info.account_name = QueryCurrentUserName();
  const std::wstring sid = QueryCurrentUserSidString();
  info.avatar_path = FindAccountPicturePathForSid(sid);

  // 1) Friendly account display name (e.g. "HKX BPL" instead of the SAM /
  // Microsoft-account e-mail alias returned by GetUserNameW).
  std::wstring display;
  wchar_t ex_buf[512] = {};
  ULONG ex_len = ARRAYSIZE(ex_buf);
  if (GetUserNameExW(NameDisplay, ex_buf, &ex_len) && ex_buf[0] != L'\0') {
    display = TrimWideLocal(std::wstring(ex_buf));
  }

  // 2) LogonUI last-logon display name, only when it belongs to this SID.
  if (display.empty() && !sid.empty()) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\"
                      L"Authentication\\LogonUI",
                      0, KEY_READ, &key) == ERROR_SUCCESS &&
        key) {
      wchar_t sid_buf[256] = {};
      DWORD sid_bytes = sizeof(sid_buf) - sizeof(wchar_t);
      wchar_t name_buf[512] = {};
      DWORD name_bytes = sizeof(name_buf) - sizeof(wchar_t);
      const bool sid_ok =
          RegQueryValueExW(key, L"LastLoggedOnUserSID", nullptr, nullptr,
                           reinterpret_cast<LPBYTE>(sid_buf),
                           &sid_bytes) == ERROR_SUCCESS &&
          _wcsicmp(sid_buf, sid.c_str()) == 0;
      const bool name_ok =
          RegQueryValueExW(key, L"LastLoggedOnDisplayName", nullptr, nullptr,
                           reinterpret_cast<LPBYTE>(name_buf),
                           &name_bytes) == ERROR_SUCCESS &&
          name_buf[0] != L'\0';
      if (sid_ok && name_ok) {
        display = TrimWideLocal(std::wstring(name_buf));
      }
      RegCloseKey(key);
    }
  }

  if (display.empty()) display = info.account_name;
  info.display_name = display;
  return info;
}

bool QueryWindowsUpdatePending() {
  auto key_exists = [](const wchar_t* subkey) -> bool {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkey, 0,
                      KEY_READ | KEY_WOW64_64KEY, &key) == ERROR_SUCCESS) {
      RegCloseKey(key);
      return true;
    }
    return false;
  };

  if (key_exists(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\"
                 L"WindowsUpdate\\Auto Update\\RebootRequired")) {
    return true;
  }
  if (key_exists(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\"
                 L"Component Based Servicing\\RebootPending")) {
    return true;
  }
  if (key_exists(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\"
                 L"Component Based Servicing\\PackagesPending")) {
    return true;
  }
  return false;
}

bool InitiatePowerActionWithUpdates(bool restart, bool install_updates) {
  HANDLE token = nullptr;
  if (OpenProcessToken(GetCurrentProcess(),
                       TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
    TOKEN_PRIVILEGES tkp{};
    if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME,
                              &tkp.Privileges[0].Luid)) {
      tkp.PrivilegeCount = 1;
      tkp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
      AdjustTokenPrivileges(token, FALSE, &tkp, 0, nullptr, nullptr);
    }
    CloseHandle(token);
  }

  DWORD flags = restart ? SHUTDOWN_RESTART
                        : (SHUTDOWN_POWEROFF | SHUTDOWN_HYBRID);
  if (install_updates) {
#ifndef SHUTDOWN_INSTALL_UPDATES
    constexpr DWORD kShutdownInstallUpdates = 0x00000040u;
    flags |= kShutdownInstallUpdates;
#else
    flags |= SHUTDOWN_INSTALL_UPDATES;
#endif
  }
  const DWORD reason =
      SHTDN_REASON_MAJOR_OPERATINGSYSTEM |
      (install_updates ? SHTDN_REASON_MINOR_UPGRADE : SHTDN_REASON_MINOR_OTHER);

  const DWORD err =
      InitiateShutdownW(nullptr, nullptr, 0, flags, reason);
  if (err == ERROR_SUCCESS) {
    return true;
  }
  // Clean fallback to shutdown.exe
  const wchar_t* params = restart ? L"/r /t 0" : L"/s /t 0";
  HINSTANCE r =
      ShellExecuteW(nullptr, L"open", L"shutdown.exe", params, nullptr, SW_HIDE);
  return reinterpret_cast<intptr_t>(r) > 32;
}

bool ExtractAppsFolderIconPrgba(const std::wstring& aumid,
                                int icon_size,
                                IWICImagingFactory* wic,
                                std::vector<uint8_t>* out_pixels) {
  if (aumid.empty() || !wic || !out_pixels || icon_size <= 0) {
    return false;
  }
  Microsoft::WRL::ComPtr<IShellItem> item;
  if (FAILED(SHCreateItemInKnownFolder(FOLDERID_AppsFolder, 0, aumid.c_str(),
                                       IID_PPV_ARGS(&item))) ||
      !item) {
    return false;
  }
  return ExtractShellItemIconPrgba(item.Get(), icon_size, wic, L"", L"",
                                   out_pixels);
}

StartMenuScanResult EnumerateStartMenuAppsOnSta(int icon_size,
                                                bool force_refresh,
                                                StartMenuIconCache* icon_cache) {
  StartMenuScanResult scan{};
  scan.user_name = QueryCurrentUserName();

  // Launch PackageManager WinRT enumeration asynchronously on an MTA helper
  // thread while we load registry/history metadata on this STA thread.
  std::unordered_map<std::wstring, PackagedAppMeta> pkg_meta;
  std::thread pkg_thread(
      [&pkg_meta]() { pkg_meta = QueryInstalledPackagesOnMta(); });

  const auto preinstalled_families = LoadPreinstalledAppxFamilies();
  const auto uninstall_dates = LoadUninstallInstallDates();
  std::unordered_map<std::wstring, int64_t> history;
  const bool history_existed = LoadStartAppsHistory(&history);

  pkg_thread.join();

  Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
  CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                   IID_PPV_ARGS(&wic));

  const StartMenuPropertyKeys& keys = GetStartMenuPropertyKeys();
  NativeCharacterGrouper grouper;

  struct EnumeratedItem {
    StartMenuAppEntry entry;
    std::wstring pkg_family_lower;
    std::wstring raw_suite_name;
    bool exclude_from_new_install = false;
  };

  std::vector<EnumeratedItem> raw_items;
  std::unordered_set<std::wstring> seen_ids;

  Microsoft::WRL::ComPtr<IShellItem> apps_folder;
  if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT,
                                     nullptr, IID_PPV_ARGS(&apps_folder))) &&
      apps_folder) {
    Microsoft::WRL::ComPtr<IEnumShellItems> enum_items;
    if (SUCCEEDED(apps_folder->BindToHandler(nullptr, BHID_EnumItems,
                                             IID_PPV_ARGS(&enum_items))) &&
        enum_items) {
      Microsoft::WRL::ComPtr<IShellItem> item;
      ULONG fetched = 0;
      while (enum_items->Next(1, &item, &fetched) == S_OK && fetched == 1 &&
             item) {
        PWSTR raw_name = nullptr;
        std::wstring display_name;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &raw_name)) &&
            raw_name) {
          display_name = TrimWideLocal(std::wstring(raw_name));
          CoTaskMemFree(raw_name);
        }

        Microsoft::WRL::ComPtr<IShellItem2> item2;
        Microsoft::WRL::ComPtr<IPropertyStore> ps;
        if (SUCCEEDED(item.As(&item2)) && item2) {
          item2->GetPropertyStore(GPS_BESTEFFORT, IID_PPV_ARGS(&ps));
        }

        std::wstring aumid = TrimWideLocal(ReadPropString(ps.Get(), keys.aumid));
        const uint32_t host_env = ReadPropUInt32(ps.Get(), keys.host_env, 0);
        const uint32_t installed_by =
            ReadPropUInt32(ps.Get(), keys.installed_by, 0);
        const bool exclude_new =
            ReadPropBool(ps.Get(), keys.exclude_new_install);
        std::wstring shortcut_path =
            TrimWideLocal(ReadBestShortcutPath(ps.Get(), keys.best_shortcut));
        std::wstring target_path = TrimWideLocal(
            ExpandEnvPathW(ReadPropString(ps.Get(), keys.link_target_path)));
        std::wstring link_args =
            TrimWideLocal(ReadPropString(ps.Get(), keys.link_arguments));
        std::wstring pkg_family =
            TrimWideLocal(ReadPropString(ps.Get(), keys.pkg_family));
        std::wstring pkg_install_path = TrimWideLocal(
            ExpandEnvPathW(ReadPropString(ps.Get(), keys.pkg_install_path)));
        std::wstring suite_name =
            TrimWideLocal(ReadPropString(ps.Get(), keys.suite_display_name));
        const uint64_t thumb_cache_id =
            ReadPropUInt64(ps.Get(), keys.thumbnail_cache_id, 0);

        if (display_name.empty()) {
          if (!shortcut_path.empty()) {
            display_name = ExtractFileStemW(shortcut_path);
          } else if (!target_path.empty()) {
            display_name = ExtractFileStemW(target_path);
          } else if (!aumid.empty()) {
            display_name = aumid;
          }
        }
        if (display_name.empty() ||
            (aumid.empty() && shortcut_path.empty() && target_path.empty())) {
          item.Reset();
          continue;
        }

        std::wstring canonical_id =
            !aumid.empty()
                ? aumid
                : (!shortcut_path.empty() ? shortcut_path : target_path);
        const std::wstring id_lower = ToLowerW(canonical_id);
        if (!seen_ids.insert(id_lower).second) {
          item.Reset();
          continue;
        }

        std::string launch_type;
        if (host_env == 1) {
          launch_type = "uwp";
        } else if (host_env == 2) {
          launch_type = "msix";
        } else if (target_path.empty() && !aumid.empty() &&
                   (shortcut_path.empty() ||
                    ToLowerW(aumid).rfind(L"microsoft.windows.", 0) == 0)) {
          launch_type = "shell";
        } else {
          launch_type = "win32";
        }

        const bool is_packaged = (host_env == 1 || host_env == 2);
        const std::wstring pkg_family_lower = ToLowerW(pkg_family);
        const bool is_auxiliary =
            !is_packaged && IsAuxiliaryWin32Shortcut(
                                display_name, shortcut_path, target_path,
                                link_args);

        bool is_system_app = (installed_by == 1);
        int64_t computed_ts = 0;

        if (is_packaged) {
          if (pkg_family_lower.rfind(L"windows.", 0) == 0 ||
              pkg_family_lower.rfind(L"microsoftwindows.", 0) == 0 ||
              preinstalled_families.find(pkg_family_lower) !=
                  preinstalled_families.end()) {
            is_system_app = true;
          }
          auto pkg_it = pkg_meta.find(pkg_family_lower);
          if (pkg_it != pkg_meta.end()) {
            if (pkg_it->second.is_system_signature) {
              is_system_app = true;
            }
            computed_ts = pkg_it->second.installed_sec;
          }
          if (computed_ts == 0 && !pkg_install_path.empty()) {
            computed_ts = GetFileCreationUnixSeconds(pkg_install_path);
          }
        } else {
          const std::wstring aumid_low = ToLowerW(aumid);
          if (aumid_low.rfind(L"microsoft.windows.", 0) == 0 ||
              IsSystemWin32TargetPath(target_path)) {
            is_system_app = true;
          }
          // Win32: use BestShortcut .lnk ftCreationTime ONLY (never
          // ftLastWriteTime and never exe.ftCreationTime), cross-checked with
          // Uninstall registry InstallDate when strictly an earlier date.
          const int64_t lnk_created = GetFileCreationUnixSeconds(shortcut_path);
          const int64_t reg_date =
              uninstall_dates.Lookup(display_name, target_path);
          if (lnk_created > 0 && reg_date > 0) {
            computed_ts =
                (reg_date + 86400LL < lnk_created) ? reg_date : lnk_created;
          } else if (lnk_created > 0) {
            computed_ts = lnk_created;
          } else {
            computed_ts = reg_date;
          }
        }

        // Icon extraction with in-memory (id_lower, thumbnail_cache_id) cache.
        // NEVER drop an app if icon extraction fails (emit icon_prgba empty).
        std::vector<uint8_t> icon_prgba;
        bool reused_cache = false;
        if (icon_cache) {
          auto cit = icon_cache->find(id_lower);
          if (cit != icon_cache->end() &&
              cit->second.thumbnail_cache_id == thumb_cache_id &&
              (!force_refresh || thumb_cache_id != 0)) {
            if (cit->second.has_icon) {
              icon_prgba = cit->second.prgba;
              reused_cache = true;
            }
          }
        }
        if (!reused_cache) {
          const bool got_icon =
              wic && ExtractShellItemIconPrgba(
                         item.Get(), icon_size, wic.Get(), target_path,
                         shortcut_path, &icon_prgba);
          if (icon_cache) {
            StartMenuCachedIcon cached{};
            cached.thumbnail_cache_id = thumb_cache_id;
            cached.has_icon = got_icon;
            if (got_icon) {
              cached.prgba = icon_prgba;
            }
            (*icon_cache)[id_lower] = std::move(cached);
          }
        }

        EnumeratedItem ei{};
        ei.entry.id = std::move(canonical_id);
        ei.entry.aumid = std::move(aumid);
        ei.entry.name = std::move(display_name);
        ei.entry.launch_type = std::move(launch_type);
        ei.entry.shortcut_path = std::move(shortcut_path);
        ei.entry.target_path = std::move(target_path);
        ei.entry.folder_name = suite_name;
        ei.entry.installed_time_sec = computed_ts;
        ei.entry.is_system_app = is_system_app;
        ei.entry.is_auxiliary = is_auxiliary;
        ei.entry.thumbnail_cache_id = thumb_cache_id;
        ei.entry.icon_prgba = std::move(icon_prgba);
        ei.entry.icon_reused_from_cache = reused_cache;
        ei.pkg_family_lower = pkg_family_lower;
        ei.raw_suite_name = std::move(suite_name);
        ei.exclude_from_new_install = exclude_new;
        raw_items.push_back(std::move(ei));

        item.Reset();
      }
    }
  }

  // Deduplicate standalone Microsoft.Windows.AdministrativeTools when the
  // "Windows 工具" / Administrative Tools folder already has child items.
  bool has_admin_tools_children = false;
  for (const auto& ei : raw_items) {
    const std::wstring suite_low = ToLowerW(ei.raw_suite_name);
    if (suite_low == L"windows 工具" || suite_low == L"windows tools" ||
        suite_low == L"windows administrative tools" ||
        suite_low == L"administrative tools") {
      has_admin_tools_children = true;
      break;
    }
  }
  if (has_admin_tools_children) {
    raw_items.erase(
        std::remove_if(raw_items.begin(), raw_items.end(),
                       [](const EnumeratedItem& ei) {
                         return _wcsicmp(ei.entry.aumid.c_str(),
                                         L"Microsoft.Windows.AdministrativeTools") ==
                                0;
                       }),
        raw_items.end());
  }

  // Keep folderName ONLY when a folder has >= 2 non-auxiliary items; otherwise
  // promote lone real apps (and clear orphaned auxiliary folder names).
  std::unordered_map<std::wstring, int> folder_real_counts;
  for (const auto& ei : raw_items) {
    if (!ei.entry.folder_name.empty() && !ei.entry.is_auxiliary) {
      ++folder_real_counts[ToLowerW(ei.entry.folder_name)];
    }
  }
  for (auto& ei : raw_items) {
    if (!ei.entry.folder_name.empty()) {
      const auto it = folder_real_counts.find(ToLowerW(ei.entry.folder_name));
      if (it == folder_real_counts.end() || it->second < 2) {
        ei.entry.folder_name.clear();
      }
    }
  }

  // Reconcile install timestamps against persistent first-seen history so
  // auto-updates never reset install dates.
  const int64_t now_sec = CurrentUnixSeconds();
  bool history_dirty = false;
  std::unordered_set<std::wstring> active_id_keys;
  active_id_keys.reserve(raw_items.size());

  for (auto& ei : raw_items) {
    const std::wstring id_low = ToLowerW(ei.entry.id);
    active_id_keys.insert(id_low);
    const int64_t computed = ei.entry.installed_time_sec;
    auto hit = history.find(id_low);
    if (hit != history.end() && hit->second > 0) {
      if (computed > 0 && computed < hit->second) {
        hit->second = computed;
        history_dirty = true;
      }
      ei.entry.installed_time_sec = hit->second;
    } else {
      int64_t effective = computed;
      if (history_existed && effective > now_sec) {
        effective = now_sec;
      }
      if (effective > 0) {
        history[id_low] = effective;
        history_dirty = true;
      }
      ei.entry.installed_time_sec = effective;
    }
  }

  if (raw_items.size() >= 10) {
    for (auto it = history.begin(); it != history.end();) {
      if (active_id_keys.find(it->first) == active_id_keys.end()) {
        it = history.erase(it);
        history_dirty = true;
      } else {
        ++it;
      }
    }
    if (icon_cache) {
      for (auto it = icon_cache->begin(); it != icon_cache->end();) {
        if (active_id_keys.find(it->first) == active_id_keys.end()) {
          it = icon_cache->erase(it);
        } else {
          ++it;
        }
      }
    }
  }
  if (history_dirty || (!history_existed && !history.empty())) {
    SaveStartAppsHistory(history);
  }

  // Compute native zh-CN Pinyin groupKey, folderGroupKey + searchAliases.
  for (auto& ei : raw_items) {
    ei.entry.group_key = grouper.LookupGroupKey(ei.entry.name);
    if (!ei.entry.folder_name.empty()) {
      ei.entry.folder_group_key = grouper.LookupGroupKey(ei.entry.folder_name);
    }

    std::vector<std::wstring> aliases;
    std::unordered_set<std::wstring> seen_alias;
    const std::wstring name_low = ToLowerW(ei.entry.name);
    seen_alias.insert(name_low);

    auto add_alias = [&](const std::wstring& raw) {
      const std::wstring trimmed = TrimWideLocal(raw);
      if (trimmed.empty()) return;
      const std::wstring low = ToLowerW(trimmed);
      if (seen_alias.insert(low).second) {
        aliases.push_back(trimmed);
      }
    };

    add_alias(ExtractFileStemW(ei.entry.target_path));
    add_alias(ExtractFileStemW(ei.entry.shortcut_path));
    add_alias(ei.entry.folder_name);
    add_alias(ei.raw_suite_name);
    add_alias(grouper.BuildPinyinInitials(ei.entry.name));

    std::wstring joined;
    for (size_t i = 0; i < aliases.size(); ++i) {
      if (i > 0) joined.push_back(L' ');
      joined += aliases[i];
    }
    ei.entry.search_aliases = std::move(joined);
  }

  // Sort by (groupKeyRank, CompareStringEx(LOCALE_NAME_USER_DEFAULT, ...), id).
  std::sort(raw_items.begin(), raw_items.end(),
            [](const EnumeratedItem& a, const EnumeratedItem& b) {
              const int ra = GroupKeyRank(a.entry.group_key);
              const int rb = GroupKeyRank(b.entry.group_key);
              if (ra != rb) return ra < rb;
              const int cmp = CompareStringEx(
                  LOCALE_NAME_USER_DEFAULT,
                  NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.entry.name.c_str(),
                  -1, b.entry.name.c_str(), -1, nullptr, nullptr, 0);
              if (cmp == CSTR_LESS_THAN) return true;
              if (cmp == CSTR_GREATER_THAN) return false;
              return ToLowerW(a.entry.id) < ToLowerW(b.entry.id);
            });

  // Build backend-curated recentApps: installed within 30 days, !system, !aux,
  // deduplicated by PackageFamilyName / suite name (max 1 per suite),
  // sorted descending by installed_time_sec.
  constexpr int64_t kRecentWindowSec = 30LL * 86400LL;
  std::vector<size_t> recent_candidates;
  for (size_t i = 0; i < raw_items.size(); ++i) {
    const auto& ei = raw_items[i];
    if (ei.entry.is_system_app || ei.entry.is_auxiliary ||
        ei.exclude_from_new_install) {
      continue;
    }
    const int64_t ts = ei.entry.installed_time_sec;
    if (ts <= 0 || ts > now_sec + 300LL || (now_sec - ts) > kRecentWindowSec) {
      continue;
    }
    recent_candidates.push_back(i);
  }
  std::sort(recent_candidates.begin(), recent_candidates.end(),
            [&raw_items](size_t a, size_t b) {
              const int64_t ta = raw_items[a].entry.installed_time_sec;
              const int64_t tb = raw_items[b].entry.installed_time_sec;
              if (ta != tb) return ta > tb;
              return a < b;
            });

  std::unordered_set<std::wstring> seen_recent_suites;
  for (size_t idx : recent_candidates) {
    const auto& ei = raw_items[idx];
    std::wstring suite_key;
    if (!ei.pkg_family_lower.empty()) {
      suite_key = L"pkg:" + ei.pkg_family_lower;
    } else if (!ei.raw_suite_name.empty()) {
      suite_key = L"suite:" + ToLowerW(ei.raw_suite_name);
    } else {
      suite_key = L"id:" + ToLowerW(ei.entry.id);
    }
    if (seen_recent_suites.insert(suite_key).second) {
      raw_items[idx].entry.is_recently_added = true;
      scan.recent_indices.push_back(idx);
    }
  }

  scan.apps.reserve(raw_items.size());
  for (size_t i = 0; i < raw_items.size(); ++i) {
    wchar_t sort_buf[32] = {};
    std::swprintf(sort_buf, ARRAYSIZE(sort_buf), L"%02d_%05zu",
                  GroupKeyRank(raw_items[i].entry.group_key), i);
    raw_items[i].entry.sort_key = sort_buf;
    scan.apps.push_back(std::move(raw_items[i].entry));
  }

  return scan;
}

bool ExtractPinnedIconPrgba(const std::wstring& exe_path,
                            const std::wstring& aumid,
                            const std::wstring& shortcut_path,
                            int icon_size,
                            IWICImagingFactory* wic,
                            std::vector<uint8_t>* out_pixels) {
  if (!wic || !out_pixels || icon_size <= 0) return false;
  out_pixels->clear();

  const bool aumid_has_package_id = aumid.find(L'!') != std::wstring::npos;
  const bool prefer_apps_folder_icon =
      !aumid.empty() &&
      ((exe_path.empty() && shortcut_path.empty()) || aumid_has_package_id);

  auto try_apps_folder = [&]() -> bool {
    return !aumid.empty() && ExtractAppsFolderIconPrgba(aumid, icon_size, wic,
                                                        out_pixels);
  };

  if (prefer_apps_folder_icon && try_apps_folder()) {
    return true;
  }

  // Resolve shortcuts to their target / custom icon location first so the
  // `.lnk` link-arrow overlay can never be rasterized into the pinned icon.
  std::wstring candidates[3];
  int candidate_count = 0;
  const std::wstring resolved_shortcut =
      ResolveShortcutIconSourcePath(shortcut_path);
  if (!shortcut_path.empty() && resolved_shortcut != shortcut_path) {
    candidates[candidate_count++] = resolved_shortcut;
  }
  if (!exe_path.empty()) {
    const std::wstring resolved_exe = ResolveShortcutIconSourcePath(exe_path);
    if (!EndsWithLnk(exe_path)) {
      candidates[candidate_count++] = exe_path;
    } else if (!resolved_exe.empty() && !EndsWithLnk(resolved_exe)) {
      candidates[candidate_count++] = resolved_exe;
    }
  }
  if (!shortcut_path.empty() && !EndsWithLnk(shortcut_path) &&
      candidate_count < 3) {
    candidates[candidate_count++] = shortcut_path;
  }

  for (int i = 0; i < candidate_count; ++i) {
    if (ExtractIconFileNoOverlayPrgba(candidates[i], icon_size, wic,
                                      out_pixels)) {
      return true;
    }
  }
  if (!prefer_apps_folder_icon && try_apps_folder()) {
    return true;
  }
  return false;
}

}  // namespace shell_panels
