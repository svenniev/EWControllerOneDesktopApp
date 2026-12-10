#include "Plots.h"
#include <wx/dcbuffer.h>
#include <algorithm>
#include <cmath>
namespace ew {
Plot::Plot(wxWindow *parent, PlotKind kind, wxSize size)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition, size), kind_(kind) {
    SetMinSize(size);
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Bind(wxEVT_PAINT, &Plot::paint, this);
    SetName(kind == PlotKind::Joystick ? "Joystick XY plot"
            : kind == PlotKind::Trail  ? "Trackball movement trail"
            : kind == PlotKind::Dial   ? "Scroll angle dial"
            : kind == PlotKind::Leds   ? "LED order preview"
                                       : "Five second sensor history");
}
void Plot::point(double x, double y) {
    x_ = x;
    y_ = y;
    if (kind_ == PlotKind::Trail) {
        points_.push_back({x, y});
        while (points_.size() > 200)
            points_.pop_front();
    }
    Refresh();
}
void Plot::sample(Millis now, double y) {
    points_.push_back({static_cast<double>(now), y});
    while (!points_.empty() && (now - points_.front().first > 5000 || points_.size() > 500))
        points_.pop_front();
    Refresh();
}
void Plot::clear() {
    points_.clear();
    x_ = y_ = 0;
    Refresh();
}
void Plot::paint(wxPaintEvent &) {
    wxAutoBufferedPaintDC dc(this);
    auto bg = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW);
    auto fg = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT);
    auto accent = wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT);
    dc.SetBackground(wxBrush(bg));
    dc.Clear();
    auto s = GetClientSize();
    int pad = FromDIP(6), cx = s.x / 2, cy = s.y / 2;
    int radius = std::max(1, std::min(cx, cy) - pad);
    dc.SetPen(wxPen(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT)));
    dc.SetBrush(*wxTRANSPARENT_BRUSH);
    if (kind_ == PlotKind::Leds) {
        const char *colours[] = {"#CC3344", "#C96616", "#AB8600", "#428A22",
                                 "#138D91", "#2366C9", "#6C42BB", "#AD348B"};
        for (int i = 0; i < 8; ++i) {
            int px = (i * 2 + 1) * s.x / 16;
            dc.SetBrush(wxBrush(wxColour(colours[i])));
            dc.DrawCircle(px, FromDIP(10), FromDIP(5));
            dc.SetTextForeground(fg);
            dc.DrawText(wxString::Format("%d", i), px - FromDIP(3), FromDIP(19));
        }
        return;
    }
    if (kind_ == PlotKind::Dial) {
        dc.DrawCircle(cx, cy, radius);
        dc.SetPen(wxPen(accent, FromDIP(2)));
        double a = x_ * 3.141592653589793 / 180 - 3.141592653589793 / 2;
        dc.DrawLine(cx, cy, cx + static_cast<int>(std::cos(a) * radius),
                    cy + static_cast<int>(std::sin(a) * radius));
    } else if (kind_ == PlotKind::Joystick || kind_ == PlotKind::Trail) {
        dc.DrawRectangle(cx - radius, cy - radius, radius * 2, radius * 2);
        dc.DrawLine(cx - radius, cy, cx + radius, cy);
        dc.DrawLine(cx, cy - radius, cx, cy + radius);
        dc.SetPen(wxPen(accent, FromDIP(2)));
        dc.SetBrush(wxBrush(accent));
        if (kind_ == PlotKind::Joystick)
            dc.DrawCircle(cx + static_cast<int>(x_ * radius), cy - static_cast<int>(y_ * radius), FromDIP(4));
        else if (!points_.empty()) {
            double minx = x_, maxx = x_, miny = y_, maxy = y_;
            for (auto [x, y] : points_) {
                minx = std::min(minx, x);
                maxx = std::max(maxx, x);
                miny = std::min(miny, y);
                maxy = std::max(maxy, y);
            }
            double scale = radius / std::max({50.0, (maxx - minx) / 2, (maxy - miny) / 2});
            double midx = (minx + maxx) / 2, midy = (miny + maxy) / 2;
            wxPoint prev;
            bool first = true;
            for (auto [x, y] : points_) {
                wxPoint p(cx + static_cast<int>((x - midx) * scale),
                          cy - static_cast<int>((y - midy) * scale));
                if (!first)
                    dc.DrawLine(prev, p);
                first = false;
                prev = p;
            }
            dc.DrawCircle(prev, FromDIP(3));
        }
    } else {
        dc.DrawLine(pad, s.y - pad, s.x - pad, s.y - pad);
        double lo = 0, hi = 1;
        bool found = false;
        for (auto [t, y] : points_)
            if (std::isfinite(y)) {
                if (!found) {
                    lo = hi = y;
                    found = true;
                }
                lo = std::min(lo, y);
                hi = std::max(hi, y);
            }
        if (hi - lo < 1e-6) {
            lo -= 1;
            hi += 1;
        }
        auto now = monotonicMs();
        dc.SetPen(wxPen(accent, FromDIP(1)));
        wxPoint prev;
        bool first = true;
        for (auto [t, y] : points_) {
            if (!std::isfinite(y)) {
                first = true;
                continue;
            }
            int px = pad + static_cast<int>((t - (static_cast<double>(now) - 5000)) / 5000 * (s.x - pad * 2));
            int py = s.y - pad - static_cast<int>((y - lo) / (hi - lo) * (s.y - pad * 2));
            wxPoint p(px, py);
            if (!first)
                dc.DrawLine(prev, p);
            first = false;
            prev = p;
        }
    }
    if (!valid_) {
        dc.SetTextForeground(fg);
        dc.SetFont(GetFont());
        dc.DrawText("No current data", pad, pad);
    }
}
} // namespace ew
