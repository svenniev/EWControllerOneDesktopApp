#pragma once
#include <wx/wx.h>
#include <deque>
#include "protocol/Protocol.h"
namespace ew {
enum class PlotKind { Joystick, Trail, Spark, Dial, Leds };
class Plot : public wxPanel {
  public:
    Plot(wxWindow *parent, PlotKind kind, wxSize size);
    void point(double x, double y);
    void sample(Millis now, double y);
    void clear();
    void valid(bool value) {
        valid_ = value;
        Refresh();
    }

  private:
    void paint(wxPaintEvent &);
    PlotKind kind_;
    double x_ = 0, y_ = 0;
    bool valid_ = false;
    std::deque<std::pair<double, double>> points_;
};
} // namespace ew
