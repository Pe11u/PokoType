#include "ui.h"

#include <cmath>
#include <cstdlib>

namespace ui {

namespace {

ULONG_PTR s_token = 0;
int s_refs = 0;

void RoundPath(Gdiplus::GraphicsPath& path, const RectF& rc, float radius) {
    const float d = std::min({radius * 2, rc.Width, rc.Height});
    if (d <= 0.01f) {
        path.AddRectangle(rc);
        return;
    }
    path.AddArc(rc.X, rc.Y, d, d, 180, 90);
    path.AddArc(rc.X + rc.Width - d, rc.Y, d, d, 270, 90);
    path.AddArc(rc.X + rc.Width - d, rc.Y + rc.Height - d, d, d, 0, 90);
    path.AddArc(rc.X, rc.Y + rc.Height - d, d, d, 90, 90);
    path.CloseFigure();
}

}

void Acquire() {
    if (s_refs++ == 0) {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&s_token, &input, nullptr);
    }
}

void Release() {
    if (s_refs > 0 && --s_refs == 0) Gdiplus::GdiplusShutdown(s_token);
}

bool Japanese() {
    static const bool japanese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE;
    return japanese;
}

std::unique_ptr<Gdiplus::Font> MakeFont(float pixels, bool bold) {
    const int style = bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular;
    auto font = std::make_unique<Gdiplus::Font>(Japanese() ? L"Yu Gothic UI" : L"Segoe UI", pixels, style,
                                                Gdiplus::UnitPixel);
    if (font->GetLastStatus() != Gdiplus::Ok)
        font = std::make_unique<Gdiplus::Font>(Gdiplus::FontFamily::GenericSansSerif(), pixels, style, Gdiplus::UnitPixel);
    return font;
}

void FillRound(Gdiplus::Graphics& g, const RectF& rc, float radius, Color color) {
    Gdiplus::GraphicsPath path;
    RoundPath(path, rc, radius);
    Gdiplus::SolidBrush brush(color);
    g.FillPath(&brush, &path);
}

void StrokeRound(Gdiplus::Graphics& g, const RectF& rc, float radius, Color color, float width) {
    Gdiplus::GraphicsPath path;
    RoundPath(path, rc, radius);
    Gdiplus::Pen pen(color, width);
    g.DrawPath(&pen, &path);
}

void Text(Gdiplus::Graphics& g, const std::wstring& text, const RectF& rc, const Gdiplus::Font& font, Color color,
          Gdiplus::StringAlignment align) {
    Gdiplus::StringFormat format;
    format.SetAlignment(align);
    format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    Gdiplus::SolidBrush brush(color);
    g.DrawString(text.c_str(), -1, &font, rc, &format, &brush);
}

float TextWidth(Gdiplus::Graphics& g, const std::wstring& text, const Gdiplus::Font& font) {
    RectF box;
    g.MeasureString(text.c_str(), -1, &font, Gdiplus::PointF(0, 0), &box);
    return box.Width;
}

namespace {

const char* IconPath(Icon icon) {
    switch (icon) {
    case Icon::Droplet:
        return "M12 22a7 7 0 0 0 7-7c0-2-1-3.9-3-5.5s-3.5-4-4-6.5c-.5 2.5-2 4.9-4 6.5S5 13 5 15a7 7 0 0 0 7 7";
    case Icon::Keyboard:
        return "M10 8h.01 M12 12h.01 M14 8h.01 M16 12h.01 M18 8h.01 M6 8h.01 M7 16h10 M8 12h.01 "
               "M4 4h16a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2z";
    case Icon::Heart:
        return "M2 9.5a5.5 5.5 0 0 1 9.591-3.676.56.56 0 0 0 .818 0A5.49 5.49 0 0 1 22 9.5c0 2.29-1.5 4-3 5.5"
               "l-5.492 5.313a2 2 0 0 1-3 .019L5 15c-1.5-1.5-3-3.2-3-5.5";
    case Icon::X:
        return "M18 6 6 18 M6 6l12 12";
    case Icon::Check:
        return "M20 6 9 17l-5-5";
    case Icon::Plus:
        return "M5 12h14 M12 5v14";
    case Icon::Refresh:
        return "M3 12a9 9 0 0 1 9-9 9.75 9.75 0 0 1 6.74 2.74L21 8 M21 3v5h-5 "
               "M21 12a9 9 0 0 1-9 9 9.75 9.75 0 0 1-6.74-2.74L3 16 M8 16H3v5";
    case Icon::Pencil:
        return "M21.174 6.812a1 1 0 0 0-3.986-3.987L3.842 16.174a2 2 0 0 0-.5.83l-1.321 4.352a.5.5 0 0 0 .623.622"
               "l4.353-1.32a2 2 0 0 0 .83-.497z M15 5l4 4";
    case Icon::Trash:
        return "M10 11v6 M14 11v6 M19 6v14a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V6 M3 6h18 M8 6V4a2 2 0 0 1 2-2h4a2 2 0 0 1 2 2v2";
    case Icon::Shark:
        return "M22.5 12C19 9.6 15 8.8 11.5 9 9 9.2 7 10.2 5.5 12c1.6 1.9 4 3.2 7 3.2 3.8 0 7.4-1.1 10-3.2z "
               "M5.5 12 2 5.5c1.1 2.4 1.5 4.4 1.5 6.5S3.1 16 2 18.5z "
               "M16.2 9.4C15 6.6 12.8 4 9.8 2.8c.9 2 1.2 4.1.8 6.2 "
               "M13.5 15.2c-.4 1.9-1.6 3.5-3.3 4.4.3-1.6.1-3.1-.6-4.5 "
               "M18.5 11.6h.01";
    }
    return "";
}

class PathReader {
public:
    PathReader(Gdiplus::GraphicsPath& path, float ox, float oy, float k) : path_(path), ox_(ox), oy_(oy), k_(k) {}

