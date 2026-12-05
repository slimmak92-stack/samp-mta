#pragma once
// Palette and fixed layout. Everything is laid out on a logical 1280x720 canvas that is scaled to the window.
#include "gfx.hpp"

namespace theme {

using gfx::Color;
using gfx::Rc;
using gfx::RectF;
using gfx::Rgb;

constexpr int kW = 1280, kH = 720; // logical canvas size
constexpr float kBarY = 46.0f;
constexpr float kRowH = 40.0f;

inline const std::wstring kBrandA = L"SA"; // wordmark halves: white + accent. Rename here.
inline const std::wstring kBrandB = L"MP";
inline const wchar_t* const kWindowTitle = L"SAMP Launcher";

// Palette: near-black ground, one orange accent (my choice, aimed at the FiveM look).
inline const Color kBg = Rgb(12, 12, 16);
inline const Color kText = Rgb(241, 239, 237);
inline const Color kDim = Rgb(158, 154, 152);
inline const Color kGreen = Rgb(63, 207, 142);
inline const Color kAmber = Rgb(255, 196, 77);
inline const Color kRed = Rgb(235, 87, 87);
inline const Color kAccent = Rgb(255, 122, 26);
inline const Color kAccent2 = Rgb(255, 92, 122);
inline const Color kOnAccent = Rgb(26, 13, 5); // text on the accent gradient
inline const Color kField = Rgb(31, 29, 36);
inline const Color kGlass = Rgb(255, 255, 255, 14);
inline const Color kGlassHot = Rgb(255, 255, 255, 30);
inline const Color kChip = Rgb(255, 255, 255, 26);
inline const COLORREF kFieldRef = RGB(31, 29, 36);
inline const COLORREF kTextRef = RGB(241, 239, 237);

// Layout rectangles shared by painting and edit-control placement (logical pixels).
inline const RectF kAddrPill = Rc(148, 96, 672, 30);
inline const RectF kSearchPill = Rc(1020, 96, 228, 30);
inline const RectF kViewport = Rc(104, 146, 1144, 540);
inline const RectF kNickPill = Rc(128, 178, 360, 34);
inline const RectF kDirPill = Rc(128, 264, 472, 34);
inline const RectF kBrowseBtn = Rc(612, 264, 88, 34);
inline const RectF kPassPill = Rc(292, 256, 210, 34);

} // namespace theme
