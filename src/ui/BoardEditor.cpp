#include "BoardEditor.h"
#include <wx/dcbuffer.h>
#include <numeric>
#include <algorithm>
namespace ew {
namespace {
wxString w(const std::string &value) {
    return wxString::FromUTF8(value);
}
wxStaticText *line(wxWindow *p, wxSizer *s, const wxString &value, bool bold = false) {
    auto *label = new wxStaticText(p, wxID_ANY, value);
    if (bold)
        label->SetFont(p->GetFont().Bold());
    s->Add(label, 0, wxEXPAND | wxALL, p->FromDIP(6));
    return label;
}
wxStaticText *status(wxWindow *p, wxSizer *s, int lines) {
    auto *label = new wxStaticText(p, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxST_NO_AUTORESIZE);
    label->SetMinSize(wxSize(-1, lines * (label->GetCharHeight() + p->FromDIP(4))));
    s->Add(label, 0, wxEXPAND | wxALL, p->FromDIP(6));
    return label;
}
void set(wxStaticText *t, const wxString &value) {
    if (t->GetLabel() != value) {
        t->SetLabel(value);
        t->SetToolTip(value);
    }
}
wxChoice *choice(wxWindow *parent, std::initializer_list<const char *> names) {
    auto *c = new wxChoice(parent, wxID_ANY);
    for (auto n : names)
        c->Append(n);
    return c;
}
wxSpinCtrl *spin(wxWindow *parent, int low, int high, std::function<void()> changed) {
    auto *c = new wxSpinCtrl(parent, wxID_ANY, "", wxDefaultPosition, parent->FromDIP(wxSize(120, -1)),
                             wxSP_ARROW_KEYS, low, high, low);
    c->Bind(wxEVT_TEXT, [changed](wxCommandEvent &) { changed(); });
    c->Bind(wxEVT_SPINCTRL, [changed](wxSpinEvent &) { changed(); });
    return c;
}
void field(wxFlexGridSizer *g, wxWindow *control, const wxString &title) {
    g->Add(new wxStaticText(control->GetParent(), wxID_ANY, title), 0, wxALIGN_CENTER_VERTICAL);
    g->Add(control, 0, wxEXPAND);
    control->SetName(title);
}
wxFlexGridSizer *grid(wxWindow *p, wxSizer *s) {
    auto *g = new wxFlexGridSizer(2, p->FromDIP(7), p->FromDIP(14));
    g->AddGrowableCol(1);
    s->Add(g, 0, wxEXPAND | wxALL, p->FromDIP(7));
    return g;
}
wxButton *action(wxWindow *p, const wxString &title, std::function<void()> fn) {
    auto *c = new wxButton(p, wxID_ANY, title);
    c->Bind(wxEVT_BUTTON, [fn](wxCommandEvent &) { fn(); });
    return c;
}
std::string wakeReason(unsigned value) {
    std::string result;
    for (auto [bit, name] : {std::pair{1, "button"}, {2, "motion"}, {4, "USB power"}})
        if (value & bit) {
            if (!result.empty())
                result += " + ";
            result += name;
        }
    return result.empty() ? "none" : result;
}
} // namespace
class BurstPreview final : public wxPanel {
  public:
    explicit BurstPreview(wxWindow *parent) : wxPanel(parent) {
        SetMinSize(FromDIP(wxSize(320, 56)));
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, [this](wxPaintEvent &) {
            wxAutoBufferedPaintDC dc(this);
            auto size = GetClientSize();
            dc.SetBackground(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW)));
            dc.Clear();
            if (pulses_.empty())
                return;
            auto total = std::accumulate(pulses_.begin(), pulses_.end(), 0u);
            const int pad = FromDIP(8), width = std::max(1, size.x - 2 * pad), bottom = size.y - pad;
            dc.SetPen(wxPen(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT)));
            dc.DrawLine(pad, bottom, pad + width, bottom);
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT)));
            uint32_t t = 0;
            for (size_t i = 0; i < pulses_.size(); ++i) {
                auto x = [&] { return pad + static_cast<int>(uint64_t(t) * width / total); };
                int start = x();
                t += pulses_[i];
                if (i % 2 == 0)
                    dc.DrawRectangle(start, pad, std::max(1, x() - start), bottom - pad);
            }
        });
    }
    void show(std::vector<uint32_t> p) {
        pulses_ = std::move(p);
        Refresh();
    }

  private:
    std::vector<uint32_t> pulses_;
};
void BoardEditor::build(wxScrolledWindow *ir, wxScrolledWindow *modules) {
    ir_ = ir;
    modules_ = modules;
    auto *root = ir->GetSizer();
    line(ir, root, "Infrared hotkeys across all startup profiles", true);
    line(ir, root,
         "Hold Function and press the indicated button. Release the chord to rearm. The controller accepts "
         "one trigger per second.");
    auto *columns = new wxBoxSizer(wxHORIZONTAL);
    root->Add(columns, 0, wxEXPAND | wxALL, 6);
    for (size_t slot = 0; slot < 2; ++slot) {
        auto &k = keys_[slot];
        auto *card = new wxStaticBoxSizer(wxVERTICAL, ir,
                                          slot ? "Hotkey 2   /   Function + bit 7   (row 1, column 3)"
                                               : "Hotkey 1   /   Function + bit 3   (row 0, column 3)");
        columns->Add(card, 1, wxEXPAND | wxALL, 6);
        auto *p = card->GetStaticBox();
        auto *g = grid(p, card);
        auto changed = [this, slot] {
            if (!changing_)
                readKey(slot);
        };
        k.protocol = choice(p, {"Disabled", "Samsung32", "NEC32", "Raw envelope"});
        k.protocol->Bind(wxEVT_CHOICE, [changed](wxCommandEvent &) { changed(); });
        field(g, k.protocol, "Protocol");
        k.code = new wxTextCtrl(p, wxID_ANY);
        k.code->Bind(wxEVT_TEXT, [changed](wxCommandEvent &) { changed(); });
        field(g, k.code, "32-bit code (hex, MSB first)");
        field(g, k.repeat = spin(p, 1, 4, changed), "Complete frames");
        field(g, k.gap = spin(p, 20, 500, changed), "Gap between frames (ms)");
        field(g, k.carrier = spin(p, 30000, 56000, changed), "Carrier (Hz)");
        line(p, card, L"Raw durations in µs   /   mark, space, mark, …", true);
        k.raw =
            new wxTextCtrl(p, wxID_ANY, "", wxDefaultPosition, p->FromDIP(wxSize(330, 76)), wxTE_MULTILINE);
        k.raw->SetHint("4500, 4500, 560, 1690, 560");
        k.raw->Bind(wxEVT_TEXT, [changed](wxCommandEvent &) { changed(); });
        card->Add(k.raw, 0, wxEXPAND | wxALL, 7);
        line(p, card, L"1–63 values, odd count. Each 100–20000 µs. Up to 200 ms per frame.");
        k.preview = new BurstPreview(p);
        card->Add(k.preview, 0, wxEXPAND | wxALL, 7);
        k.summary = status(p, card, 2);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        buttons->Add(action(p, "Restore hotkey default",
                            [this, slot] {
                                auto defaults = defaultSettings();
                                auto b = irBase(slot);
                                std::copy_n(defaults.begin() + b, IrSize, draft_.words.begin() + b);
                                draft_.changed(irBase(slot), IrSize);
                                showKey(slot);
                            }),
                     0, wxRIGHT, 8);
        buttons->Add(action(p, "Copy from other hotkey", [this, slot] {
            if (keys_[1 - slot].error) {
                wxMessageBox("Correct the other hotkey first.", "Cannot copy", wxOK, ir_);
                return;
            }
            std::copy_n(draft_.words.begin() + irBase(1 - slot), IrSize, draft_.words.begin() + irBase(slot));
            draft_.changed(irBase(slot), IrSize);
            showKey(slot);
        }));
        card->Add(buttons, 0, wxALL, 7);
    }
    irStatus_ = status(ir, root, 1);
    line(ir, root,
         "Preview shows one frame. Filled bars are carrier marks. Transmission is triggered on the "
         "controller. Stop All cancels an active burst.");
    root = modules->GetSizer();
    line(modules, root, "Board settings across all startup profiles", true);
    line(modules, root,
         "Upload Configuration saves all tabs together. Reset the controller to activate changes.");
    auto *row = new wxBoxSizer(wxHORIZONTAL);
    root->Add(row, 0, wxEXPAND | wxALL, 6);
    auto *display = new wxStaticBoxSizer(wxVERTICAL, modules, "Attached OLED display");
    auto *power = new wxStaticBoxSizer(wxVERTICAL, modules, "Sleep, battery and motors");
    row->Add(display, 1, wxEXPAND | wxALL, 6);
    row->Add(power, 1, wxEXPAND | wxALL, 6);
    auto *d = display->GetStaticBox();
    auto *g = grid(d, display);
    field(g, model_ = choice(d, {"None", "SSD1306", "SSD1315", "GME64128", "GME32128"}), "Module");
    field(g, geometry_ = choice(d, {"128 x 32", "128 x 64"}), "Resolution (pixels)");
    field(g, address_ = choice(d, {"0x3C (60)", "0x3D (61)"}), "7-bit I2C address");
    for (auto *c : {model_, geometry_, address_})
        c->Bind(wxEVT_CHOICE, [this](wxCommandEvent &) { readModule(); });
    line(d, display, "GME presets select their required resolution.\nNone disables OLED communication.");
    line(d, display,
         "The OLED shows battery level. It initializes at boot and wake.\nAn I2C error disables the display "
         "until initialization runs again.");
    display->Add(action(d, "Restore display defaults",
                        [this] {
                            auto defaults = defaultSettings();
                            std::copy_n(defaults.begin() + 832, 4, draft_.words.begin() + 832);
                            draft_.changed(832, 4);
                            showModule();
                        }),
                 0, wxALL, 8);
    auto *p = power->GetStaticBox();
    g = grid(p, power);
    auto changed = [this] {
        if (!changing_)
            readModule();
    };
    field(g, power_[0] = spin(p, 0, 86400, changed), "Sleep after (seconds)");
    field(g, power_[1] = spin(p, 2801, 4200, changed), "Low battery (mV)");
    field(g, power_[2] = spin(p, 2800, 4199, changed), "Critical battery (mV)");
    field(g, power_[3] = spin(p, 0, 100, changed), "Motor duty cap (%)");
    line(p, power,
         "Sleep applies on battery only. Zero disables sleep.\nBelow the thresholds, the D-pad blinks orange "
         "or red.\nA zero motor cap disables both motors.");
    powerHint_ = status(p, power, 2);
    power->Add(action(p, "Restore power defaults",
                      [this] {
                          auto defaults = defaultSettings();
                          std::copy_n(defaults.begin() + 836, 4, draft_.words.begin() + 836);
                          draft_.changed(836, 4);
                          showModule();
                      }),
               0, wxALL, 8);
    auto *live = new wxStaticBoxSizer(wxVERTICAL, modules, "Live diagnostics");
    root->Add(live, 0, wxEXPAND | wxALL, 12);
    displayStatus_ = status(live->GetStaticBox(), live, 2);
    powerStatus_ = status(live->GetStaticBox(), live, 5);
    refresh();
    ir->FitInside();
    modules->FitInside();
}
void BoardEditor::showModule() {
    changing_ = true;
    auto &s = draft_.words;
    model_->SetSelection(s[832]);
    geometry_->SetSelection(s[834] == 32 ? 0 : 1);
    address_->SetSelection(s[835] - 60);
    for (size_t i = 0; i < 4; ++i)
        power_[i]->SetValue(s[836 + i]);
    changing_ = false;
    readModule();
}
void BoardEditor::readModule() {
    if (changing_)
        return;
    auto model = static_cast<uint32_t>(model_->GetSelection());
    if (model >= 3)
        geometry_->SetSelection(model == 3 ? 1 : 0);
    geometry_->Enable(model == 1 || model == 2);
    address_->Enable(model != 0);
    if (draft_.words[832] != model)
        draft_.changed(832, 4);
    draft_.set(832, model);
    draft_.set(834, geometry_->GetSelection() ? 64 : 32);
    draft_.set(835, address_->GetSelection() + 60);
    for (size_t i = 0; i < 4; ++i)
        draft_.set(836 + i, power_[i]->GetValue());
    auto &s = draft_.words;
    set(powerHint_, s[837] <= s[838]
                        ? wxString("Low battery must be above critical.")
                        : wxString::Format("A 10%% motor request gives %u%% physical duty.", s[839] / 10));
}
void BoardEditor::showKey(size_t slot) {
    auto &k = keys_[slot];
    auto b = irBase(slot);
    auto &s = draft_.words;
    changing_ = true;
    k.protocol->SetSelection(s[b]);
    k.code->ChangeValue(wxString::Format("0x%08X", s[b + 1]));
    k.repeat->SetValue(s[b + 2]);
    k.gap->SetValue(s[b + 3]);
    k.carrier->SetValue(s[b + 5]);
    wxString durations;
    for (size_t i = 0; i < s[b + 4]; ++i) {
        if (i)
            durations += ", ";
        durations += wxString::Format("%u", s[b + 8 + i]);
    }
    k.raw->ChangeValue(durations);
    changing_ = false;
    readKey(slot);
}
void BoardEditor::readKey(size_t slot) {
    auto &k = keys_[slot];
    auto b = irBase(slot);
    int protocol = k.protocol->GetSelection();
    k.code->Enable(protocol == 1 || protocol == 2);
    k.raw->Enable(protocol == 3);
    k.repeat->Enable(protocol != 0);
    k.gap->Enable(protocol != 0 && k.repeat->GetValue() > 1);
    k.carrier->Enable(protocol != 0);
    auto temp = draft_.words;
    temp[b] = protocol;
    temp[b + 2] = k.repeat->GetValue();
    temp[b + 3] = k.gap->GetValue();
    temp[b + 5] = k.carrier->GetValue();
    temp[b + 4] = 0;
    std::fill_n(temp.begin() + b + 8, 64, 0);
    try {
        if (protocol == 1 || protocol == 2)
            temp[b + 1] = parseIrCode(k.code->GetValue().ToStdString(wxConvUTF8));
        if (protocol == 3) {
            auto pulses = parseEnvelope(k.raw->GetValue().ToStdString(wxConvUTF8));
            temp[b + 4] = static_cast<uint32_t>(pulses.size());
            std::copy(pulses.begin(), pulses.end(), temp.begin() + b + 8);
        }
        auto frame = irEnvelope(temp, slot);
        uint32_t us = std::accumulate(frame.begin(), frame.end(), 0u);
        auto burst = us * temp[b + 2] + 1000u * (temp[b + 2] - 1) * temp[b + 3];
        k.preview->show(frame);
        k.error.reset();
        k.summary->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT));
        set(k.summary, protocol
                           ? wxString::Format("%u durations   /   %.2f ms per frame   /   %.2f ms total",
                                              static_cast<unsigned>(frame.size()), us / 1000., burst / 1000.)
                           : wxString("Disabled. This chord remains available for normal input."));
        if (draft_.words != temp) {
            draft_.words = temp;
            draft_.changed(b, IrSize);
        }
    } catch (const std::exception &e) {
        k.error = SettingsError{b + (protocol == 3 ? 4 : 1),
                                std::string("IR hotkey ") + std::to_string(slot + 1) + ": " + e.what()};
        k.preview->show({});
        k.summary->SetForegroundColour(wxColour("#B4232C"));
        set(k.summary, w(e.what()));
        draft_.dirty = true;
    }
}
void BoardEditor::refresh(bool keepInvalid) {
    if (!ir_)
        return;
    showModule();
    for (size_t i = 0; i < keys_.size(); ++i)
        if (!keepInvalid || !keys_[i].error)
            showKey(i);
}
std::optional<SettingsError> BoardEditor::error() const {
    for (auto &k : keys_)
        if (k.error)
            return k.error;
    return {};
}
void BoardEditor::focus(size_t word) {
    if (word >= SettingsCount)
        return;
    if (word >= irBase(0)) {
        auto slot = (word - irBase(0)) / IrSize;
        auto &k = keys_[slot];
        wxWindow *controls[] = {k.protocol, k.code, k.repeat, k.gap, k.raw, k.carrier};
        auto i = word - irBase(slot);
        (i < 6 ? controls[i] : k.raw)->SetFocus();
    } else if (word >= 832) {
        wxWindow *controls[] = {model_,    geometry_, geometry_, address_,
                                power_[0], power_[1], power_[2], power_[3]};
        controls[std::min<size_t>(word - 832, 7)]->SetFocus();
    }
}
void BoardEditor::update(const SessionView &v, const SettingsView &s) {
    ir_->Enable(!s.busy);
    modules_->Enable(!s.busy);
    if (s.busy || !fresh(v, monotonicMs()) || !v.telemetry->raw.contains("power_state")) {
        auto msg = s.busy ? "Telemetry paused during configuration transfer."
                          : "Waiting for fresh firmware 1.5 telemetry.";
        for (auto *t : {irStatus_, displayStatus_, powerStatus_})
            set(t, msg);
        return;
    }
    auto &r = v.telemetry->raw;
    auto value = [&](const char *key) { return r.contains(key) ? r[key].dump() : std::string("--"); };
    auto flag = [&](const char *key, const char *on, const char *off) -> std::string {
        return !r.contains(key) ? "unknown" : r[key] == 1 ? on : off;
    };
    set(irStatus_, w("Transmitter   " + flag("ir_ready", "ready", "unavailable") + "   /   " +
                     flag("ir_busy", "sending", "idle") + "   /   Frames " + value("ir_frames") +
                     "   /   Errors " + value("ir_errors")));
    auto &live = s.live;
    std::string oled = s.loaded ? model_->GetString(live[832]).ToStdString() : "unknown";
    set(displayStatus_, w("OLED   " + oled + "   /   " + flag("oled_active", "active", "inactive") +
                          "   /   I2C errors " + value("oled_errors") +
                          "\nAn active task confirms communication only. Check the image on the display."));
    const char *states[] = {"active", "preparing sleep", "asleep"};
    std::string battery = r["adc_valid"] == 1
                              ? value("battery_mv") + " mV   /   " + value("battery_percent") + "%"
                              : "ADC invalid";
    std::string led = "profile colours";
    if (r["bq"][3] == 1 && r["adc_valid"] == 1 && s.loaded) {
        auto mv = r.at("battery_mv").get<unsigned>();
        if (mv < live[838])
            led = "critical (red blink)";
        else if (mv < live[837])
            led = "low (orange blink)";
    } else if (r["bq"][3] == 0 && r["bq"][2] == 0 && r["bq"][4] == 0 && r.contains("battery_percent") &&
               r["adc_valid"] == 1)
        led = "charging gauge " + std::to_string(r["battery_percent"].get<unsigned>() * 12 / 100) + "/12";
    set(powerStatus_,
        w("Battery   " + battery + "   /   " + batteryState(r) + "   /   Expected LEDs   " + led +
          "\nPower   " + states[r["power_state"].get<unsigned>()] + "   /   Idle " + value("idle_ms") +
          " ms   /   Sleeps " + value("sleep_count") + "   /   Wakes " + value("wake_count") +
          "\nLast wake   " +
          (r.contains("wake_reason") ? wakeReason(r["wake_reason"].get<unsigned>()) : "unknown") +
          "   /   Motion wake " + flag("motion_wake_ready", "ready", "not armed") + "\nLive motor cap   " +
          (s.loaded ? std::to_string(live[839]) : "--") + "%   /   Physical duty   L " +
          r["haptic"][0].dump() + "%   R " + r["haptic"][1].dump() + "%\nTimer compare (L, R)   " +
          value("haptic_ccr") + "   /   Motor pins (L, R)   " + value("haptic_pins")));
}
void BoardEditor::smokeEdit() {
    model_->SetSelection(4);
    power_[0]->SetValue(180);
    readModule();
    keys_[0].protocol->SetSelection(2);
    keys_[0].code->SetValue("0x80000001");
    readKey(0);
    keys_[1].protocol->SetSelection(3);
    keys_[1].raw->SetValue("9000, 4500, 560, 1690, 560");
    readKey(1);
}
bool BoardEditor::smokeCheck() {
    auto original = draft_;
    model_->SetSelection(4);
    readModule();
    bool ok = draft_.words[834] == 32 && !geometry_->IsEnabled();
    model_->SetSelection(3);
    readModule();
    ok &= draft_.words[834] == 64;
    model_->SetSelection(2);
    geometry_->SetSelection(0);
    address_->SetSelection(1);
    readModule();
    ok &= draft_.words[832] == 2 && draft_.words[834] == 32 && draft_.words[835] == 61;
    for (size_t slot = 0; slot < 2; ++slot) {
        auto &k = keys_[slot];
        auto b = irBase(slot);
        k.protocol->SetSelection(3);
        k.raw->SetValue("560 560");
        ok &= error().has_value();
        k.raw->SetValue("560, 1690, 560");
        readKey(slot);
        ok &= !error() && draft_.words[b + 4] == 3 && draft_.words[b + 9] == 1690;
        k.protocol->SetSelection(2);
        k.code->SetValue("0xFFFFFFFF");
        readKey(slot);
        ok &= draft_.words[b + 1] == UINT32_MAX && draft_.words[b + 4] == 0 && draft_.words[b + 8] == 0;
    }
    draft_ = original;
    refresh();
    return ok && draft_.words == original.words;
}
} // namespace ew