    void Read(const char* d) {
        p_ = d;
        char cmd = 0;
        for (;;) {
            SkipSeparators();
            if (!*p_) break;
            if ((*p_ >= 'A' && *p_ <= 'Z') || (*p_ >= 'a' && *p_ <= 'z')) cmd = *p_++;
            else if (!cmd) break;
            if (!Step(cmd)) break;
            if (cmd == 'M') cmd = 'L';
            else if (cmd == 'm') cmd = 'l';
        }
    }

private:
    void SkipSeparators() {
        while (*p_ == ' ' || *p_ == ',' || *p_ == '\n' || *p_ == '\t') ++p_;
    }

    float Number() {
        SkipSeparators();
        char* end = nullptr;
        const float v = std::strtof(p_, &end);
        if (end == p_) {
            while (*p_) ++p_;
            return 0;
        }
        p_ = end;
        return v;
    }

    bool Flag() {
        SkipSeparators();
        const bool set = *p_ == '1';
        if (*p_ == '0' || *p_ == '1') ++p_;
        return set;
    }

    Gdiplus::PointF Map(float x, float y) const { return Gdiplus::PointF(ox_ + x * k_, oy_ + y * k_); }

    void Line(float x, float y) {
        path_.AddLine(Map(x_, y_), Map(x, y));
        x_ = x;
        y_ = y;
    }

    void Cubic(float x1, float y1, float x2, float y2, float x, float y) {
        path_.AddBezier(Map(x_, y_), Map(x1, y1), Map(x2, y2), Map(x, y));
        cx_ = x2;
        cy_ = y2;
        x_ = x;
        y_ = y;
    }

    void Arc(float rx, float ry, float rotationDeg, bool large, bool sweep, float x, float y) {
        rx = std::fabs(rx);
        ry = std::fabs(ry);
        if (rx < 1e-6f || ry < 1e-6f || (x == x_ && y == y_)) {
            Line(x, y);
            return;
        }
        const float phi = rotationDeg * 3.14159265f / 180.0f, cosP = std::cos(phi), sinP = std::sin(phi);
        const float dx = (x_ - x) / 2, dy = (y_ - y) / 2;
        const float x1 = cosP * dx + sinP * dy, y1 = -sinP * dx + cosP * dy;
        const float lambda = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry);
        if (lambda > 1) {
            rx *= std::sqrt(lambda);
            ry *= std::sqrt(lambda);
        }
        const float num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1;
        const float den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
        const float coef = (large == sweep ? -1.0f : 1.0f) * std::sqrt(std::max(0.0f, num / den));
        const float cxp = coef * rx * y1 / ry, cyp = -coef * ry * x1 / rx;
        const float cx = cosP * cxp - sinP * cyp + (x_ + x) / 2, cy = sinP * cxp + cosP * cyp + (y_ + y) / 2;

