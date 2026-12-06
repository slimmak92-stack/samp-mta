#pragma once
// Palette and fixed layout. Everything is laid out on a logical 1280x720 canvas that is scaled to the window.
#include "gfx.hpp"

namespace theme {

using gfx::Color;
using gfx::Rc;
using gfx::RectF;
using gfx::Rgb;

constexpr int kW = 1280, kH = 720; // logical canvas size
constexpr float kRailW = 64.0f;  // left icon rail, full height
constexpr float kTopH = 52.0f;   // top bar
constexpr float kTopCy = 26.0f;  // vertical centre of the top bar
constexpr float kRowH = 40.0f;

inline const std::wstring kBrandName = L"TAYVON"; // text used next to the logo and in the hero card. Rename here.
inline const std::wstring kBrandA = L"TAY";        // fallback wordmark halves, used only if the logo image is missing
inline const std::wstring kBrandB = L"VON";
inline const wchar_t* const kWindowTitle = L"TAYVON Launcher";

// Palette: navy ground, one crimson accent, a blue secondary (info cards). Read off the reference screenshot.
inline const Color kBg = Rgb(9, 12, 22);
inline const Color kPanel = Rgb(12, 16, 29);   // rail and top bar
inline const Color kCard = Rgb(14, 18, 32);
inline const Color kLine = Rgb(32, 38, 58);    // 1px borders
inline const Color kText = Rgb(240, 242, 248);
inline const Color kDim = Rgb(139, 147, 167);
inline const Color kGreen = Rgb(63, 207, 142);
inline const Color kAmber = Rgb(255, 196, 77);
inline const Color kRed = Rgb(235, 87, 87);
inline const Color kBlue = Rgb(60, 110, 255);
inline const Color kAccent = Rgb(147, 51, 234);
inline const Color kAccent2 = Rgb(109, 40, 217);
inline const Color kOnAccent = Rgb(255, 255, 255); // text on the accent gradient
inline const Color kField = Rgb(17, 22, 38);
inline const Color kGlass = Rgb(255, 255, 255, 12);
inline const Color kGlassHot = Rgb(255, 255, 255, 26);
inline const Color kChip = Rgb(255, 255, 255, 22);
inline const COLORREF kFieldRef = RGB(17, 22, 38);
inline const COLORREF kTextRef = RGB(240, 242, 248);

// Layout rectangles shared by painting and edit-control placement (logical pixels).
inline const RectF kAddrPill = Rc(148, 96, 672, 30);
inline const RectF kSearchPill = Rc(1020, 96, 228, 30);
inline const RectF kViewport = Rc(104, 146, 1144, 540);
inline const RectF kNickPill = Rc(128, 178, 360, 34);
inline const RectF kDirPill = Rc(128, 264, 472, 34);
inline const RectF kBrowseBtn = Rc(612, 264, 88, 34);
inline const RectF kPassPill = Rc(292, 256, 210, 34);

} // namespace theme
