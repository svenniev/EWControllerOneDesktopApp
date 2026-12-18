#include "MainFrame.h"
#include <wx/statline.h>
#include <windows.h>
#include <wx/stdpaths.h>
#include <wx/filedlg.h>
#include <wx/textdlg.h>
#include <wx/dcmemory.h>
#include <wx/dcclient.h>
#include <wx/display.h>
#include <fstream>
#include <limits>
#include <cmath>

namespace ew {
extern int appExitCode;
namespace {
wxString w(const std::string &s) {
    return wxString::FromUTF8(s);
}
std::string u(const wxString &s) {
    return s.ToStdString(wxConvUTF8);
}
void set(wxStaticText *control, const wxString &text) {
    if (control->GetLabel() != text)
        control->SetLabel(text);
}
void enabled(wxWindow *c, bool on, const wxString &reason) {
    c->Enable(on);
    c->SetToolTip(on ? wxString() : reason);
}
std::filesystem::path path(const wxString &s) {
    return std::filesystem::path(s.ToStdWstring());
}
} // namespace
int MainFrame::dip(int n) const {
    return FromDIP(n * layoutScale_ / 100);
}
wxStaticText *MainFrame::label(wxWindow *p, const wxString &text) {
    auto *t = new wxStaticText(p, wxID_ANY, text, wxDefaultPosition, wxDefaultSize, wxST_NO_AUTORESIZE);
    return t;
}
wxButton *MainFrame::button(wxWindow *p, const wxString &text, const std::function<void()> &action) {
    auto *b = new wxButton(p, wxID_ANY, text);
    b->Bind(wxEVT_BUTTON, [action](wxCommandEvent &) { action(); });
    return b;
}
wxScrolledWindow *MainFrame::page(const wxString &title) {
    auto *p = new wxScrolledWindow(notebook_);
    p->SetScrollRate(dip(8), dip(8));
    p->SetSizer(new wxBoxSizer(wxVERTICAL));
    notebook_->AddPage(p, title);
    return p;
}
wxStaticBoxSizer *MainFrame::card(wxWindow *p, const wxString &title, const std::string &badge) {
    auto *box = new wxStaticBoxSizer(wxVERTICAL, p, title);
    box->GetStaticBox()->SetBackgroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW));
    if (!badge.empty()) {
        auto *status = label(box->GetStaticBox(), L"○  Missing — waiting for telemetry");
        status->SetMinSize(wxSize(-1, dip(20)));
        badges_[badge] = status;
        box->Add(status, 0, wxEXPAND | wxLEFT | wxRIGHT, dip(8));
    }
    return box;
}
MainFrame::MainFrame(bool simulate, bool smoke, int scale, std::wstring hardwareSmoke)
    : wxFrame(nullptr, wxID_ANY, "EW Controller One"), simulate_(simulate), smoke_(smoke),
      layoutScale_(smoke ? std::clamp(scale, 100, 200) : 100), flash_(simulate), timer_(this) {
    hardwareSmokePort_ = std::move(hardwareSmoke);
    SetIcon(wxIcon("IDI_APP_ICON", wxBITMAP_TYPE_ICO_RESOURCE));
    dataDir_ = path(wxStandardPaths::Get().GetUserLocalDataDir());
    if (smoke_) {
        smokeDir_ = std::filesystem::current_path() / ("ui-smoke-" + std::to_string(scale));
        dataDir_ = smokeDir_;
    }
    if (!hardwareSmokePort_.empty()) {
        smokeDir_ = std::filesystem::current_path() / "hardware-ui";
        dataDir_ = smokeDir_;
    }
    std::filesystem::create_directories(dataDir_);
    if (smoke_) {
        std::ofstream clearResult(smokeDir_ / "result.txt");
    }
    for (size_t i = 0; i < labels_.size(); ++i)
        labels_[i] = w(buttonLabels[i]);
    try {
        std::ifstream f(dataDir_ / "preferences.json");
        if (f) {
            Json j;
            f >> j;
            for (size_t i = 0; i < 16; ++i)
                if (j.contains("labels") && j["labels"].size() == 16 && j["labels"][i].is_string())
                    labels_[i] = w(j["labels"][i].get<std::string>()).Left(32);
            if (!j.contains("physical_mapping") && labels_[3] == "Left trigger" &&
                labels_[7] == "Right trigger") {
                labels_[3] = "Right trigger";
                labels_[7] = "Left trigger";
            }
        }
    } catch (...) {
    }
    HIGHCONTRASTW hc{sizeof(hc)};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0);
    highContrast_ = (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
    auto font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
    if (smoke_)
        font.SetPointSize(std::max(8, font.GetPointSize() * layoutScale_ / 100));
    SetFont(font);
    SetClientSize(wxSize(dip(1280), dip(900)));
    SetMinSize(wxSize(FromDIP(1040), FromDIP(720)));
    auto *root = new wxPanel(this);
    auto *outer = new wxBoxSizer(wxVERTICAL);
    root->SetSizer(outer);
    auto *top = new wxBoxSizer(wxHORIZONTAL);
    auto *product = label(root, "EW Controller One");
    product->SetFont(font.Bold());
    top->Add(product, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, dip(16));
    ports_ = new wxChoice(root, wxID_ANY);
    ports_->SetMinSize(wxSize(dip(340), -1));
    top->Add(ports_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, dip(8));
    refresh_ = button(root, "&Refresh", [this] { refreshPorts(); });
    top->Add(refresh_, 0, wxRIGHT, dip(8));
    connect_ = button(root, "&Connect", [this] { connect(); });
    top->Add(connect_, 0, wxRIGHT, dip(16));
    battery_ = label(root, L"Battery —  Unknown");
    battery_->SetMinSize(wxSize(dip(280), -1));
    top->Add(battery_, 0, wxALIGN_CENTER_VERTICAL);
    outer->Add(top, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, dip(24));
    state_ = label(
        root, simulate ? L"SIMULATOR  •  Disconnected — no real COM or programmer access"
                       : L"Disconnected — select a port; INFO must identify EWControllerOne / protocol 1");
    outer->Add(state_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP | wxBOTTOM, dip(16));
    notebook_ = new wxNotebook(root, wxID_ANY);
    auto *uploadPage = page("Upload Firmware");
    auto *calPage = page("Calibrations");
    profiles_ = new ProfilesPanel(notebook_, runtime_);
    notebook_->AddPage(profiles_, "Profiles");
    auto *irPage = page("IR Bursts");
    auto *modulesPage = page("Modules");
    auto *testPage = page("Test");
    makeUpload(uploadPage);
    makeCalibration(calPage);
    profiles_->makeCalibration(calPage);
    makeTest(testPage);
    notebook_->SetSelection(5);
    outer->Add(notebook_, 1, wxEXPAND | wxLEFT | wxRIGHT, dip(24));
    auto *safety = new wxBoxSizer(wxHORIZONTAL);
    globalFault_ = label(root, L"Outputs locked — connect and wait for fresh telemetry");
    globalFault_->SetMinSize(wxSize(1, globalFault_->GetCharHeight() + FromDIP(6)));
    safety->Add(globalFault_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, dip(16));
    profiles_->makeSharedControls(root, outer, safety, irPage, modulesPage);
    stop_ = button(root, "&Stop All", [this] { send(Command::Stop); });
    if (!highContrast_) {
        stop_->SetForegroundColour(*wxWHITE);
        stop_->SetBackgroundColour(wxColour("#B4232C"));
    }
    stop_->SetMinSize(wxSize(FromDIP(130), FromDIP(34)));
    safety->Add(stop_, 0);
    outer->Add(safety, 0, wxEXPAND | wxALL, dip(16));
    auto *frameSizer = new wxBoxSizer(wxVERTICAL);
    frameSizer->Add(root, 1, wxEXPAND);
    SetSizer(frameSizer);
    CreateStatusBar(2);
    int widths[] = {FromDIP(410), -1};
    GetStatusBar()->SetStatusWidths(2, widths);
    Bind(wxEVT_TIMER, &MainFrame::update, this);
    Bind(wxEVT_CLOSE_WINDOW, &MainFrame::close, this);
    wxAcceleratorEntry entry;
    entry.Set(wxACCEL_CTRL | wxACCEL_SHIFT, 'S', stop_->GetId());
    SetAcceleratorTable(wxAcceleratorTable(1, &entry));
    if (simulate_) {
        ports_->Append(L"SIMULATOR — deterministic Controller One / no hardware");
        ports_->SetSelection(0);
        ports_->Disable();
        refresh_->Disable();
        flash_.inspect({});
        runtime_.connect(true);
    } else
        refreshPorts();
    timer_.Start(33);
    smokeStart_ = monotonicMs();
    Centre();
}
void MainFrame::makeTest(wxScrolledWindow *p) {
    auto *grid = new wxFlexGridSizer(3, 2, dip(8), dip(8));
    grid->AddGrowableCol(0);
    grid->AddGrowableCol(1);
    auto *matrix = card(p, L"Buttons · physical row / column mapping", "buttons");
    auto *mp = matrix->GetStaticBox();
    auto *cells = new wxGridSizer(4, 4, dip(4), dip(4));
    for (size_t i = 0; i < 16; ++i) {
        buttons_[i] = new wxStaticText(
            mp, wxID_ANY, wxString::Format(L"%02u  ○\n", static_cast<unsigned>(i)) + labels_[i],
            wxDefaultPosition, wxDefaultSize, wxALIGN_CENTER | wxBORDER_SIMPLE | wxST_NO_AUTORESIZE);
        buttons_[i]->SetMinSize(wxSize(dip(108), buttons_[i]->GetCharHeight() * 2 + dip(4)));
        buttons_[i]->SetToolTip(wxString::Format(
            "Row %u, column %u, firmware bit %u. Double-click to rename this local label.",
            static_cast<unsigned>(i / 4), static_cast<unsigned>(i % 4), static_cast<unsigned>(i)));
        buttons_[i]->Bind(wxEVT_LEFT_DCLICK, [this, i](wxMouseEvent &) {
            wxTextEntryDialog d(this, "Local label only; firmware bit mapping remains fixed.",
                                "Rename button", labels_[i]);
            if (d.ShowModal() == wxID_OK)
                labels_[i] = d.GetValue().Left(32);
        });
        cells->Add(buttons_[i], 1, wxEXPAND);
    }
    matrix->Add(cells, 1, wxEXPAND | wxALL, dip(8));
    fields_["buttons"] = label(mp, L"Mask 0x0000 • Ghosting unknown");
    matrix->Add(fields_["buttons"], 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(8));
    grid->Add(matrix, 1, wxEXPAND);
    auto *analog = card(p, L"Analog · raw counts / full-scale percent", "analog");
    auto *ap = analog->GetStaticBox();
    auto *ar = new wxBoxSizer(wxHORIZONTAL);
    joystick_ = new Plot(ap, PlotKind::Joystick, wxSize(dip(115), dip(115)));
    ar->Add(joystick_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, dip(8));
    auto *scales = new wxBoxSizer(wxVERTICAL);
    const char *names[] = {"Joystick X", "Joystick Y", "Left Analog", "Right Analog"};
    for (int i = 0; i < 4; ++i) {
        analogText_[i] = label(ap, w(names[i]) + L"  —");
        analogText_[i]->SetMinSize(wxSize(dip(290), dip(16)));
        scales->Add(analogText_[i], 0, wxEXPAND);
        analog_[i] = new wxGauge(ap, wxID_ANY, 4095, wxDefaultPosition, wxSize(-1, dip(6)));
        scales->Add(analog_[i], 0, wxEXPAND | wxBOTTOM, dip(4));
    }
    ar->Add(scales, 1, wxEXPAND);
    analog->Add(ar, 1, wxEXPAND | wxALL, dip(8));
    fields_["adc"] = label(ap, L"ADC unknown • VDDA —");
    analog->Add(fields_["adc"], 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(8));
    grid->Add(analog, 1, wxEXPAND);
    auto *imu = card(p, L"IMU · accelerometer / gyroscope", "imu");
    auto *ip = imu->GetStaticBox();
    fields_["imu"] = label(
        ip,
        L"Acceleration XYZ — g\nGyroscope XYZ — °/s\nTemperature — °C\nID — / address —   INT1 —   INT2 —");
    fields_["imu"]->SetMinSize(wxSize(-1, dip(70)));
    imu->Add(fields_["imu"], 0, wxEXPAND | wxALL, dip(8));
    imuPlot_ = new Plot(ip, PlotKind::Spark, wxSize(dip(150), dip(36)));
    imu->Add(imuPlot_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(8));
    grid->Add(imu, 1, wxEXPAND);
    auto *ball = card(p, L"Trackball · cumulative counter travel", "paw");
    auto *bp = ball->GetStaticBox();
    auto *br = new wxBoxSizer(wxHORIZONTAL);
    trail_ = new Plot(bp, PlotKind::Trail, wxSize(dip(125), dip(116)));
    br->Add(trail_, 0, wxRIGHT, dip(8));
    auto *bt = new wxBoxSizer(wxVERTICAL);
    fields_["paw"] = label(
        bp, L"Latest dx / dy —\nSession X / Y —\nMotion_n — • quality —\nStatus — • overflows —\nIDs —");
    fields_["paw"]->SetMinSize(wxSize(dip(295), dip(95)));
    bt->Add(fields_["paw"], 1, wxEXPAND);
    bt->Add(button(bp, "Clear Trail", [this] { trail_->clear(); }), 0);
    br->Add(bt, 1, wxEXPAND);
    ball->Add(br, 1, wxEXPAND | wxALL, dip(8));
    grid->Add(ball, 1, wxEXPAND);
    auto *strain = card(p, "Scrollwheel / strain", "strain");
    auto *sp = strain->GetStaticBox();
    auto *sr = new wxBoxSizer(wxHORIZONTAL);
    dial_ = new Plot(sp, PlotKind::Dial, wxSize(dip(65), dip(65)));
    sr->Add(dial_, 0, wxRIGHT, dip(8));
    fields_["scroll"] = label(sp, L"Scroll Missing\nRaw — / —°\nPush — / raw PC13 —");
    fields_["scroll"]->SetMinSize(wxSize(dip(290), dip(58)));
    sr->Add(fields_["scroll"], 1, wxEXPAND);
    strain->Add(sr, 0, wxEXPAND | wxALL, dip(8));
    fields_["strain"] = label(sp, L"Raw mean — • Ready — • Uncalibrated\nZero — • scale — µN/count");
    fields_["strain"]->SetMinSize(wxSize(-1, dip(38)));
    strain->Add(fields_["strain"], 0, wxEXPAND | wxLEFT | wxRIGHT, dip(8));
    strainPlot_ = new Plot(sp, PlotKind::Spark, wxSize(dip(150), dip(28)));
    strain->Add(strainPlot_, 1, wxEXPAND | wxLEFT | wxRIGHT, dip(8));
    strain->Add(button(sp, "Open Calibrations", [this] { notebook_->SetSelection(1); }), 0, wxALL, dip(8));
    grid->Add(strain, 1, wxEXPAND);
    auto *outputs = card(p, "Outputs / battery details", "outputs");
    auto *op = outputs->GetStaticBox();
    auto *controls = new wxBoxSizer(wxHORIZONTAL);
    duration_ = new wxSpinCtrl(op, wxID_ANY, "250", wxDefaultPosition, wxSize(dip(78), -1), wxSP_ARROW_KEYS,
                               50, 2000, 250);
    controls->Add(duration_, 0, wxRIGHT, dip(8));
    controls->Add(label(op, L"ms · request 10%"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, dip(8));
    left_ = button(op, "Run &Left",
                   [this] { send(Command::Left, static_cast<uint32_t>(duration_->GetValue())); });
    right_ = button(op, "Run &Right",
                    [this] { send(Command::Right, static_cast<uint32_t>(duration_->GetValue())); });
    controls->Add(left_, 0, wxRIGHT, dip(8));
    controls->Add(right_, 0);
    outputs->Add(controls, 0, wxEXPAND | wxALL, dip(8));
    fields_["outputs"] = label(op, L"PB14 Left —%  /  PB13 Right —%\nDRV8833 fault_n — • LED DMA —");
    fields_["outputs"]->SetMinSize(wxSize(-1, dip(38)));
    outputs->Add(fields_["outputs"], 0, wxEXPAND | wxLEFT | wxRIGHT, dip(8));
    outputs->Add(new Plot(op, PlotKind::Leds, wxSize(dip(150), dip(35))), 0, wxEXPAND | wxLEFT | wxRIGHT,
                 dip(8));
    outputs->Add(label(op, "LEDs animate in firmware; preview does not prove illumination."), 0,
                 wxEXPAND | wxLEFT | wxRIGHT, dip(8));
    fields_["battery"] = label(op, L"BQ EN1 — EN2 — nCE — PGOOD_n — CHG_n —\nBattery raw — • Unknown");
    fields_["battery"]->SetMinSize(wxSize(-1, dip(42)));
    outputs->Add(fields_["battery"], 0, wxEXPAND | wxALL, dip(8));
    grid->Add(outputs, 1, wxEXPAND);
    p->GetSizer()->Add(grid, 0, wxEXPAND | wxALL, dip(8));
    auto *tools = new wxBoxSizer(wxHORIZONTAL);
    record_ = button(p, L"Start &Recording…", [this] { record(); });
    tools->Add(record_, 0, wxRIGHT, dip(8));
    rawLog_ = new wxCheckBox(p, wxID_ANY, "Also save raw NDJSON");
    rawLog_->SetValue(true);
    tools->Add(rawLog_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, dip(16));
    tools->Add(label(p, "Report ms (0 = off)"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, dip(8));
    interval_ = new wxSpinCtrl(p, wxID_ANY, "50", wxDefaultPosition, wxSize(dip(76), -1), wxSP_ARROW_KEYS, 0,
                               1000, 50);
    tools->Add(interval_, 0, wxRIGHT, dip(8));
    tools->Add(button(p, "Set interval",
                      [this] {
                          auto n = interval_->GetValue();
                          if (n != 0 && n < 20) {
                              log("Report interval must be 0 or 20..1000 ms");
                              return;
                          }
                          send(Command::Report, n);
                      }),
               0);
    p->GetSizer()->Add(tools, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(8));
    if (simulate_) {
        auto *sim = new wxBoxSizer(wxHORIZONTAL);
        sim->Add(label(p, "SIMULATOR fault"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, dip(8));
        faults_ = new wxChoice(p, wxID_ANY);
        for (auto s : {"None", "Missing sensors", "Invalid ADC", "Stale link", "Malformed line",
                       "Wrong protocol", "Motor fault", "Device reboot", "Disconnect", "Slow / fragmented",
                       "Lost command reply", "Lost SAVE reply after commit", "Flash save failure",
                       "EDIT readback mismatch", "SAVED readback mismatch"})
            faults_->Append(s);
        faults_->SetSelection(0);
        faults_->Bind(wxEVT_CHOICE, [this](wxCommandEvent &) {
            runtime_.fault(static_cast<Fault>(faults_->GetSelection()));
        });
        sim->Add(faults_, 0, wxRIGHT, dip(16));
        sim->Add(label(p, "Bridge load offset (counts)"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, dip(8));
        simLoad_ = new wxSpinCtrl(p, wxID_ANY, "0", wxDefaultPosition, wxSize(dip(90), -1), wxSP_ARROW_KEYS,
                                  -2048, 2047, 0);
        simLoad_->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent &) { runtime_.load(simLoad_->GetValue()); });
        simLoad_->Bind(wxEVT_TEXT, [this](wxCommandEvent &) { runtime_.load(simLoad_->GetValue()); });
        sim->Add(simLoad_, 0);
        p->GetSizer()->Add(sim, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(8));
    }
    auto *collapse = new wxCollapsiblePane(p, wxID_ANY, "Diagnostic log (bounded to 1,000 messages)");
    auto *cp = collapse->GetPane();
    auto *cs = new wxBoxSizer(wxVERTICAL);
    diagnostic_ = new wxTextCtrl(cp, wxID_ANY, "", wxDefaultPosition, wxSize(-1, dip(130)),
                                 wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    cs->Add(diagnostic_, 1, wxEXPAND);
    cp->SetSizer(cs);
    collapse->Bind(wxEVT_COLLAPSIBLEPANE_CHANGED, [p](wxCollapsiblePaneEvent &) {
        p->Layout();
        p->FitInside();
    });
    p->GetSizer()->Add(collapse, 0, wxEXPAND | wxALL, dip(8));
    p->FitInside();
}
void MainFrame::makeCalibration(wxScrolledWindow *p) {
    auto *title = label(p, "TARE / CAL update RAM; capture and upload below to save calibration in flash");
    title->SetFont(GetFont().Bold());
    p->GetSizer()->Add(title, 0, wxALL, dip(16));
    calPreview_ = label(p, "Live preview: waiting for telemetry");
    calPreview_->SetMinSize(wxSize(-1, dip(44)));
    p->GetSizer()->Add(calPreview_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    auto *one = card(p, L"1  Unloaded — settle and tare", "");
    auto *a = one->GetStaticBox();
    one->Add(label(a, "Remove the trackball load. Wait for valid ADC readings and a full 32-sample "
                      "window.\nA new tare clears the previous force scale. No tare is sent automatically."),
             0, wxALL, dip(16));
    tare_ = button(a, "&Tare unloaded bridge", [this] {
        workflowTared_ = workflowComplete_ = false;
        loadAt_ = 0;
        send(Command::Tare);
    });
    one->Add(tare_, 0, wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    p->GetSizer()->Add(one, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    auto *two = card(p, L"2  Known load — apply and hold steady", "");
    auto *b = two->GetStaticBox();
    auto *row = new wxBoxSizer(wxHORIZONTAL);
    known_ = new wxSpinCtrlDouble(b, wxID_ANY, "1000", wxDefaultPosition, wxSize(dip(140), -1),
                                  wxSP_ARROW_KEYS, 0, 100000, 1000, 0.1);
    known_->SetDigits(3);
    row->Add(known_, 0, wxRIGHT, dip(8));
    units_ = new wxChoice(b, wxID_ANY);
    for (auto s : {"mN", "N", "grams"})
        units_->Append(s);
    units_->SetSelection(0);
    row->Add(units_, 0, wxRIGHT, dip(16));
    markLoad_ = button(b, L"Load applied — start settling", [this] {
        loadAt_ = monotonicMs();
        workflowComplete_ = false;
        log("Hold the known load steady for at least 320 ms of fresh reports");
    });
    row->Add(markLoad_, 0, wxRIGHT, dip(8));
    calibrate_ = button(b, "&Calibrate", [this] {
        auto f = forceMilliNewtons(known_->GetValue(), units_->GetSelection());
        if (f && canCalibrate(runtime_.view(), monotonicMs(), loadAt_))
            send(Command::Calibrate, *f);
    });
    row->Add(calibrate_, 0);
    two->Add(row, 0, wxEXPAND | wxALL, dip(16));
    conversion_ = label(b, L"Command value: 1000 mN. Grams use standard gravity 9.80665 m/s².");
    conversion_->SetMinSize(wxSize(-1, dip(22)));
    two->Add(conversion_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    two->Add(label(b, "Requires a fresh full window after ADC failure. Rail means and spans below 8 counts "
                      "are rejected.\nBoth positive and negative bridge slopes are supported. Check load and "
                      "wiring if calibration is rejected."),
             0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    p->GetSizer()->Add(two, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    auto *three = card(p, L"3  Verify — test several loads", "");
    auto *c = three->GetStaticBox();
    calStatus_ = label(c, L"Uncalibrated — start with an unloaded tare");
    calStatus_->SetMinSize(wxSize(-1, dip(28)));
    three->Add(calStatus_, 0, wxEXPAND | wxALL, dip(16));
    calPlot_ = new Plot(c, PlotKind::Spark, wxSize(dip(300), dip(70)));
    three->Add(calPlot_, 0, wxEXPAND | wxLEFT | wxRIGHT, dip(16));
    three->Add(label(c, "Five-second force history (N). Record your pass/fail observations and loads below."),
               0, wxEXPAND | wxALL, dip(8));
    notes_ = new wxTextCtrl(c, wxID_ANY, "", wxDefaultPosition, wxSize(-1, dip(60)), wxTE_MULTILINE);
    three->Add(notes_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    auto *records = new wxBoxSizer(wxHORIZONTAL);
    records->Add(button(c, L"Save calibration record…", [this] { saveRecord(); }), 0, wxRIGHT, dip(8));
    records->Add(button(c, L"Load reference record…", [this] { loadRecord(); }), 0);
    three->Add(records, 0, wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    reference_ = new wxTextCtrl(
        c, wxID_ANY, "Observation records are reference-only. Import hardware calibration through Profiles.",
        wxDefaultPosition, wxSize(-1, dip(54)), wxTE_MULTILINE | wxTE_READONLY);
    three->Add(reference_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    p->GetSizer()->Add(three, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    p->FitInside();
}
void MainFrame::makeUpload(wxScrolledWindow *p) {
    auto *intro =
        label(p, simulate_ ? L"SIMULATOR upload — mock phases only; a real programmer will never be launched."
                           : L"CPU1 firmware upload via ST-LINK / SWD — target STM32WB55");
    intro->SetFont(GetFont().Bold());
    p->GetSizer()->Add(intro, 0, wxEXPAND | wxALL, dip(16));
    p->GetSizer()->Add(label(p, "Install STM32CubeProgrammer separately. Connect SWDIO, SWCLK, GND, VTref "
                                "and NRST for connect-under-reset.\nPower the target correctly; VTref is a "
                                "voltage reference. The diagnostic COM connection cannot upload firmware."),
                       0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    auto *box = card(p, "Programmer and image", "");
    auto *b = box->GetStaticBox();
    auto *clirow = new wxBoxSizer(wxHORIZONTAL);
    cli_ = new wxTextCtrl(b, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
    clirow->Add(cli_, 1, wxRIGHT, dip(8));
    pickCli_ = button(b, L"Locate CLI…", [this] { chooseCli(); });
    clirow->Add(pickCli_, 0, wxRIGHT, dip(8));
    inspect_ = button(b, "Check CLI / list probes", [this] { flash_.inspect(path(cli_->GetValue())); });
    clirow->Add(inspect_, 0);
    box->Add(clirow, 0, wxEXPAND | wxALL, dip(16));
    if (simulate_) {
        cli_->SetValue(L"SIMULATOR — no executable");
        pickCli_->Disable();
    } else {
        for (auto base :
             {L"C:/Program "
              L"Files/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe",
              L"C:/Program Files "
              L"(x86)/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe"})
            if (std::filesystem::is_regular_file(base)) {
                cli_->SetValue(base);
                break;
            }
        try {
            std::ifstream f(dataDir_ / "preferences.json");
            if (f) {
                Json j;
                f >> j;
                if (j.contains("cli") && j["cli"].is_string())
                    cli_->SetValue(w(j["cli"].get<std::string>()));
            }
        } catch (...) {
        }
    }
    auto *probeRow = new wxBoxSizer(wxHORIZONTAL);
    probeRow->Add(label(b, "ST-LINK serial"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, dip(8));
    probes_ = new wxChoice(b, wxID_ANY);
    probes_->SetMinSize(wxSize(dip(320), -1));
    probeRow->Add(probes_, 1, wxRIGHT, dip(16));
    pickBin_ = button(b, L"Select generated BIN…", [this] { chooseBin(); });
    probeRow->Add(pickBin_, 0);
    if (simulate_) {
        demoBin_ = button(b, "Use simulator demo BIN", [this] { simulatorImage(); });
        probeRow->Add(demoBin_, 0, wxLEFT, dip(8));
    }
    box->Add(probeRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    binDetails_ = label(b, "No image selected. BIN only, 8 bytes to 480 KiB.\nInitial SP and Thumb reset "
                           "vector are checked; this cannot prove board compatibility.");
    binDetails_->SetMinSize(wxSize(-1, dip(95)));
    box->Add(binDetails_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    review_ = label(b, "Review: choose a file and explicitly select the intended probe.");
    review_->SetMinSize(wxSize(-1, dip(42)));
    box->Add(review_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    p->GetSizer()->Add(box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    auto *actions = new wxBoxSizer(wxHORIZONTAL);
    upload_ = button(p, simulate_ ? "Upload (mock)" : "&Upload reviewed image", [this] { upload(); });
    cancelUpload_ = button(p, "Cancel upload", [this] {
        if (uploadWaiting_) {
            uploadWaiting_ = false;
            log("Upload cancelled before programmer launch");
        }
        flash_.cancel();
    });
    reconnect_ = button(p, "Reconnect same controller", [this] {
        if (simulate_)
            runtime_.connect(true);
        else {
            reconnectUid_ = selectedPort_.uid;
            refreshPorts();
        }
    });
    actions->Add(upload_, 0, wxRIGHT, dip(8));
    actions->Add(cancelUpload_, 0, wxRIGHT, dip(16));
    actions->Add(reconnect_, 0);
    p->GetSizer()->Add(actions, 0, wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    flashStatus_ = label(p, "Waiting for selection");
    flashStatus_->SetMinSize(wxSize(-1, dip(44)));
    p->GetSizer()->Add(flashStatus_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    flashProgress_ = new wxGauge(p, wxID_ANY, 100);
    p->GetSizer()->Add(flashProgress_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    flashLog_ = new wxTextCtrl(p, wxID_ANY, "", wxDefaultPosition, wxSize(-1, dip(200)),
                               wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
    p->GetSizer()->Add(flashLog_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    p->GetSizer()->Add(
        label(p, "Cancel cannot roll back a partial write: reflash if incomplete. No mass erase, option-byte "
                 "changes or CPU2 programming.\nUpload success is verification of bytes, not a passed "
                 "controller hardware test. Timestamped logs are saved in app data."),
        0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dip(16));
    p->FitInside();
}
void MainFrame::refreshPorts() {
    if (simulate_ || enumeration_.valid())
        return;
    refresh_->Disable();
    enumeration_ = std::async(std::launch::async, [] { return enumeratePorts(); });
}
void MainFrame::connect() {
    if (!runtime_.idle()) {
        runtime_.disconnect();
        return;
    }
    if (simulate_) {
        runtime_.connect(true);
        return;
    }
    int selected = ports_->GetSelection();
    if (selected < 0 || static_cast<size_t>(selected) >= portList_.size()) {
        log("Select a COM port explicitly");
        return;
    }
    selectedPort_ = portList_[selected];
    runtime_.connect(false, selectedPort_);
}
void MainFrame::send(Command c, uint32_t value) {
    if (runtime_.command(c, value)) {
        if (c == Command::Calibrate) {
            pendingKnown_ = value;
            calibrationRecord_ = Json();
        }
        if (c == Command::Tare) {
            pendingKnown_.reset();
            calibrationRecord_ = Json();
        }
    } else
        log("Action unavailable: wait for a valid connection, fresh sensor data and the previous reply");
}
void MainFrame::log(const std::string &message) {
    logDirty_ = true;
    if (logLines_.size() >= 1000)
        logLines_.pop_front();
    logLines_.push_back(message);
    SetStatusText(w(message), 1);
}
void MainFrame::chooseCli() {
    wxFileDialog d(this, "Locate STM32CubeProgrammer CLI", {}, "STM32_Programmer_CLI.exe",
                   "Executable (*.exe)|*.exe", wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (d.ShowModal() == wxID_OK) {
        cli_->SetValue(d.GetPath());
        flash_.inspect(path(d.GetPath()));
    }
}
void MainFrame::chooseBin() {
    wxFileDialog d(this, "Select generated CPU1 BIN", {}, {}, "Firmware BIN (*.bin)|*.bin",
                   wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (d.ShowModal() == wxID_OK)
        flash_.select(path(d.GetPath()));
}
void MainFrame::simulatorImage() {
    if (!simulate_ || !flash_.idle())
        return;
    try {
        std::vector<uint8_t> bin(256, 0);
        uint32_t sp = 0x20030000, reset = 0x08000009;
        for (int i = 0; i < 4; ++i) {
            bin[i] = static_cast<uint8_t>(sp >> (i * 8));
            bin[i + 4] = static_cast<uint8_t>(reset >> (i * 8));
        }
        auto p = dataDir_ / "simulator-only.bin";
        std::ofstream out(p, std::ios::binary);
        out.write(reinterpret_cast<const char *>(bin.data()), static_cast<std::streamsize>(bin.size()));
        out.close();
        if (!out)
            throw std::runtime_error("Cannot create simulator demo image");
        flash_.select(p);
    } catch (const std::exception &e) {
        log(e.what());
    }
}
void MainFrame::upload() {
    auto f = flash_.view();
    int index = probes_->GetSelection();
    if (f.busy || !f.cliValid || !f.firmware || index < 0 || static_cast<size_t>(index) >= f.probes.size())
        return;
    pendingFirmware_ = f.firmware;
    pendingProbe_ = f.probes[index];
    runtime_.stopRecording();
    runtime_.disconnect();
    uploadWaiting_ = true;
    log("Stopping outputs and closing COM before upload");
}
void MainFrame::saveRecord() {
    auto v = runtime_.view();
    if (!fresh(v, monotonicMs()) || !v.telemetry || v.telemetry->raw["strain_calibrated"] != 1) {
        log("Save requires a fresh calibrated device report");
        return;
    }
    wxFileDialog d(this, "Save calibration record", {}, "calibration.json", "JSON (*.json)|*.json",
                   wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (d.ShowModal() != wxID_OK)
        return;
    auto &r = v.telemetry->raw;
    auto force = pendingKnown_;
    Json j{{"format", "EWControllerOne calibration record v1"},
           {"reference_only", true},
           {"uid", v.uid},
           {"firmware", v.firmware},
           {"protocol", 1},
           {"timestamp", utcNow()},
           {"known_mn", force ? Json(*force) : Json(nullptr)},
           {"zero", r["strain_zero"]},
           {"raw", r["strain_raw"]},
           {"span", r["strain_raw"].get<int>() - r["strain_zero"].get<int>()},
           {"scale_un", r["strain_scale_un"]},
           {"notes", u(notes_->GetValue())}};
    if (calibrationRecord_.is_object()) {
        for (auto &[key, value] : calibrationRecord_.items())
            j[key] = value;
    }
    std::ofstream out(path(d.GetPath()));
    out << j.dump(2) << '\n';
    out.flush();
    log(out ? "Calibration observation record saved; this does not save coefficients to the controller"
            : "Could not save calibration record");
}
void MainFrame::loadRecord() {
    wxFileDialog d(this, "Load reference only (no device commands)", {}, {}, "JSON (*.json)|*.json",
                   wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (d.ShowModal() != wxID_OK)
        return;
    try {
        if (std::filesystem::file_size(path(d.GetPath())) > 1024 * 1024)
            throw std::runtime_error("Record too large");
        std::ifstream in(path(d.GetPath()));
        Json j;
        in >> j;
        if (!j.is_object() || j.value("format", "") != "EWControllerOne calibration record v1")
            throw std::runtime_error("Unrecognized record format");
        reference_->SetValue(L"REFERENCE ONLY — no coefficients restored\n" + w(j.dump(2)));
        log("Loaded local reference only; no command sent");
    } catch (const std::exception &e) {
        log(e.what());
    }
}
void MainFrame::record() {
    if (runtime_.isRecording()) {
        runtime_.stopRecording();
        log("Recording stopped");
        return;
    }
    wxFileDialog d(this, "Record every received report", {}, "telemetry.csv", "CSV (*.csv)|*.csv",
                   wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (d.ShowModal() != wxID_OK)
        return;
    auto csv = path(d.GetPath());
    auto raw = csv;
    raw.replace_extension(".ndjson");
    if (rawLog_->GetValue() && std::filesystem::exists(raw)) {
        wxMessageDialog overwrite(this, "The matching NDJSON file already exists. Replace it?",
                                  "Replace raw log", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION);
        if (overwrite.ShowModal() != wxID_YES)
            return;
    }
    try {
        runtime_.recording(csv, rawLog_->GetValue());
        log("Recording every report; invalid rows retain numeric values and flags");
    } catch (const std::exception &e) {
        log(e.what());
    }
}
void MainFrame::render(const SessionView &v) {
    auto now = monotonicMs();
    bool current = fresh(v, now);
    bool busy = flash_.view().busy || uploadWaiting_;
    bool connected = !runtime_.idle();
    set(state_, (simulate_ ? L"SIMULATOR  •  " : L"●  ") +
                    (v.settingsBusy ? wxString("Configuration transfer") : w(stateName(v.state))) +
                    "   Firmware " + (v.firmware.empty() ? wxString("--") : w(v.firmware)) + " / protocol " +
                    (v.authorized ? "1" : "unverified") + "   UID " + w(v.uid));
    connect_->SetLabel(connected ? "&Disconnect" : "&Connect");
    enabled(connect_, !busy && !closing_, "Firmware operation is active");
    ports_->Enable(!simulate_ && !connected && !busy);
    enabled(stop_, v.authorized && v.state != State::Closing && !busy,
            "STOP requires an identified open controller");
    set(globalFault_, busy             ? L"Outputs locked during firmware operation"
                      : v.settingsBusy ? L"Telemetry paused for transfer"
                      : !current       ? L"Outputs locked — telemetry missing, stale or incompatible"
                      : v.telemetry->raw["fault_n"] == 0 ? L"FAULT — DRV8833 fault_n = 0; haptics disabled"
                                                         : L"DRV8833 fault_n = 1 • Stop All: Ctrl+Shift+S");
    enabled(left_, canHaptic(v, now) && !busy,
            "Requires fresh validated link, no motor fault and no pending request");
    enabled(right_, canHaptic(v, now) && !busy, left_->GetToolTipText());
    enabled(tare_, canTare(v, now) && !busy,
            "Wait for fresh ADC data and a complete settled 32-sample window");
    if (v.generation != generation_) {
        generation_ = v.generation;
        pendingKnown_.reset();
        calibrationRecord_ = Json();
        lastReport_ = 0;
        loadAt_ = 0;
        workflowTared_ = workflowComplete_ = false;
        tareSeen_ = calSeen_ = 0;
        trail_->clear();
        imuPlot_->clear();
        strainPlot_->clear();
        calPlot_->clear();
    }
    if (v.tareSuccess != tareSeen_) {
        tareSeen_ = v.tareSuccess;
        workflowTared_ = true;
        workflowComplete_ = false;
        loadAt_ = 0;
    }
    if (v.calSuccess != calSeen_) {
        calSeen_ = v.calSuccess;
        workflowComplete_ = false;
    }
    auto known = forceMilliNewtons(known_->GetValue(), units_->GetSelection());
    set(conversion_,
        known ? wxString::Format(L"Command value: %u mN. Grams assume standard gravity 9.80665 m/s².", *known)
              : wxString("Outside range: converted command must be 1..100000 mN."));
    bool tared = v.telemetry && v.telemetry->raw["strain_tared"] == 1;
    enabled(markLoad_, workflowTared_ && tared && current && !busy,
            "A successful unloaded TARE reply is required first");
    bool calibratable = known && workflowTared_ && canCalibrate(v, now, loadAt_) && !busy;
    enabled(calibrate_, calibratable,
            L"Apply known load, click Load applied, then hold steady for ≥320 ms of fresh reports");
    record_->SetLabel(runtime_.isRecording() ? L"Stop &Recording" : L"Start &Recording…");
    rawLog_->Enable(!runtime_.isRecording());
    uint64_t age = v.telemetry ? now - v.telemetry->arrival : 0;
    uint32_t dropped = v.telemetry ? v.telemetry->raw["dropped"].get<uint32_t>() : 0;
    SetStatusText(wxString::Format("%.1f Hz | age %llu ms | dropped %u | gaps %llu | errors %llu", v.rate,
                                   age, dropped, v.gaps, v.errors),
                  0);
    if (!v.telemetry) {
        set(battery_, L"Battery —  Unknown");
        for (auto &[name, b] : badges_)
            set(b, L"○  Missing — waiting for new telemetry");
        for (auto *plot : {joystick_, imuPlot_, trail_, dial_, strainPlot_, calPlot_})
            plot->valid(false);
        set(calStatus_, "Waiting for fresh telemetry; no automatic calibration");
        return;
    }
    const auto &r = v.telemetry->raw;
    auto badge = [&](const std::string &name, bool valid, const wxString &detail = wxString()) {
        auto *b = badges_.at(name);
        set(b, (!current ? L"◷  Stale" : valid ? L"●  Valid" : L"○  Missing / invalid") + detail);
        b->SetForegroundColour(highContrast_ ? wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT)
                               : !current    ? wxColour("#775900")
                               : valid       ? wxColour("#156540")
                                             : wxColour("#B4232C"));
    };
    bool adc = r["adc_valid"] == 1, imu = r["imu_valid"] == 1, paw = r["paw_valid"] == 1,
         scroll = r["scroll_valid"] == 1, cal = r["strain_calibrated"] == 1 && r["strain_ready"] == 1;
    badge("buttons", true);
    badge("analog", adc);
    badge("imu", imu, L" • errors " + r["imu_errors"].dump());
    badge("paw", paw, L" • errors " + r["paw_errors"].dump());
    badge("strain", adc, L" • strain ADC; scroll errors " + r["scroll_errors"].dump());
    badge("outputs", r["fault_n"] == 1);
    set(battery_,
        current && adc
            ? wxString::Format("%.2f V  ", r["battery_mv"].get<int>() / 1000.0) +
                  (r.contains("battery_percent") ? wxString::Format("%d%%  ", r["battery_percent"].get<int>())
                                                 : wxString()) +
                  w(batteryState(r))
            : wxString(current ? "Battery invalid / retained" : "Battery stale / Unknown"));
    for (size_t i = 0; i < 16; ++i) {
        bool pressed = (r["buttons"].get<uint16_t>() & (1u << i)) != 0;
        set(buttons_[i], wxString::Format("%02u  ", static_cast<unsigned>(i)) +
                             (pressed ? L"● Pressed" : L"○ Released") + "\n" + labels_[i]);
        buttons_[i]->SetBackgroundColour(pressed && current
                                             ? wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT)
                                             : wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW));
        buttons_[i]->SetForegroundColour(pressed && current
                                             ? wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHTTEXT)
                                             : wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT));
        buttons_[i]->Refresh();
    }
    set(fields_["buttons"],
        wxString::Format(L"Mask 0x%04X • ", r["buttons"].get<int>()) +
            (r["matrix_ghost"] == 1 ? "AMBIGUOUS rectangle (raw activity shown)" : "No matrix ambiguity"));
    const char *names[] = {"Joystick X", "Joystick Y", "Left Analog", "Right Analog"};
    for (int i = 0; i < 4; ++i) {
        int raw = r["analog"][i];
        analog_[i]->SetValue(raw);
        analog_[i]->Enable(current && adc);
        set(analogText_[i], w(names[i]) + wxString::Format("   %4d   / %5.1f%%", raw, raw * 100.0 / 4095) +
                                (!current || !adc ? " (retained)" : ""));
    }
    set(fields_["adc"],
        wxString::Format(L"ADC valid %d • VDDA %d mV", r["adc_valid"].get<int>(), r["vdda_mv"].get<int>()));
    set(fields_["imu"],
        wxString::Format(L"Accel XYZ  %+.3f  %+.3f  %+.3f g\nGyro XYZ   %+.2f  %+.2f  %+.2f °/s\nTemperature "
                         L"%.2f °C  • graph: accel X (5 s)\nID 0x%02X / address 0x%02X   INT1 %d   INT2 %d",
                         acceleration(r["accel"][0]), acceleration(r["accel"][1]),
                         acceleration(r["accel"][2]), angularRate(r["gyro"][0]), angularRate(r["gyro"][1]),
                         angularRate(r["gyro"][2]), temperature(r["temp_raw"]), r["imu_id"].get<int>(),
                         r["imu_address"].get<int>(), r["imu_int"][0].get<int>(),
                         r["imu_int"][1].get<int>()));
    set(fields_["paw"],
        wxString::Format(L"Latest dx / dy  %+d / %+d\nSession X / Y  %lld / %lld\nMotion_n %d • quality "
                         L"%d\nStatus 0x%02X • overflows %u\nIDs 0x%02X / 0x%02X",
                         r["paw_delta"][0].get<int>(), r["paw_delta"][1].get<int>(), v.telemetry->travelX,
                         v.telemetry->travelY, r["paw_motion_n"].get<int>(), r["paw_quality"].get<int>(),
                         r["paw_status"].get<int>(), r["paw_overflows"].get<uint32_t>(),
                         r["paw_id"][0].get<int>(), r["paw_id"][1].get<int>()));
    set(fields_["scroll"],
        (!current ? "Scroll Stale"
         : scroll ? "Scroll Valid"
                  : "Scroll Missing / retained") +
            wxString::Format(
                L" • errors %u\nRaw %d / %.2f°\nPush %s / raw PC13 %d", r["scroll_errors"].get<uint32_t>(),
                r["scroll_angle"].get<int>(), scrollDegrees(r["scroll_angle"]),
                r["scroll_pressed"] == 1 ? "Pressed" : "Released", r["scroll_push_n"].get<int>()));
    wxString force = !current ? wxString("Stale")
                     : !adc   ? wxString("Invalid ADC")
                     : cal    ? wxString::Format("%+.4f N", r["strain_mn"].get<int32_t>() / 1000.0)
                              : wxString("Uncalibrated");
    auto strain =
        wxString::Format(L"Raw %d • Ready %d • ", r["strain_raw"].get<int>(), r["strain_ready"].get<int>()) +
        force +
        wxString::Format(L"\nZero %d • signed scale %d µN/count", r["strain_zero"].get<int32_t>(),
                         r["strain_scale_un"].get<int32_t>());
    set(fields_["strain"], strain);
    set(calPreview_, "Live preview: " + strain);
    if (v.calSuccess && v.telemetry->arrival > v.calAt && cal && current) {
        workflowComplete_ = true;
        if (calibrationRecord_.is_null())
            calibrationRecord_ = {{"known_mn", pendingKnown_ ? Json(*pendingKnown_) : Json(nullptr)},
                                  {"raw", r["strain_raw"]},
                                  {"span", r["strain_raw"].get<int>() - r["strain_zero"].get<int>()},
                                  {"timestamp", utcNow()}};
    }
    // A successful reply may precede the first report carrying its new flags.
    // Do not erase the workflow using telemetry captured before that reply.
    if (!tared && v.telemetry->arrival > v.tareAt) {
        workflowTared_ = false;
        workflowComplete_ = false;
        loadAt_ = 0;
    }
    set(calStatus_,
        workflowComplete_ ? L"Calibration verified by reply + subsequent telemetry. Test several loads and "
                            L"record pass/fail notes."
        : !current        ? L"Waiting for fresh telemetry — calibration disabled"
        : !adc            ? L"Invalid ADC — wait for a new full window"
        : !workflowTared_ ? L"Uncalibrated workflow — remove load and Tare"
        : loadAt_ == 0    ? L"Tare succeeded. Apply the known load, then click Load applied."
        : !canCalibrate(v, now, loadAt_)
            ? L"Hold load steady — waiting for a full fresh window"
            : L"Ready to Calibrate. A successful reply and subsequent calibrated flag are required.");
    set(fields_["outputs"],
        wxString::Format(L"Physical duty   Left %d%% / Right %d%%\nDRV8833 fault_n %d • LED DMA %s",
                         r["haptic"][0].get<int>(), r["haptic"][1].get<int>(), r["fault_n"].get<int>(),
                         r["led_ok"] == 1 ? "OK" : "failed"));
    set(fields_["battery"],
        wxString::Format(L"BQ EN1 %d EN2 %d nCE %d PGOOD_n %d CHG_n %d\nBattery raw %d • ",
                         r["bq"][0].get<int>(), r["bq"][1].get<int>(), r["bq"][2].get<int>(),
                         r["bq"][3].get<int>(), r["bq"][4].get<int>(), r["battery_raw"].get<int>()) +
            (current ? w(batteryState(r)) : wxString("Stale")));
    joystick_->valid(current && adc);
    imuPlot_->valid(current && imu);
    trail_->valid(current && paw);
    dial_->valid(current && scroll);
    strainPlot_->valid(current && adc);
    calPlot_->valid(current && adc && cal);
    if (v.telemetry->number != lastReport_) {
        lastReport_ = v.telemetry->number;
        double nan = std::numeric_limits<double>::quiet_NaN();
        if (adc)
            joystick_->point((r["analog"][0].get<double>() - 2048) / 2048,
                             (r["analog"][1].get<double>() - 2048) / 2048);
        if (paw)
            trail_->point(static_cast<double>(v.telemetry->travelX),
                          static_cast<double>(v.telemetry->travelY));
        if (scroll)
            dial_->point(scrollDegrees(r["scroll_angle"]), 0);
        imuPlot_->sample(v.telemetry->arrival, imu ? acceleration(r["accel"][0]) : nan);
        strainPlot_->sample(v.telemetry->arrival, adc ? r["strain_raw"].get<double>() : nan);
        calPlot_->sample(v.telemetry->arrival, adc && cal ? r["strain_mn"].get<double>() / 1000 : nan);
    }
}
void MainFrame::renderFlash() {
    auto f = flash_.view();
    bool busy = f.busy || uploadWaiting_;
    enabled(pickCli_, !simulate_ && !busy, "CLI selection is locked during a job");
    enabled(pickBin_, !busy, "Wait for current job");
    if (demoBin_)
        enabled(demoBin_, !busy, "Wait for current job");
    enabled(inspect_, !busy, "Wait for current job");
    probes_->Enable(!busy);
    enabled(cancelUpload_, busy, "No active job");
    enabled(reconnect_, f.success && !busy && runtime_.idle(), "Available after verified upload");
    if (shownProbes_ != f.probes) {
        shownProbes_ = f.probes;
        probes_->Clear();
        for (auto &probe : f.probes)
            probes_->Append(w(probe));
        probes_->SetSelection(wxNOT_FOUND);
    }
    bool selected = probes_->GetSelection() != wxNOT_FOUND;
    enabled(upload_,
            !busy && !runtime_.view().settingsBusy && f.cliValid && f.firmware.has_value() && selected,
            "Check CLI, select an enumerated ST-LINK serial and a valid BIN first");
    if (f.firmware) {
        auto &bin = *f.firmware;
        set(binDetails_,
            w(utf8(bin.path.wstring())) +
                wxString::Format(L"\n%llu bytes • STM32WB55 CPU1 • load 0x08000000\n", bin.size) +
                "SHA-256 " + w(bin.sha256) +
                wxString::Format(L"\nInitial SP 0x%08X / reset vector 0x%08X — plausibility only", bin.sp,
                                 bin.reset));
    } else
        set(binDetails_, "No validated image. Select the generated BIN (8 bytes..480 KiB).");
    set(review_,
        selected && f.firmware
            ? "Review probe " + probes_->GetStringSelection() + L" • address 0x08000000 • " +
                  (simulate_ ? "MOCK upload" : "ST-LINK / SWD") + "\n" + w(f.cliVersion)
            : wxString("Explicitly select the probe and review the file path, SHA-256 and address above."));
    set(flashStatus_, uploadWaiting_ ? wxString(L"Stopping outputs / closing COM…") : w(f.phase));
    if (busy)
        flashProgress_->Pulse();
    else
        flashProgress_->SetValue(f.success ? 100 : 0);
    std::string text;
    for (auto &line : f.log)
        text += line + '\n';
    if (text != lastFlashLog_) {
        lastFlashLog_ = text;
        flashLog_->ChangeValue(w(text));
        flashLog_->ShowPosition(flashLog_->GetLastPosition());
    }
}
void MainFrame::update(wxTimerEvent &) {
    if (enumeration_.valid() && enumeration_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            portList_ = enumeration_.get();
            auto old = ports_->GetStringSelection();
            ports_->Clear();
            for (auto &p : portList_)
                ports_->Append((p.likely ? L"★ " : L"") + wxString(p.friendly) + " | " + wxString(p.name) +
                               " | " + w(p.vidpid) + " | UID " + w(p.uid));
            int index = ports_->FindString(old);
            ports_->SetSelection(index);
            if (!reconnectUid_.empty()) {
                auto uid = reconnectUid_;
                reconnectUid_.clear();
                auto found = std::find_if(portList_.begin(), portList_.end(),
                                          [&](const Port &p) { return p.uid == uid; });
                if (found != portList_.end()) {
                    selectedPort_ = *found;
                    ports_->SetSelection(static_cast<int>(found - portList_.begin()));
                    runtime_.connect(false, *found);
                } else
                    log("Same controller UID is not present; refresh after it enumerates");
            }
        } catch (const std::exception &e) {
            log(e.what());
        }
        refresh_->Enable(true);
    }
    if (uploadWaiting_ && runtime_.idle()) {
        uploadWaiting_ = false;
        flash_.upload(path(cli_->GetValue()), *pendingFirmware_, pendingProbe_, dataDir_ / "uploads");
    }
    if (!closing_)
        profiles_->update(flash_.view().busy || uploadWaiting_);
    auto v = runtime_.view();
    render(v);
    renderFlash();
    auto logs = runtime_.drainLog();
    for (auto &line : logs)
        log(line);
    if (logDirty_) {
        logDirty_ = false;
        std::string text;
        for (auto &line : logLines_)
            text += line + '\n';
        diagnostic_->ChangeValue(w(text));
        diagnostic_->ShowPosition(diagnostic_->GetLastPosition());
    }
    if (closing_) {
        if (runtime_.idle() && flash_.idle() && (!enumeration_.valid())) {
            timer_.Stop();
            Destroy();
        }
        return;
    }
    if (smoke_)
        smoke(monotonicMs(), v);
    if (!hardwareSmokePort_.empty())
        hardwareSmoke(monotonicMs(), v);
}
void MainFrame::hardwareSmoke(Millis now, const SessionView &v) {
    if (now - smokeStart_ > 20000) {
        std::ofstream(smokeDir_ / "result.txt")
            << "FAIL hardware UI timeout: " << v.action << " / " << runtime_.settingsView().message;
        appExitCode = 1;
        hardwareSmokePort_.clear();
        Close();
        return;
    }
    if (smokeStep_ == 0 && !enumeration_.valid()) {
        auto found = std::find_if(portList_.begin(), portList_.end(),
                                  [this](const Port &p) { return p.name == hardwareSmokePort_; });
        if (found != portList_.end()) {
            ports_->SetSelection(static_cast<int>(found - portList_.begin()));
            connect();
            smokeStep_ = 1;
        }
    } else if (smokeStep_ == 1 && runtime_.settingsView().loaded && !runtime_.settingsView().busy &&
               fresh(v, now)) {
        notebook_->SetSelection(2);
        smokeStep_ = 2;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 2 && now - smokeStepAt_ > 300) {
        snapshot("profiles-controller");
        notebook_->SetSelection(3);
        smokeStep_ = 20;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 20 && now - smokeStepAt_ > 300) {
        snapshot("ir-controller");
        notebook_->SetSelection(4);
        smokeStep_ = 21;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 21 && now - smokeStepAt_ > 300) {
        snapshot("modules-controller");
        notebook_->SetSelection(5);
        smokeStep_ = 3;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 3 && now - smokeStepAt_ > 300) {
        snapshot("test-controller");
        auto s = runtime_.settingsView();
        bool ok = profiles_->resourcesReady() && s.error.empty() && s.loaded && v.settingsSchema == 2 &&
                  fresh(v, now) && v.telemetry->raw.contains("ir_ready") &&
                  v.telemetry->raw.contains("oled_active") && v.errors == 0 && notebook_->GetPageCount() == 6;
        std::ofstream(smokeDir_ / "result.txt")
            << (ok ? "PASS" : "FAIL") << " hardware GUI read-only smoke; " << v.firmware << " UID " << v.uid
            << " CRC " << settingsCrc(s.saved) << " reports " << v.reports << " errors " << v.errors << '\n';
        std::ofstream(smokeDir_ / "telemetry.json") << v.telemetry->raw.dump(2);
        appExitCode = ok ? 0 : 1;
        hardwareSmokePort_.clear();
        Close();
    }
}
void MainFrame::close(wxCloseEvent &e) {
    if (closing_) {
        if (e.CanVeto())
            e.Veto();
        return;
    }
    closing_ = true;
    uploadWaiting_ = false;
    runtime_.disconnect();
    runtime_.stopRecording();
    flash_.cancel();
    try {
        Json labels = Json::array();
        for (auto &name : labels_)
            labels.push_back(u(name));
        std::ofstream out(dataDir_ / "preferences.json");
        out << Json{{"labels", labels},
                    {"physical_mapping", 1},
                    {"cli", simulate_ ? "" : u(cli_->GetValue())}}
                   .dump(2);
    } catch (...) {
    }
    if (e.CanVeto()) {
        e.Veto();
        log("Closing: STOP, bounded COM shutdown and programmer cancellation");
    } else {
        timer_.Stop();
        Destroy();
    }
}
void MainFrame::snapshot(const std::string &name) {
    wxClientDC src(this);
    auto size = GetClientSize();
    wxBitmap bitmap(size.x, size.y);
    wxMemoryDC dst(bitmap);
    if (hardwareSmokePort_.empty() ||
        !::PrintWindow(static_cast<HWND>(GetHandle()), static_cast<HDC>(dst.GetHDC()), PW_CLIENTONLY))
        dst.Blit(0, 0, size.x, size.y, &src, 0, 0);
    dst.SelectObject(wxNullBitmap);
    bitmap.SaveFile(wxString((smokeDir_ / (name + ".png")).wstring()), wxBITMAP_TYPE_PNG);
}
void MainFrame::smoke(Millis now, const SessionView &v) {
    auto require = [&](bool ok, const char *message) {
        if (!ok) {
            smokeFailed_ = true;
            std::ofstream out(smokeDir_ / "result.txt", std::ios::app);
            out << "FAIL " << message << '\n';
        }
    };
    if (now - smokeStart_ > 24000) {
        require(false, "UI smoke timed out");
        std::ofstream out(smokeDir_ / "result.txt", std::ios::app);
        out << "step=" << smokeStep_ << " action=" << v.action << " tare=" << v.tareSuccess
            << " cal=" << v.calSuccess << '\n';
        for (auto &line : logLines_)
            out << line << '\n';
        appExitCode = 1;
        Close();
        return;
    }
    if (smokeStep_ == 0 && canTare(v, now)) {
        require(runtime_.settingsView().loaded, "settings automatically read on capable connection");
        require(notebook_->GetPageCount() == 6, "exactly six notebook tabs");
        require(GetIcon().IsOk(), "embedded application icon");
        require(profiles_->smokeCheck(), "profile controls and embedded artwork");
        require(notebook_->GetSelection() == 5, "Test default");
        require(!v.telemetry->raw["haptic"][0].get<int>() && !v.telemetry->raw["haptic"][1].get<int>(),
                "no automatic haptics");
        runtime_.recording(smokeDir_ / "telemetry.csv", true);
        snapshot("test-dashboard");
        notebook_->SetSelection(1);
        send(Command::Tare);
        smokeStep_ = 1;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 1 && v.tareSuccess && v.telemetry->arrival > v.tareAt) {
        require(markLoad_->IsEnabled(), "Load applied is enabled after successful Tare and telemetry");
        runtime_.load(-128);
        loadAt_ = now;
        smokeStep_ = 2;
    } else if (smokeStep_ == 2 && canCalibrate(v, now, loadAt_)) {
        require(calibrate_->IsEnabled(), "Calibrate control is enabled after settling");
        send(Command::Calibrate, 1000);
        smokeStep_ = 3;
    } else if (smokeStep_ == 3 && workflowComplete_) {
        require(v.telemetry->raw["strain_scale_un"].get<int>() < 0, "negative scale");
        snapshot("calibrations");
        send(Command::Left, 250);
        smokeStep_ = 4;
        smokeStepAt_ = monotonicMs();
    } else if (smokeStep_ == 4 && now - smokeStepAt_ > 400) {
        require(v.telemetry->raw["haptic"][0] == 0, "haptic deadline");
        runtime_.fault(Fault::Stale);
        smokeStep_ = 5;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 5 && v.state == State::Stale) {
        require(!left_->IsEnabled() && !tare_->IsEnabled(), "stale disables controls");
        runtime_.fault(Fault::None);
        smokeStep_ = 6;
    } else if (smokeStep_ == 6 && fresh(v, now)) {
        std::vector<uint8_t> bin(256, 0);
        uint32_t sp = 0x20030000, reset = 0x08000009;
        for (int i = 0; i < 4; ++i) {
            bin[i] = static_cast<uint8_t>(sp >> (i * 8));
            bin[i + 4] = static_cast<uint8_t>(reset >> (i * 8));
        }
        std::ofstream f(smokeDir_ / "simulator-only.bin", std::ios::binary);
        f.write(reinterpret_cast<char *>(bin.data()), static_cast<std::streamsize>(bin.size()));
        f.close();
        flash_.select(smokeDir_ / "simulator-only.bin");
        notebook_->SetSelection(0);
        smokeStep_ = 7;
    } else if (smokeStep_ == 7 && flash_.idle() && flash_.view().firmware) {
        probes_->SetSelection(0);
        upload();
        smokeStep_ = 8;
    } else if (smokeStep_ == 8 && flash_.view().success) {
        snapshot("upload-mock");
        runtime_.connect(true);
        notebook_->SetSelection(5);
        SetClientSize(FromDIP(wxSize(1040, 720)));
        smokeStep_ = 9;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 9 && fresh(v, now) && runtime_.settingsView().loaded &&
               !runtime_.settingsView().busy && now - smokeStepAt_ > 300) {
        require(stop_->IsShownOnScreen(), "Stop All stays visible after resize");
        auto bottom = stop_->GetScreenRect();
        require(GetScreenRect().Contains(bottom), "Stop All inside frame");
        connect_->SetFocus();
        connect_->Navigate(wxNavigationKeyEvent::IsForward);
        require(wxWindow::FindFocus() != nullptr, "keyboard traversal retains focus");
        snapshot("minimum-size");
        notebook_->SetSelection(3);
        smokeStep_ = 12;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 12 && now - smokeStepAt_ > 300) {
        require(simulate_ && profiles_->smokeUpload(), "shared upload starts from IR Bursts");
        smokeStep_ = 13;
    } else if (smokeStep_ == 13 && !runtime_.settingsView().busy && fresh(v, now)) {
        auto s = runtime_.settingsView();
        require(s.error.empty() && s.loaded && s.saved[1] == 2050 && s.saved[37] == 1250 &&
                    s.saved[832] == 4 && s.saved[834] == 32 && s.saved[836] == 180 && s.saved[848] == 2 &&
                    s.saved[849] == 0x80000001u && s.saved[920] == 3 && s.saved[924] == 5 &&
                    s.saved[928] == 9000 && s.live[832] == 0 && s.status.value("restart_required", false),
                "all four editors saved together and LIVE unchanged");
        smokeStep_ = 14;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 14 && now - smokeStepAt_ > 350) {
        snapshot("ir-bursts");
        notebook_->SetSelection(4);
        smokeStep_ = 15;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 15 && now - smokeStepAt_ > 350) {
        snapshot("modules");
        runtime_.fault(Fault::Fragmented);
        smokeStep_ = 10;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 10 && now - smokeStepAt_ > 300) {
        notebook_->SetSelection(2);
        smokeStep_ = 11;
        smokeStepAt_ = now;
    } else if (smokeStep_ == 11 && now - smokeStepAt_ > 300) {
        snapshot("profiles");
        std::ofstream out(smokeDir_ / "result.txt", std::ios::app);
        out << (smokeFailed_ ? "FAILED" : "PASS") << " layout scale " << layoutScale_
            << "; native monitor DPI " << GetDPI().x << ". Layout scaling is a synthetic stress test.\n";
        appExitCode = smokeFailed_ ? 1 : 0;
        Close();
    }
}
} // namespace ew