        const float theta = std::atan2((y1 - cyp) / ry, (x1 - cxp) / rx);
        float delta = std::atan2((-y1 - cyp) / ry, (-x1 - cxp) / rx) - theta;
        const float twoPi = 6.2831853f;
        if (sweep && delta < 0) delta += twoPi;
        else if (!sweep && delta > 0) delta -= twoPi;

        const int segments = std::max(1, static_cast<int>(std::ceil(std::fabs(delta) / 1.5707964f - 1e-4f)));
        const float step = delta / segments, t = 4.0f / 3.0f * std::tan(step / 4);
        auto point = [&](float a, float& px, float& py) {
            px = cx + rx * std::cos(a) * cosP - ry * std::sin(a) * sinP;
            py = cy + rx * std::cos(a) * sinP + ry * std::sin(a) * cosP;
        };
        auto tangent = [&](float a, float& tx, float& ty) {
            tx = -rx * std::sin(a) * cosP - ry * std::cos(a) * sinP;
            ty = -rx * std::sin(a) * sinP + ry * std::cos(a) * cosP;
        };
        float a = theta;
        for (int i = 0; i < segments; ++i, a += step) {
            float p1x, p1y, p2x, p2y, t1x, t1y, t2x, t2y;
            point(a, p1x, p1y);
            point(a + step, p2x, p2y);
            tangent(a, t1x, t1y);
            tangent(a + step, t2x, t2y);
            if (i == segments - 1) {
                p2x = x;
                p2y = y;
            }
            path_.AddBezier(Map(p1x, p1y), Map(p1x + t * t1x, p1y + t * t1y), Map(p2x - t * t2x, p2y - t * t2y), Map(p2x, p2y));
        }
        x_ = x;
        y_ = y;
    }

    bool Step(char cmd) {
        const bool rel = cmd >= 'a';
        const float bx = rel ? x_ : 0, by = rel ? y_ : 0;
        bool curve = false;
        switch (cmd | 0x20) {
        case 'm': {
            const float x = bx + Number(), y = by + Number();
            path_.StartFigure();
            x_ = sx_ = x;
            y_ = sy_ = y;
            break;
        }
        case 'l': {
            const float x = bx + Number(), y = by + Number();
            Line(x, y);
            break;
        }
        case 'h':
            Line(bx + Number(), y_);
            break;
        case 'v':
            Line(x_, by + Number());
            break;
        case 'c': {
            const float x1 = bx + Number(), y1 = by + Number(), x2 = bx + Number(), y2 = by + Number();
            const float x = bx + Number(), y = by + Number();
            Cubic(x1, y1, x2, y2, x, y);
            curve = true;
            break;
        }
        case 's': {
            const float x1 = lastCurve_ ? 2 * x_ - cx_ : x_, y1 = lastCurve_ ? 2 * y_ - cy_ : y_;
            const float x2 = bx + Number(), y2 = by + Number(), x = bx + Number(), y = by + Number();
            Cubic(x1, y1, x2, y2, x, y);
            curve = true;
            break;
        }
        case 'q': {
            const float qx = bx + Number(), qy = by + Number(), x = bx + Number(), y = by + Number();
            Cubic(x_ + 2 * (qx - x_) / 3, y_ + 2 * (qy - y_) / 3, x + 2 * (qx - x) / 3, y + 2 * (qy - y) / 3, x, y);
            break;
        }
        case 't': {
            const float x = bx + Number(), y = by + Number();
            Line(x, y);
            break;
        }
        case 'a': {
            const float rx = Number(), ry = Number(), rotation = Number();
            const bool large = Flag(), sweep = Flag();
            const float x = bx + Number(), y = by + Number();
            Arc(rx, ry, rotation, large, sweep, x, y);
            break;
        }
        case 'z':
            path_.CloseFigure();
            x_ = sx_;
            y_ = sy_;
            break;
        default:
            return false;
        }
        lastCurve_ = curve;
        return true;
    }

    Gdiplus::GraphicsPath& path_;
    const char* p_ = "";
    float ox_, oy_, k_;
    float x_ = 0, y_ = 0, sx_ = 0, sy_ = 0, cx_ = 0, cy_ = 0;
    bool lastCurve_ = false;
};

}

void DrawIcon(Gdiplus::Graphics& g, Icon icon, float cx, float cy, float size, Color color, float stroke) {
    const float k = size / 24.0f;
    Gdiplus::GraphicsPath path;
    PathReader(path, cx - size / 2, cy - size / 2, k).Read(IconPath(icon));
    Gdiplus::Pen pen(color, stroke * k);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&pen, &path);
}

}
