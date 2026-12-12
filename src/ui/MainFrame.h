#pragma once
#include <wx/wx.h>
#include <wx/notebook.h>
#include <wx/scrolwin.h>
#include <wx/spinctrl.h>
#include <wx/collpane.h>
#include "device/Runtime.h"
#include "flash/Flash.h"
#include "Plots.h"
#include "ProfilesPanel.h"
#include <future>
#include <map>
namespace ew {
class MainFrame : public wxFrame {
  public:
    MainFrame(bool simulate, bool smoke, int scale, std::wstring hardwareSmoke = {});
    int smokeResult() const {
        return smokeFailed_ ? 1 : 0;
    }

  private:
    int dip(int n) const;
    wxStaticText *label(wxWindow *p, const wxString &text);
    wxButton *button(wxWindow *p, const wxString &text, const std::function<void()> &action);
    wxScrolledWindow *page(const wxString &title);
    wxStaticBoxSizer *card(wxWindow *p, const wxString &title, const std::string &badge);
    void makeTest(wxScrolledWindow *p);
    void makeCalibration(wxScrolledWindow *p);
    void makeUpload(wxScrolledWindow *p);
    void refreshPorts();
    void connect();
    void update(wxTimerEvent &);
    void close(wxCloseEvent &);
    void render(const SessionView &view);
    void renderFlash();
    void log(const std::string &message);
    void send(Command kind, uint32_t value = 0);
    void chooseCli();
    void chooseBin();
    void simulatorImage();
    void upload();
    void saveRecord();
    void loadRecord();
    void record();
    void smoke(Millis now, const SessionView &view);
    void hardwareSmoke(Millis now, const SessionView &view);
    void snapshot(const std::string &name);
    bool simulate_, smoke_, closing_ = false, smokeFailed_ = false;
    int layoutScale_;
    std::wstring hardwareSmokePort_;
    Runtime runtime_;
    FlashService flash_;
    wxTimer timer_;
    wxNotebook *notebook_{};
    ProfilesPanel *profiles_{};
    wxChoice *ports_{}, *faults_{}, *units_{}, *probes_{};
    wxButton *connect_{}, *refresh_{}, *stop_{}, *left_{}, *right_{}, *tare_{}, *markLoad_{}, *calibrate_{},
        *record_{}, *upload_{}, *inspect_{}, *pickCli_{}, *pickBin_{}, *cancelUpload_{}, *reconnect_{},
        *demoBin_{};
    wxStaticText *state_{}, *battery_{}, *globalFault_{}, *calStatus_{}, *conversion_{}, *calPreview_{},
        *binDetails_{}, *flashStatus_{}, *review_{};
    wxTextCtrl *diagnostic_{}, *notes_{}, *cli_{}, *flashLog_{}, *reference_{};
    wxSpinCtrl *duration_{}, *interval_{}, *simLoad_{};
    wxSpinCtrlDouble *known_{};
    wxCheckBox *rawLog_{};
    wxGauge *flashProgress_{};
    std::map<std::string, wxStaticText *> fields_, badges_;
    std::array<wxStaticText *, 16> buttons_{};
    std::array<wxGauge *, 4> analog_{};
    std::array<wxStaticText *, 4> analogText_{};
    Plot *joystick_{}, *trail_{}, *imuPlot_{}, *strainPlot_{}, *dial_{}, *calPlot_{};
    std::vector<Port> portList_;
    std::future<std::vector<Port>> enumeration_;
    Port selectedPort_;
    std::string reconnectUid_;
    std::deque<std::string> logLines_;
    std::array<wxString, 16> labels_;
    std::filesystem::path dataDir_, smokeDir_;
    uint64_t lastReport_ = 0, generation_ = 0, tareSeen_ = 0, calSeen_ = 0;
    Millis loadAt_ = 0, smokeStart_ = 0, smokeStepAt_ = 0;
    int smokeStep_ = 0;
    bool workflowTared_ = false, workflowComplete_ = false, uploadWaiting_ = false;
    std::optional<Firmware> pendingFirmware_;
    std::string pendingProbe_;
    std::vector<std::string> shownProbes_;
    std::string lastFlashLog_;
    bool highContrast_ = false;
    bool logDirty_ = false;
    std::optional<uint32_t> pendingKnown_;
    Json calibrationRecord_;
};
} // namespace ew
