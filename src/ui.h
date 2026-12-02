#pragma once

#include <windows.h>
#include <objidl.h>

#include <algorithm>
#include <memory>
#include <string>

namespace Gdiplus {
using std::max;
using std::min;
}
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4458 4459)
#endif
#include <gdiplus.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace ui {

using Gdiplus::Color;
using Gdiplus::RectF;

inline const Color kBackground(255, 255, 246, 241);
inline const Color kCard(255, 255, 255, 255);
inline const Color kCardBorder(255, 250, 224, 230);
inline const Color kPink(255, 244, 143, 170);
inline const Color kPinkDeep(255, 233, 128, 159);
inline const Color kPinkSoft(255, 255, 233, 238);
inline const Color kPinkHover(255, 255, 219, 227);
inline const Color kInk(255, 91, 57, 69);
inline const Color kInkSoft(255, 172, 142, 151);
inline const Color kOff(255, 232, 220, 224);
inline const Color kWhite(255, 255, 255, 255);

constexpr COLORREF kBackgroundRef = RGB(255, 246, 241);
constexpr COLORREF kInkRef = RGB(91, 57, 69);

void Acquire();
void Release();

bool Japanese();
inline const wchar_t* Tr(const wchar_t* en, const wchar_t* ja) { return Japanese() ? ja : en; }

std::unique_ptr<Gdiplus::Font> MakeFont(float pixels, bool bold);

void FillRound(Gdiplus::Graphics& g, const RectF& rc, float radius, Color color);
void StrokeRound(Gdiplus::Graphics& g, const RectF& rc, float radius, Color color, float width);
void Text(Gdiplus::Graphics& g, const std::wstring& text, const RectF& rc, const Gdiplus::Font& font, Color color,
          Gdiplus::StringAlignment align = Gdiplus::StringAlignmentNear);
float TextWidth(Gdiplus::Graphics& g, const std::wstring& text, const Gdiplus::Font& font);

enum class Icon { Droplet, Keyboard, Shark, Heart, X, Check, Plus, Refresh, Pencil, Trash };

void DrawIcon(Gdiplus::Graphics& g, Icon icon, float cx, float cy, float size, Color color, float stroke = 2.0f);

}
