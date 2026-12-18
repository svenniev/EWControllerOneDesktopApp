#include "ProfilesPanel.h"
#include <wx/xrc/xmlres.h>
#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/filedlg.h>
#include <wx/choicdlg.h>
#include <wx/wrapsizer.h>
#include <windows.h>
#include <fstream>
#include <bit>
#include <map>

namespace ew {
namespace {
constexpr std::array<const char *, 5> joystickModes = {
    "None", "Threshold arrows", "Interpolated Arrows", "Threshold WASD", "Interpolated WASD"};
wxString w(const std::string &s) {
    return wxString::FromUTF8(s);
}
std::string u(const wxString &s) {
    return s.ToStdString(wxConvUTF8);
}
wxStaticText *text(wxWindow *p, const wxString &s) {
    return new wxStaticText(p, wxID_ANY, s);
}
wxButton *button(wxWindow *p, const wxString &s, std::function<void()> fn) {
    auto *b = new wxButton(p, wxID_ANY, s);
    b->Bind(wxEVT_BUTTON, [fn](wxCommandEvent &) { fn(); });
    return b;
}
wxScrolledWindow *editorPage(wxNotebook *n, const wxString &title) {
    auto *p = new wxScrolledWindow(n);
    p->SetScrollRate(8, 8);
    p->SetSizer(new wxBoxSizer(wxVERTICAL));
    n->AddPage(p, title);
    return p;
}
uint32_t checks(wxCheckListBox *c, const std::vector<std::pair<uint32_t, std::string>> *values = nullptr) {
    uint32_t v = 0;
    for (unsigned i = 0; i < c->GetCount(); ++i)
        if (c->IsChecked(i))
            v |= values ? (*values)[i].first : 1u << i;
    return v;
}
void setChecks(wxCheckListBox *c, uint32_t v,
               const std::vector<std::pair<uint32_t, std::string>> *values = nullptr) {
    for (unsigned i = 0; i < c->GetCount(); ++i)
        c->Check(i, (v & (values ? (*values)[i].first : 1u << i)) != 0);
}
} // namespace
class ControllerArt final : public wxPanel {
  public:
    ControllerArt(wxWindow *p, std::function<void(int)> choose) : wxPanel(p), choose_(std::move(choose)) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetMinSize(FromDIP(wxSize(280, 380)));
        SetName("Selectable controller illustration");
        for (int i = 0; i < 3; ++i) {
            std::string prefix = i == 0 ? "color" : i == 1 ? "dark" : "outline";
            front_[i] = wxXmlResource::Get()->LoadBitmap(w(prefix + "_front"));
            top_[i] = wxXmlResource::Get()->LoadBitmap(w(prefix + "_top"));
        }
        Bind(wxEVT_PAINT, &ControllerArt::paint, this);
        Bind(wxEVT_SIZE, [this](wxSizeEvent &e) {
            Refresh();
            e.Skip();
        });
        Bind(wxEVT_MOTION, [this](wxMouseEvent &e) {
            int h = hit(e.GetPosition());
            if (h != hover_) {
                hover_ = h;
                SetToolTip(h < 0     ? wxString("Choose a highlighted control or use the control list")
                           : h < 22  ? w(inputNames[h])
                           : h == 22 ? wxString("Joystick motion")
                                     : wxString("Trackball motion"));
                Refresh();
            }
        });
        Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &) {
            hover_ = -1;
            Refresh();
        });
        Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &e) {
            int h = hit(e.GetPosition());
            if (h >= 0) {
                selected_ = h;
                choose_(h);
                Refresh();
            }
        });
    }
    void style(int s) {
        style_ = s;
        Refresh();
    }
    void select(int s) {
        selected_ = s;
        Refresh();
    }
    bool ready() const {
        for (int i = 0; i < 3; ++i)
            if (!front_[i].IsOk() || !top_[i].IsOk())
                return false;
        return true;
    }

  private:
    struct Region {
        bool front;
        int input;
        double x, y, width, height;
    };
    const std::vector<Region> regions_ = {
        {true, 14, 107, 178, 205, 68},   {true, 11, 689, 178, 205, 68}, {true, 7, 86, 340, 218, 155},
        {true, 3, 696, 340, 227, 155},   {true, 23, 709, 84, 232, 226}, {false, 22, 118, 165, 168, 168},
        {false, 23, 687, 150, 230, 225}, {false, 0, 261, 347, 54, 54},  {false, 4, 326, 413, 54, 54},
        {false, 8, 261, 480, 54, 54},    {false, 12, 195, 413, 54, 54}, {false, 1, 612, 239, 48, 48},
        {false, 5, 641, 330, 48, 48},    {false, 9, 712, 378, 48, 48},  {false, 13, 797, 395, 48, 48},
        {false, 2, 394, 482, 46, 46},    {false, 6, 477, 469, 46, 46},  {false, 10, 560, 482, 46, 46}};
    std::array<wxBitmap, 3> front_, top_;
    std::function<void(int)> choose_;
    int style_ = 0, hover_ = -1, selected_ = -1;
    double scale() const {
        return std::max(0.01, std::min((GetClientSize().x - 12) / 1000.0, (GetClientSize().y - 40) / 1335.0));
    }
    wxRect rect(const Region &r) const {
        auto s = scale();
        double x = (GetClientSize().x - 1000 * s) / 2;
        return {static_cast<int>(x + r.x * s), static_cast<int>(20 + (r.front ? 0 : 575 * s + 12) + r.y * s),
                static_cast<int>(r.width * s), static_cast<int>(r.height * s)};
    }
    int hit(wxPoint p) const {
        for (auto &r : regions_)
            if (rect(r).Contains(p))
                return r.input;
        return -1;
    }
    void paint(wxPaintEvent &) {
        wxAutoBufferedPaintDC dc(this);
        dc.SetBackground(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW)));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> g(wxGraphicsContext::Create(dc));
        if (!g || !ready())
            return;
        double s = scale(), x = (GetClientSize().x - 1000 * s) / 2;
        g->DrawBitmap(front_[style_], x, 20, 1000 * s, 575 * s);
        g->DrawBitmap(top_[style_], x, 32 + 575 * s, 1000 * s, 760 * s);
        for (auto &region : regions_) {
            bool chosen = region.input == selected_, hover = region.input == hover_;
            if (!chosen && !hover)
                continue;
            auto r = rect(region);
            g->SetPen(wxPen(chosen ? wxColour(0, 100, 210) : wxColour(0, 150, 140), chosen ? 3 : 2));
            g->SetBrush(wxBrush(chosen ? wxColour(0, 100, 210, 65) : wxColour(0, 150, 140, 45)));
            g->DrawRoundedRectangle(r.x, r.y, r.width, r.height, 8);
        }
    }
};
ProfilesPanel::ProfilesPanel(wxWindow *parent, Runtime &runtime)
    : wxScrolledWindow(parent), runtime_(runtime) {
    SetScrollRate(10, 10);
    auto *root = new wxBoxSizer(wxVERTICAL);
    SetSizer(root);
    auto *bar = new wxWrapSizer(wxHORIZONTAL);
    bar->Add(text(this, "Startup slot"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    slots_ = new wxChoice(this, wxID_ANY);
    for (auto n : slotNames)
        slots_->Append(w(n));
    slots_->SetSelection(0);
    bar->Add(slots_, 0, wxRIGHT, 16);
    style_ = new wxChoice(this, wxID_ANY);
    for (auto n : {"Colour illustration", "Dark illustration", "Outline illustration"})
        style_->Append(n);
    style_->SetSelection(0);
    bar->Add(style_, 0, wxRIGHT, 16);
    root->Add(bar, 0, wxEXPAND | wxALL, 10);
    status_ = text(this, "Offline draft: factory defaults. Nothing has been sent.");
    status_->SetFont(GetFont().Bold());
    root->Add(status_, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);
    detail_ =
        new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(-1, 46)), wxST_NO_AUTORESIZE);
    detail_->SetMinSize(wxSize(-1, std::max(FromDIP(46), 2 * detail_->GetCharHeight() + 12)));
    root->Add(detail_, 0, wxEXPAND | wxALL, 10);
    editable_ = new wxPanel(this);
    auto *body = new wxBoxSizer(wxHORIZONTAL);
    editable_->SetSizer(body);
    auto *left = new wxPanel(editable_);
    auto *ls = new wxBoxSizer(wxVERTICAL);
    left->SetSizer(ls);
    ls->Add(text(left, "Select a physical input or motion control"), 0, wxALL, 6);
    inputs_ = new wxChoice(left, wxID_ANY);
    for (size_t i = 0; i < 22; ++i)
        inputs_->Append(w(std::to_string(i) + "  " + inputNames[i]));
    for (auto n : {"Joystick motion", "Trackball motion / pressure", "Gyro motion / flicks", "LED colours"})
        inputs_->Append(n);
    inputs_->SetSelection(0);
    ls->Add(inputs_, 0, wxEXPAND | wxALL, 6);
    art_ = new ControllerArt(left, [this](int i) { selectControl(i); });
    ls->Add(art_, 1, wxEXPAND | wxALL, 6);
    ls->Add(
        text(left, "Front view above top view.\nUse the list for scroll, pressure, flicks and stick click."),
        0, wxALL, 6);
    body->Add(left, 2, wxEXPAND | wxRIGHT, 10);
    auto *right = new wxPanel(editable_);
    auto *rs = new wxBoxSizer(wxVERTICAL);
    right->SetSizer(rs);
    auto *classes = new wxBoxSizer(wxHORIZONTAL);
    const char *names[] = {"Gamepad Mode", "Keyboard Mode", "Mouse Mode"};
    const uint32_t bits[] = {1, 4, 2};
    for (size_t i = 0; i < 3; ++i) {
        devices_[i] = new wxCheckBox(right, wxID_ANY, names[i]);
        classes->Add(devices_[i], 0, wxRIGHT, 12);
        devices_[i]->Bind(wxEVT_CHECKBOX, [this, bits](wxCommandEvent &) {
            if (refreshing_)
                return;
            uint32_t v = 0;
            for (size_t n = 0; n < 3; ++n)
                if (devices_[n]->GetValue())
                    v |= bits[n];
            changed(1, v);
            refreshJoystick();
        });
    }
    rs->Add(classes, 0, wxEXPAND | wxALL, 6);
    auto *identity = new wxBoxSizer(wxHORIZONTAL);
    transport_ = new wxChoice(right, wxID_ANY);
    for (auto s : {"Diagnostic COM", "Bluetooth LE HID", "USB HID"})
        transport_->Append(s);
    identity->Add(transport_, 0, wxRIGHT, 8);
    identity->Add(text(right, "Device name"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    name_ = new wxTextCtrl(right, wxID_ANY);
    name_->SetMaxLength(19);
    identity->Add(name_, 1);
    rs->Add(identity, 0, wxEXPAND | wxALL, 6);
    editor_ = new wxNotebook(right, wxID_ANY);
    auto *bindings = editorPage(editor_, "Input binding");
    auto *motion = editorPage(editor_, "Motion settings");
    auto *lighting = editorPage(editor_, "LED colours");
    rs->Add(editor_, 1, wxEXPAND | wxALL, 6);
    bindingTitle_ = text(bindings, "");
    bindingTitle_->SetFont(GetFont().Bold());
    bindings->GetSizer()->Add(bindingTitle_, 0, wxALL, 8);
    bindings->GetSizer()->Add(text(bindings, "An input can target several enabled device classes."), 0, wxALL,
                              8);
    auto *gameBox = new wxStaticBoxSizer(wxVERTICAL, bindings, "Gamepad targets (generic HID)");
    gamepad_ =
        new wxCheckListBox(gameBox->GetStaticBox(), wxID_ANY, wxDefaultPosition, FromDIP(wxSize(-1, 180)));
    for (auto &[bit, label] : gamepadTargets_)
        gamepad_->Append(w(label));
    gameBox->Add(gamepad_, 1, wxEXPAND | wxALL, 6);
    bindings->GetSizer()->Add(gameBox, 0, wxEXPAND | wxALL, 8);
    auto *kbBox = new wxStaticBoxSizer(wxVERTICAL, bindings, "Keyboard / Keypad usage");
    keyboard_ = new wxChoice(kbBox->GetStaticBox(), wxID_ANY);
    for (auto &[key, label] : keys_)
        keyboard_->Append(w(label));
    kbBox->Add(keyboard_, 0, wxEXPAND | wxALL, 6);
    kbBox->Add(button(kbBox->GetStaticBox(), "Capture keyboard shortcut...", [this] { captureKey(); }), 0,
               wxALL, 6);
    modifiers_ =
        new wxCheckListBox(kbBox->GetStaticBox(), wxID_ANY, wxDefaultPosition, FromDIP(wxSize(-1, 110)));
    for (auto n : {"Left Ctrl", "Left Shift", "Left Alt", "Left GUI / Windows", "Right Ctrl", "Right Shift",
                   "Right Alt", "Right GUI / Windows"})
        modifiers_->Append(n);
    kbBox->Add(modifiers_, 0, wxEXPAND | wxALL, 6);
    kbBox->Add(text(kbBox->GetStaticBox(),
                    "Modifiers: one timed chord per press. Unmodified keys follow the "
                    "hold.\nKeyboard supports six simultaneous keys. No media-key usages."),
               0, wxALL, 6);
    bindings->GetSizer()->Add(kbBox, 0, wxEXPAND | wxALL, 8);
    auto *mb = new wxStaticBoxSizer(wxVERTICAL, bindings, "Mouse buttons");
    mouse_ = new wxCheckListBox(mb->GetStaticBox(), wxID_ANY, wxDefaultPosition, FromDIP(wxSize(-1, 70)));
    for (auto n : {"Left", "Right", "Middle"})
        mouse_->Append(n);
    mb->Add(mouse_, 0, wxEXPAND | wxALL, 6);
    bindings->GetSizer()->Add(mb, 0, wxEXPAND | wxALL, 8);
    auto *grid = new wxFlexGridSizer(2, 8, 10);
    grid->AddGrowableCol(1);
    for (size_t i = 2; i < 20; ++i) {
        auto field = profileFields[i];
        grid->Add(
            text(motion, w(std::string(field.name) +
                           (std::string(field.units).empty() ? "" : " (" + std::string(field.units) + ")"))),
            0, wxALIGN_CENTER_VERTICAL);
        std::vector<std::string> values;
        if (i == 2)
            values.assign(joystickModes.begin(), joystickModes.end());
        if (i == 4)
            values = {"Off", "Relative stick", "Easing stick", "Legacy stick"};
        if (i == 13)
            values = {"Off", "Always on", "While activation input held", "Flick gestures (experimental)"};
        if (i == 14)
            for (size_t n = 0; n < 18; ++n)
                values.push_back(std::to_string(n) + " " + inputNames[n]);
        if (!values.empty()) {
            auto *c = enums_[i] = new wxChoice(motion, wxID_ANY);
            for (auto &v : values)
                c->Append(w(v));
            grid->Add(c, 1, wxEXPAND);
            c->Bind(wxEVT_CHOICE, [this, i, c](wxCommandEvent &) {
                if (c->GetSelection() == wxNOT_FOUND)
                    return;
                changed(i, c->GetSelection());
                if (i == 2)
                    refreshJoystick();
            });
        } else if (i == 8) {
            auto *group = new wxBoxSizer(wxVERTICAL);
            const char *labels[] = {"Y motion scrolls", "Reduce mouse sensitivity", "Mapped pressure button"};
            for (size_t n = 0; n < 3; ++n) {
                pressure_[n] = new wxCheckBox(motion, wxID_ANY, labels[n]);
                group->Add(pressure_[n]);
                pressure_[n]->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent &) {
                    uint32_t v = 0;
                    for (size_t k = 0; k < 3; ++k)
                        if (pressure_[k]->GetValue())
                            v |= 1u << k;
                    changed(8, v);
                });
            }
            grid->Add(group);
        } else {
            auto *c = numbers_[i] =
                new wxSpinCtrl(motion, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(150, -1)),
                               wxSP_ARROW_KEYS, field.minimum, field.maximum);
            grid->Add(c, 0, wxEXPAND);
            c->Bind(wxEVT_SPINCTRL, [this, i, c](wxSpinEvent &) { changed(i, c->GetValue()); });
            c->Bind(wxEVT_TEXT, [this, i, c](wxCommandEvent &) { changed(i, c->GetValue()); });
        }
    }
    motion->GetSizer()->Add(grid, 0, wxEXPAND | wxALL, 10);
    motion->GetSizer()->Add(
        text(
            motion,
            "Flick gestures require mechanical prototype acceptance.\nEnable Keyboard Mode for joystick keys. "
            "WASD requires firmware 1.6.0 or later.\n"
            "Pressure endpoints are global PCB calibration, on the Calibrations tab."),
        0, wxALL, 10);
    lighting->GetSizer()->Add(text(lighting, "Physical LED order; colours are RGB (not GRB).\nBrightness "
                                             "0..255 per channel; black switches an LED off."),
                              0, wxALL, 10);
    auto *ledGrid = new wxFlexGridSizer(2, 10, 16);
    for (size_t i = 0; i < 8; ++i) {
        ledGrid->Add(text(lighting, w(std::to_string(i) + "  " + ledNames[i])), 0, wxALIGN_CENTER_VERTICAL);
        leds_[i] = new wxColourPickerCtrl(lighting, wxID_ANY);
        ledGrid->Add(leds_[i]);
        leds_[i]->Bind(wxEVT_COLOURPICKER_CHANGED, [this, i](wxColourPickerEvent &e) {
            auto c = e.GetColour();
            changed(120 + i, (uint32_t(c.Red()) << 16) | (uint32_t(c.Green()) << 8) | c.Blue());
        });
    }
    lighting->GetSizer()->Add(ledGrid, 0, wxALL, 10);
    for (auto *c : {gamepad_, modifiers_, mouse_})
        c->Bind(wxEVT_CHECKLISTBOX, [this](wxCommandEvent &) { bindingChanged(); });
    keyboard_->Bind(wxEVT_CHOICE, [this](wxCommandEvent &) { bindingChanged(); });
    slots_->Bind(wxEVT_CHOICE, [this](wxCommandEvent &) {
        slot_ = slots_->GetSelection();
        refresh();
    });
    style_->Bind(wxEVT_CHOICE, [this](wxCommandEvent &) { art_->style(style_->GetSelection()); });
    inputs_->Bind(wxEVT_CHOICE, [this](wxCommandEvent &) { selectControl(inputs_->GetSelection()); });
    transport_->Bind(wxEVT_CHOICE, [this](wxCommandEvent &) {
        changed(0, transport_->GetSelection());
        if (transport_->GetSelection() == 0)
            changed(1, 0);
        else if (draft_.words[profileBase(slot_) + 1] == 0)
            changed(1, 1);
        refresh();
    });
    name_->Bind(wxEVT_TEXT, [this](wxCommandEvent &) {
        if (refreshing_)
            return;
        try {
            setProfileName(draft_.words, slot_, u(name_->GetValue()));
            draft_.changed(profileBase(slot_) + 128, 8);
            name_->SetBackgroundColour(wxNullColour);
        } catch (...) {
            name_->SetBackgroundColour(wxColour(255, 215, 215));
        }
        name_->Refresh();
    });
    body->Add(right, 3, wxEXPAND);
    root->Add(editable_, 1, wxEXPAND | wxALL, 10);
    auto *files = new wxBoxSizer(wxHORIZONTAL);
    files->Add(button(this, "Import...",
                      [this] {
                          wxArrayString c;
                          c.Add("One profile into selected slot");
                          c.Add("Full settings (calibration choice follows)");
                          int n = wxGetSingleChoiceIndex("Choose import scope", "Import", c, this);
                          if (n >= 0)
                              importFile(n == 0);
                      }),
               0, wxRIGHT, 8);
    files->Add(button(this, "Export...",
                      [this] {
                          wxArrayString c;
                          c.Add("Selected profile draft");
                          c.Add("Full desktop draft");
                          c.Add("Verified SAVED controller settings");
                          int n = wxGetSingleChoiceIndex("Choose export scope", "Export", c, this);
                          if (n >= 0)
                              exportFile(n == 0, n == 2);
                      }),
               0, wxRIGHT, 8);
    files->Add(button(this, "Restore slot defaults", [this] { restoreDefaults(false); }), 0, wxRIGHT, 8);
    files->Add(button(this, "Restore all profile defaults", [this] { restoreDefaults(true); }), 0);
    for (auto *item : files->GetChildren())
        fileControls_.push_back(item->GetWindow());
    root->Add(files, 0, wxLEFT | wxRIGHT | wxBOTTOM, 10);
    root->Add(text(this, "Recovery: hold Function (matrix bit 10, row 2 / column 2) while "
                         "powering/resetting, then release.\nNormal BLE and USB HID modes have no COM port. "
                         "Choose the startup slot during the next reset; saving does not activate it."),
              0, wxLEFT | wxRIGHT | wxBOTTOM, 10);
    refresh();
    FitInside();
}
void ProfilesPanel::makeSharedControls(wxWindow *parent, wxSizer *outer, wxSizer *footer,
                                       wxScrolledWindow *ir, wxScrolledWindow *modules) {
    tabs_ = static_cast<wxNotebook *>(GetParent());
    board_.build(ir, modules);
    auto *row = new wxBoxSizer(wxHORIZONTAL);
    transferStatus_ = new wxStaticText(parent, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                       wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_END);
    transferStatus_->SetMinSize(wxSize(1, transferStatus_->GetCharHeight() + FromDIP(6)));
    row->Add(transferStatus_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);
    progress_ = new wxGauge(parent, wxID_ANY, 100, wxDefaultPosition, parent->FromDIP(wxSize(130, 8)));
    row->Add(progress_, 0, wxALIGN_CENTER_VERTICAL);
    outer->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, parent->FromDIP(12));
    read_ = button(parent, "Read controller", [this] {
        if (draft_.dirty &&
            wxMessageBox("Replace the unsaved desktop draft with the controller's saved settings?",
                         "Read settings", wxYES_NO | wxICON_QUESTION, this) != wxYES)
            return;
        adoptRead_ = runtime_.loadSettings();
    });
    footer->Add(read_, 0, wxRIGHT, 8);
    upload_ = button(parent, "Upload Configuration", [this] { upload(); });
    footer->Add(upload_, 0, wxRIGHT, 8);
    cancel_ = button(parent, "Cancel transfer", [this] { runtime_.cancelSettings(); });
    footer->Add(cancel_, 0, wxRIGHT, 12);
    upload_->SetToolTip(
        "Save the complete draft including calibrations, profiles, IR bursts and module settings.");
    read_->Disable();
    upload_->Disable();
    cancel_->Disable();
}
void ProfilesPanel::changed(size_t rel, uint32_t value) {
    if (!refreshing_)
        draft_.set(profileBase(slot_) + rel, value);
}
void ProfilesPanel::bindingChanged() {
    if (refreshing_)
        return;
    size_t b = 32 + 4 * input_;
    changed(b, checks(gamepad_, &gamepadTargets_));
    if (keyboard_->GetSelection() >= 0)
        changed(b + 1, keys_[keyboard_->GetSelection()].first);
    changed(b + 2, checks(modifiers_));
    changed(b + 3, checks(mouse_));
}
void ProfilesPanel::refreshBinding() {
    bool prior = refreshing_;
    refreshing_ = true;
    auto b = profileBase(slot_) + 32 + 4 * input_;
    bindingTitle_->SetLabel(w(std::to_string(input_) + "  " + inputNames[input_] +
                              (input_ < 16 ? " (matrix index)" : " (derived / auxiliary input)")));
    setChecks(gamepad_, draft_.words[b], &gamepadTargets_);
    setChecks(modifiers_, draft_.words[b + 2]);
    setChecks(mouse_, draft_.words[b + 3]);
    for (size_t i = 0; i < keys_.size(); ++i)
        if (keys_[i].first == draft_.words[b + 1])
            keyboard_->SetSelection(static_cast<int>(i));
    refreshing_ = prior;
}
void ProfilesPanel::refreshJoystick() {
    const auto b = profileBase(slot_);
    const auto mode = draft_.words[b + 2];
    const bool keyboard = draft_.words[b] != 0 && (draft_.words[b + 1] & 4);
    auto *choice = enums_[2];
    // Keep an incompatible imported value in the draft until the user replaces it.
    choice->SetSelection(mode < choice->GetCount() ? static_cast<int>(mode) : wxNOT_FOUND);
    if (mode >= choice->GetCount())
        choice->SetToolTip("Draft contains " + w(joystickModes.at(mode)) + ". Requires firmware 1.6.0 or later.");
    else
        choice->SetToolTip("Enable Keyboard Mode on USB or Bluetooth LE HID to use joystick keys.");
    choice->Enable(keyboard);
    numbers_[3]->Enable(keyboard && (mode == 1 || mode == 3));
}
void ProfilesPanel::refresh() {
    refreshing_ = true;
    size_t b = profileBase(slot_);
    slots_->SetSelection(static_cast<int>(slot_));
    transport_->SetSelection(draft_.words[b]);
    name_->ChangeValue(w(profileName(draft_.words, slot_)));
    name_->SetBackgroundColour(wxNullColour);
    const uint32_t bits[] = {1, 4, 2};
    for (size_t i = 0; i < 3; ++i) {
        devices_[i]->SetValue((draft_.words[b + 1] & bits[i]) != 0);
        devices_[i]->Enable(draft_.words[b] != 0);
    }
    for (size_t i = 2; i < 20; ++i) {
        if (numbers_[i])
            numbers_[i]->SetValue(draft_.words[b + i]);
        if (enums_[i] && i != 2)
            enums_[i]->SetSelection(draft_.words[b + i]);
    }
    refreshJoystick();
    for (size_t i = 0; i < 3; ++i)
        pressure_[i]->SetValue((draft_.words[b + 8] & (1u << i)) != 0);
    for (size_t i = 0; i < 8; ++i) {
        auto c = draft_.words[b + 120 + i];
        leds_[i]->SetColour(wxColour((c >> 16) & 255, (c >> 8) & 255, c & 255));
    }
    for (size_t i = 0; i < 18; ++i)
        if (calibration_[i])
            calibration_[i]->SetValue(draft_.words[i]);
    refreshBinding();
    refreshing_ = false;
    Layout();
}
void ProfilesPanel::selectControl(int i) {
    inputs_->SetSelection(i);
    art_->select(i);
    if (i < 22) {
        input_ = i;
        editor_->SetSelection(0);
        refreshBinding();
    } else {
        editor_->SetSelection(i == 25 ? 2 : 1);
        auto *p = static_cast<wxScrolledWindow *>(editor_->GetPage(1));
        p->Scroll(0, i == 22 ? 0 : i == 23 ? 8 : 40);
    }
}
void ProfilesPanel::highlight(size_t word) {
    if (word >= SettingsCount)
        return;
    tabs_->SetSelection(word < 32 ? 1 : word < LegacyCount ? 2 : word < irBase(0) ? 4 : 3);
    if (word >= LegacyCount) {
        board_.focus(word);
        return;
    }
    if (word < 32) {
        if (calStatus_)
            calStatus_->SetLabel(w("Check " + settingName(word)));
        if (word < 18 && calibration_[word])
            calibration_[word]->SetFocus();
        return;
    }
    slot_ = (word - 32) / 160;
    refresh();
    auto rel = (word - 32) % 160;
    if (rel >= 32 && rel < 120)
        selectControl(static_cast<int>((rel - 32) / 4));
    else if (rel >= 120 && rel < 128)
        selectControl(25);
    else if (rel >= 128)
        name_->SetFocus();
    else if (rel >= 2 && rel < 20) {
        selectControl(rel < 4 ? 22 : rel < 13 ? 23 : 24);
        if (numbers_[rel])
            numbers_[rel]->SetFocus();
        if (enums_[rel])
            enums_[rel]->SetFocus();
    }
}
void ProfilesPanel::upload() {
    if (auto error = board_.error()) {
        highlight(error->word);
        wxMessageBox(w(error->message), "Invalid infrared burst", wxOK | wxICON_ERROR, tabs_);
        return;
    }
    auto connected = runtime_.view();
    if (calibrationEdited_ && draft_.uid != connected.uid) {
        if (wxMessageBox("The draft calibration came from a different or unknown PCB. Apply it to this "
                         "controller? Review the values on Calibrations first.",
                         "Calibration PCB differs", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this) != wxYES)
            return;
        draft_.uid = connected.uid;
    }
    try {
        setProfileName(draft_.words, slot_, u(name_->GetValue()));
    } catch (const std::exception &e) {
        wxMessageBox(w(e.what()), "Invalid device name", wxOK | wxICON_ERROR, this);
        return;
    }
    if (auto error = validateSettings(draft_.words)) {
        highlight(error->word);
        wxMessageBox(w(error->message), "Configuration needs correction", wxOK | wxICON_ERROR, this);
        return;
    }
    if (!runtime_.saveSettings(draft_.words))
        wxMessageBox("Read the controller's saved settings first and wait for any active command to finish.",
                     "Cannot start upload", wxOK | wxICON_INFORMATION, this);
}
void ProfilesPanel::restoreDefaults(bool all) {
    auto defaults = defaultSettings();
    if (all)
        std::copy(defaults.begin() + 32, defaults.begin() + LegacyCount, draft_.words.begin() + 32);
    else
        std::copy_n(defaults.begin() + profileBase(slot_), 160, draft_.words.begin() + profileBase(slot_));
    draft_.changed(all ? CalibrationCount : profileBase(slot_),
                   all ? ProfileCount * ProfileSize : ProfileSize);
    refresh();
}
void ProfilesPanel::importFile(bool profile) {
    wxFileDialog d(this, "Import settings draft", {}, {}, "Settings JSON (*.json)|*.json",
                   wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (d.ShowModal() != wxID_OK)
        return;
    try {
        std::ifstream in(std::filesystem::path(d.GetPath().ToStdWstring()));
        Json j;
        in >> j;
        auto words = draft_.words;
        if (profile)
            importProfile(words, slot_, j);
        else {
            words = importSettings(j, draft_.words);
            wxArrayString choices;
            choices.Add("Import all settings except PCB calibration");
            choices.Add("Include hardware calibration from this file");
            auto v = runtime_.view();
            std::string uid = j.value("uid", std::string("unknown"));
            int scope =
                wxGetSingleChoiceIndex(w("File PCB UID: " + uid + "\nConnected PCB UID: " + v.uid +
                                         "\nHardware calibration belongs to the PCB it was measured on."),
                                       "Calibration import scope", choices, this);
            if (scope < 0)
                return;
            if (scope == 0)
                std::copy_n(draft_.words.begin(), 32, words.begin());
            else if (wxMessageBox("Replace all PCB calibration values with the imported values? Review them "
                                  "on Calibrations before uploading.",
                                  "Import hardware calibration", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING,
                                  this) != wxYES)
                return;
            else {
                calibrationEdited_ = true;
                draft_.uid = uid;
                draft_.changed(0, CalibrationCount);
            }
        }
        draft_.words = words;
        if (profile)
            draft_.changed(profileBase(slot_), ProfileSize);
        else {
            auto length = j.at("schema") == 1 ? LegacyCount : SettingsCount;
            draft_.changed(CalibrationCount, length - CalibrationCount);
            if (length == SettingsCount)
                board_.refresh();
        }
        refresh();
    } catch (const std::exception &e) {
        wxMessageBox(w(e.what()), "Import rejected", wxOK | wxICON_ERROR, this);
    }
}
void ProfilesPanel::exportFile(bool profile, bool saved) {
    try {
        auto s = runtime_.settingsView();
        if (!saved && !profile && board_.error())
            throw std::runtime_error(board_.error()->message);
        if (saved && !s.loaded)
            throw std::runtime_error("Read controller settings before exporting SAVED state");
        auto v = runtime_.view();
        auto j = profile
                     ? exportProfile(draft_.words, slot_, v.firmware)
                     : exportSettings(saved ? s.saved : draft_.words, v.firmware, saved ? s.uid : draft_.uid);
        j["source"] = saved ? "controller-saved" : "desktop-draft";
        wxFileDialog d(this, "Export settings", {},
                       profile ? "profile.json"
                       : saved ? "controller-saved.json"
                               : "settings-draft.json",
                       "Settings JSON (*.json)|*.json", wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (d.ShowModal() != wxID_OK)
            return;
        std::ofstream out(std::filesystem::path(d.GetPath().ToStdWstring()), std::ios::binary);
        out << j.dump(2) << '\n';
        out.flush();
        if (!out)
            throw std::runtime_error("Could not write complete export");
    } catch (const std::exception &e) {
        wxMessageBox(w(e.what()), "Export failed", wxOK | wxICON_ERROR, this);
    }
}
void ProfilesPanel::update(bool firmwareBusy) {
    auto v = runtime_.view();
    auto s = runtime_.settingsView();
    const bool offerWasd = !v.authorized || (v.profilesSupported && supportsJoystickWasd(v.firmware));
    if (offerWasd != offerWasd_) {
        offerWasd_ = offerWasd;
        auto *choice = enums_[2];
        choice->Clear();
        const auto count = offerWasd_ ? joystickModes.size() : 3;
        for (size_t i = 0; i < count; ++i)
            choice->Append(joystickModes[i]);
        refreshJoystick();
    }
    if (!firmwareBusy && v.profilesSupported && v.authorized && !v.pending && !s.busy &&
        autoGeneration_ != v.generation) {
        adoptRead_ = !draft_.dirty;
        if (runtime_.loadSettings())
            autoGeneration_ = v.generation;
        s = runtime_.settingsView();
    }
    if (s.revision != readRevision_) {
        readRevision_ = s.revision;
        if (adoptRead_ || !draft_.dirty || (!board_.error() && draft_.words == s.saved)) {
            draft_.adopt(s.saved, s.uid);
            calibrationEdited_ = false;
            board_.refresh();
            refresh();
        } else {
            draft_.mergeUntouched(s.saved);
            if (!calibrationEdited_)
                draft_.uid = s.uid;
            board_.refresh(true);
            refresh();
        }
        adoptRead_ = false;
    }
    if (s.captureRevision != captureRevision_) {
        captureRevision_ = s.captureRevision;
        for (size_t i = 0; i < 3; ++i)
            draft_.set(18 + i, s.captured[i]);
        draft_.uid = v.uid;
        calibrationEdited_ = true;
        refresh();
    }
    if (!s.busy)
        adoptRead_ = false;
    board_.update(v, s);
    for (auto *control : fileControls_)
        control->Enable(!s.busy);
    const auto incompatible = joystickCompatibilityError(draft_.words, offerWasd_);
    const bool ready = !firmwareBusy && s.loaded && !s.uncertain && !s.busy && v.profilesSupported &&
                       v.authorized && !v.pending;
    upload_->Enable(ready && incompatible.empty());
    read_->Enable(!firmwareBusy && !s.busy && v.profilesSupported && v.authorized && !v.pending);
    cancel_->Enable(s.busy);
    editable_->Enable(!s.busy);
    slots_->Enable(!s.busy);
    progress_->SetValue(s.busy && s.total ? static_cast<int>(100 * s.completed / s.total) : 0);
    auto heading =
        s.busy             ? s.message
        : !s.error.empty() ? s.error
        : !v.authorized    ? "Offline draft retained; connect in diagnostic COM mode"
        : !v.profilesSupported
            ? "Configuration requires firmware 1.5.0 with schema 2 (992 words). Diagnostics remain available."
            : s.message;
    std::string footer = heading;
    if (s.loaded && v.authorized && v.profilesSupported && !s.busy && s.error.empty()) {
        footer = draft_.dirty ? "Unsaved configuration changes" : "Controller configuration";
        if (s.status.value("migrated", false))
            footer += "  |  Migration pending. Upload writes schema 2. Export before downgrading.";
        else if (s.status.value("restart_required", false))
            footer += "  |  Saved. Reset to activate.";
        else if (!s.status.value("persisted", false))
            footer += "  |  Factory defaults in RAM";
        else
            footer += "  |  Saved settings match the running configuration";
        if (!incompatible.empty())
            footer = incompatible;
        else if (board_.error())
            footer = board_.error()->message;
        else if (auto e = validateSettings(draft_.words))
            footer = e->message;
    }
    if (transferStatus_->GetLabel() != w(footer)) {
        transferStatus_->SetLabel(w(footer));
        transferStatus_->SetToolTip(w(footer));
    }
    if (status_->GetLabel() != w(heading))
        status_->SetLabel(w(heading));
    std::string detail = draft_.dirty ? "DESKTOP DRAFT: unsaved edits" : "DESKTOP DRAFT: unchanged";
    if (s.loaded) {
        detail += "  |  SAVED: " +
                  std::string(s.status.value("migrated", false)    ? "schema 1 expanded in RAM"
                              : s.status.value("persisted", false) ? "schema 2 in flash"
                                                                   : "factory defaults (not persisted)") +
                  "  generation " + std::to_string(s.status.value("generation", 0u)) + "  CRC " +
                  std::to_string(settingsCrc(s.saved));
        if (s.status.contains("ble_keys_ready"))
            detail += !s.status.value("ble_keys_ready", false)      ? "  |  BLE keys unavailable"
                      : s.status.value("ble_keys_persisted", false) ? "  |  BLE keys saved"
                                                                    : "  |  BLE keys in RAM";
        auto active = s.status.value("active_slot", 0u);
        detail += "\nLIVE at boot: " + std::string(slotNames[std::min(active, 4u)]) + "  |  Saved changes " +
                  (s.status.value("restart_required", false) ? "require reset" : "match running settings");
        bool identity = false;
        for (size_t i = 0; i < 5; ++i)
            if (identityChanged(draft_.words, s.saved, i))
                identity = true;
        if (identity)
            detail += "  |  Name/device-class edits change BLE identity; pair again.";
    }
    if (detail_->GetLabel() != w(detail))
        detail_->SetLabel(w(detail));
    if (!s.error.empty() && s.error != lastError_ && s.badWord)
        highlight(*s.badWord);
    lastError_ = s.error;
    if (calStatus_) {
        calStatus_->SetLabel(w("Draft strain: zero " + std::to_string(draft_.words[18]) + ", scale " +
                               std::to_string(std::bit_cast<int32_t>(draft_.words[19])) +
                               " microN/count, flags " + std::to_string(draft_.words[20]) + ". " +
                               (draft_.dirty ? "Draft has unsaved changes. " : "") + s.message));
        capture_->Enable(canTare(v, monotonicMs()) && ready);

        for (size_t i = 0; i < captureButtons_.size(); ++i)
            captureButtons_[i]->Enable(
                (i >= 16 ? canTare(v, monotonicMs())
                         : fresh(v, monotonicMs()) && v.telemetry->raw["adc_valid"] == 1) &&
                !s.busy);
        for (auto *c : calibration_)
            if (c)
                c->Enable(!s.busy);
    }
}
void ProfilesPanel::makeCalibration(wxScrolledWindow *p) {
    auto *box = new wxStaticBoxSizer(wxVERTICAL, p,
                                     "4  Persistent hardware calibration (shared by all five profiles)");
    auto *parent = box->GetStaticBox();
    box->Add(text(parent,
                  "Edit raw ADC channels, not the Test tab's display axis mapping. Capture a physical "
                  "endpoint only when held steady.\nPressure endpoints normalize push depth; they are "
                  "separate from the force calibration in mN above. Full pressure must read below unloaded."),
             0, wxALL, 10);
    auto *grid = new wxFlexGridSizer(5, 8, 8);
    grid->Add(text(parent, "Raw channel"));
    for (auto n : {"Minimum", "Centre", "Maximum", "Deadzone"})
        grid->Add(text(parent, n));
    const char *channels[] = {"ADC0 - inverted HID Y", "ADC1 - inverted HID X", "ADC2 - left analog",
                              "ADC3 - right analog"};
    for (size_t c = 0; c < 4; ++c) {
        grid->Add(text(parent, channels[c]), 0, wxALIGN_CENTER_VERTICAL);
        for (size_t field = 0; field < 4; ++field) {
            size_t index = c * 4 + field;
            auto *col = new wxBoxSizer(wxVERTICAL);
            auto *spin = calibration_[index] = new wxSpinCtrl(
                parent, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(115, -1)), wxSP_ARROW_KEYS, 0, 4095);
            col->Add(spin, 0, wxEXPAND);
            auto change = [this, index, spin] {
                if (!refreshing_) {
                    draft_.set(index, spin->GetValue());
                    calibrationEdited_ = true;
                }
            };
            spin->Bind(wxEVT_SPINCTRL, [change](wxSpinEvent &) { change(); });
            spin->Bind(wxEVT_TEXT, [change](wxCommandEvent &) { change(); });
            auto *b = button(parent, field == 3 ? "Capture jitter" : "Capture raw", [this, c, field, index] {
                auto v = runtime_.view();
                if (!fresh(v, monotonicMs()) || v.telemetry->raw["adc_valid"] != 1)
                    return;
                auto raw = v.telemetry->raw["analog"][c].get<uint32_t>();
                draft_.uid = v.uid;
                calibrationEdited_ = true;
                draft_.set(index, field == 3 ? static_cast<uint32_t>(
                                                   std::abs(static_cast<int>(raw) -
                                                            static_cast<int>(draft_.words[c * 4 + 1])))
                                             : raw);
                refresh();
            });
            captureButtons_.push_back(b);
            col->Add(b, 0, wxTOP, 4);
            grid->Add(col);
        }
    }
    box->Add(grid, 0, wxALL, 10);
    auto *pressure = new wxBoxSizer(wxHORIZONTAL);
    for (size_t i = 16; i < 18; ++i) {
        pressure->Add(text(parent, i == 16 ? "Pressure unloaded" : "Pressure full"), 0,
                      wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
        auto *spin = calibration_[i] = new wxSpinCtrl(parent, wxID_ANY, "", wxDefaultPosition,
                                                      FromDIP(wxSize(100, -1)), wxSP_ARROW_KEYS, 0, 4095);
        pressure->Add(spin, 0, wxRIGHT, 6);
        auto change = [this, i, spin] {
            if (!refreshing_) {
                draft_.set(i, spin->GetValue());
                calibrationEdited_ = true;
            }
        };
        spin->Bind(wxEVT_SPINCTRL, [change](wxSpinEvent &) { change(); });
        spin->Bind(wxEVT_TEXT, [change](wxCommandEvent &) { change(); });
        auto *b = button(parent, "Capture raw", [this, i] {
            auto v = runtime_.view();
            if (canTare(v, monotonicMs())) {
                draft_.set(i, v.telemetry->raw["strain_raw"].get<uint32_t>());
                draft_.uid = v.uid;
                calibrationEdited_ = true;
                refresh();
            }
        });
        captureButtons_.push_back(b);
        pressure->Add(b, 0, wxRIGHT, 16);
    }
    box->Add(pressure, 0, wxALL, 10);
    auto *actions = new wxBoxSizer(wxHORIZONTAL);
    capture_ =
        button(parent, "Capture RAM strain calibration into draft", [this] { runtime_.captureStrain(); });
    actions->Add(capture_, 0, wxRIGHT, 8);
    box->Add(actions, 0, wxALL, 10);
    calStatus_ = new wxStaticText(parent, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(-1, 44)),
                                  wxST_NO_AUTORESIZE);
    calStatus_->SetMinSize(wxSize(-1, std::max(FromDIP(44), 2 * calStatus_->GetCharHeight() + 12)));
    box->Add(calStatus_, 0, wxEXPAND | wxALL, 10);
    box->Add(text(parent,
                  "TARE / CAL update RAM only. Capture stages the coefficients in this desktop draft; "
                  "Upload persists the complete draft.\nRaw endpoint capture does not average or sweep: "
                  "repeat measurements and choose a deadzone that covers observed centre noise."),
             0, wxALL, 10);
    p->GetSizer()->Add(box, 0, wxEXPAND | wxALL, 16);
    refresh();
    p->FitInside();
}
void ProfilesPanel::captureKey() {
    wxDialog dialog(this, wxID_ANY, "Capture a keyboard shortcut", wxDefaultPosition,
                    FromDIP(wxSize(460, 220)));
    auto *s = new wxBoxSizer(wxVERTICAL);
    dialog.SetSizer(s);
    s->Add(text(&dialog,
                "Press a key with optional modifiers. Escape cancels.\nUse the picker for standalone "
                "modifiers, international keys,\nor system shortcuts intercepted by Windows."),
           0, wxALL, 16);
    auto *result = text(&dialog, "Waiting for key...");
    s->Add(result, 1, wxEXPAND | wxALL, 16);
    auto *ok = button(&dialog, "Use captured shortcut", [&dialog] { dialog.EndModal(wxID_OK); });
    ok->Disable();
    s->Add(ok, 0, wxALL, 16);
    uint32_t usage = 0, mods = 0;
    dialog.Bind(wxEVT_CHAR_HOOK, [&](wxKeyEvent &e) {
        unsigned vk = e.GetRawKeyCode();
        if (vk == VK_ESCAPE) {
            dialog.EndModal(wxID_CANCEL);
            return;
        }
        usage = 0;
        if (vk >= 'A' && vk <= 'Z')
            usage = 4 + vk - 'A';
        else if (vk >= '1' && vk <= '9')
            usage = 0x1E + vk - '1';
        else if (vk == '0')
            usage = 0x27;
        else if (vk >= VK_F1 && vk <= VK_F12)
            usage = 0x3A + vk - VK_F1;
        else if (vk >= VK_F13 && vk <= VK_F24)
            usage = 0x68 + vk - VK_F13;
        else if (vk >= VK_NUMPAD1 && vk <= VK_NUMPAD9)
            usage = 0x59 + vk - VK_NUMPAD1;
        else {
            static const std::map<unsigned, uint32_t> map = {
                {VK_RETURN, 0x28},    {VK_BACK, 0x2A},       {VK_TAB, 0x2B},     {VK_SPACE, 0x2C},
                {VK_OEM_MINUS, 0x2D}, {VK_OEM_PLUS, 0x2E},   {VK_OEM_4, 0x2F},   {VK_OEM_6, 0x30},
                {VK_OEM_5, 0x31},     {VK_OEM_1, 0x33},      {VK_OEM_7, 0x34},   {VK_OEM_3, 0x35},
                {VK_OEM_COMMA, 0x36}, {VK_OEM_PERIOD, 0x37}, {VK_OEM_2, 0x38},   {VK_CAPITAL, 0x39},
                {VK_SNAPSHOT, 0x46},  {VK_SCROLL, 0x47},     {VK_PAUSE, 0x48},   {VK_INSERT, 0x49},
                {VK_HOME, 0x4A},      {VK_PRIOR, 0x4B},      {VK_DELETE, 0x4C},  {VK_END, 0x4D},
                {VK_NEXT, 0x4E},      {VK_RIGHT, 0x4F},      {VK_LEFT, 0x50},    {VK_DOWN, 0x51},
                {VK_UP, 0x52},        {VK_NUMLOCK, 0x53},    {VK_DIVIDE, 0x54},  {VK_MULTIPLY, 0x55},
                {VK_SUBTRACT, 0x56},  {VK_ADD, 0x57},        {VK_NUMPAD0, 0x62}, {VK_DECIMAL, 0x63},
                {VK_OEM_102, 0x64},   {VK_APPS, 0x65}};
            auto it = map.find(vk);
            if (it != map.end())
                usage = it->second;
        }
        if (!usage) {
            e.Skip();
            return;
        }
        if (vk == VK_RETURN && (e.GetRawKeyFlags() & 0x01000000))
            usage = 0x58;
        mods = 0;
        const int modifiers[] = {VK_LCONTROL, VK_LSHIFT, VK_LMENU, VK_LWIN,
                                 VK_RCONTROL, VK_RSHIFT, VK_RMENU, VK_RWIN};
        for (int i = 0; i < 8; ++i)
            if (GetKeyState(modifiers[i]) & 0x8000)
                mods |= 1u << i;
        for (auto &[key, label] : keys_)
            if (key == usage)
                result->SetLabel(w(label + "; modifier mask " + std::to_string(mods)));
        ok->Enable();
    });
    if (dialog.ShowModal() == wxID_OK && usage) {
        changed(33 + 4 * input_, usage);
        changed(34 + 4 * input_, mods);
        refreshBinding();
    }
}
bool ProfilesPanel::resourcesReady() const {
    return art_->ready();
}
bool ProfilesPanel::smokeUpload() {
    if (runtime_.view().uid != "SIMULATOR0000000000000001" || !upload_->IsEnabled())
        return false;
    board_.smokeEdit();
    calibration_[1]->SetValue(2050);
    numbers_[5]->SetValue(1250);
    for (auto *c : {calibration_[1], numbers_[5]}) {
        wxCommandEvent e(wxEVT_TEXT, c->GetId());
        e.SetEventObject(c);
        c->GetEventHandler()->ProcessEvent(e);
    }
    if (board_.error() || validateSettings(draft_.words))
        return false;
    wxCommandEvent event(wxEVT_BUTTON, upload_->GetId());
    event.SetEventObject(upload_);
    upload_->GetEventHandler()->ProcessEvent(event);
    return runtime_.settingsView().busy;
}
bool ProfilesPanel::smokeCheck() {
    auto saved = draft_;
    bool wasCalibrationEdited = calibrationEdited_, ok = resourcesReady();
    auto dispatch = [](wxWindow *control, wxEventType type) {
        wxCommandEvent e(type, control->GetId());
        e.SetEventObject(control);
        control->GetEventHandler()->ProcessEvent(e);
    };
    for (size_t slot = 0; slot < 5; ++slot) {
        slot_ = slot;
        refresh();
        size_t b = profileBase(slot);
        transport_->SetSelection(2);
        dispatch(transport_, wxEVT_CHOICE);
        ok &= draft_.words[b] == 2 && draft_.words[b + 1] != 0;
        for (auto *c : devices_)
            c->SetValue(true);
        dispatch(devices_[0], wxEVT_CHECKBOX);
        ok &= draft_.words[b + 1] == 7;
        for (size_t i = 2; i < 20; ++i) {
            if (numbers_[i]) {
                auto old = draft_.words;
                auto value = profileFields[i].maximum;
                numbers_[i]->SetValue(value);
                dispatch(numbers_[i], wxEVT_TEXT);
                old[b + i] = value;
                ok &= draft_.words == old;
            }
            if (enums_[i]) {
                auto old = draft_.words;
                int value = static_cast<int>(profileFields[i].maximum);
                enums_[i]->SetSelection(value);
                dispatch(enums_[i], wxEVT_CHOICE);
                old[b + i] = value;
                ok &= draft_.words == old;
            }
        }
        for (size_t i = 0; i < 3; ++i)
            pressure_[i]->SetValue(true);
        dispatch(pressure_[0], wxEVT_CHECKBOX);
        ok &= draft_.words[b + 8] == 7;
        for (size_t i = 0; i < 8; ++i) {
            wxColour c(0x12, static_cast<unsigned char>(i), 0xAB);
            leds_[i]->SetColour(c);
            wxColourPickerEvent e(leds_[i], leds_[i]->GetId(), c);
            leds_[i]->GetEventHandler()->ProcessEvent(e);
            ok &= draft_.words[b + 120 + i] == (0x1200ABu | (static_cast<uint32_t>(i) << 8));
        }
        name_->SetValue("Schema test");
        ok &= profileName(draft_.words, slot) == "Schema test";
        for (int i = 0; i < 22; ++i) {
            selectControl(i);
            gamepad_->Check(30, true);
            keyboard_->SetSelection(1);
            setChecks(modifiers_, 0xA5);
            setChecks(mouse_, 7);
            dispatch(keyboard_, wxEVT_CHOICE);
            ok &= draft_.words[b + 33 + 4 * i] == 4 && draft_.words[b + 34 + 4 * i] == 0xA5 &&
                  draft_.words[b + 35 + 4 * i] == 7 && (draft_.words[b + 32 + 4 * i] & 0x80000000u);
        }
        for (int i = 0; i < 26; ++i)
            selectControl(i);
    }
    for (size_t i = 0; i < 18; ++i)
        if (calibration_[i]) {
            auto old = draft_.words;
            calibration_[i]->SetValue(123);
            dispatch(calibration_[i], wxEVT_TEXT);
            old[i] = 123;
            ok &= draft_.words == old;
        }
    slot_ = 0;
    draft_ = saved;
    calibrationEdited_ = wasCalibrationEdited;
    refresh();
    selectControl(1);
    return ok && board_.smokeCheck();
}
} // namespace ew
