#pragma once
#include "device/Runtime.h"
#include "BoardEditor.h"
#include <wx/wx.h>
#include <wx/notebook.h>
#include <wx/spinctrl.h>
#include <wx/checklst.h>
#include <wx/clrpicker.h>
#include <wx/scrolwin.h>
namespace ew {
class ControllerArt;
class ProfilesPanel final : public wxScrolledWindow {
  public:
    ProfilesPanel(wxWindow *parent, Runtime &runtime);
    void update(bool firmwareBusy);
    void makeSharedControls(wxWindow *parent, wxSizer *outer, wxSizer *footer, wxScrolledWindow *ir,
                            wxScrolledWindow *modules);
    void makeCalibration(wxScrolledWindow *parent);
    void selectControl(int index);
    bool resourcesReady() const;
    bool smokeCheck();
    bool smokeUpload();

  private:
    Runtime &runtime_;
    SettingsDraft draft_;
    BoardEditor board_{draft_};
    wxNotebook *tabs_{};
    wxStaticText *transferStatus_{};
    std::vector<wxWindow *> fileControls_;
    bool refreshing_ = false, adoptRead_ = false;
    bool calibrationEdited_ = false;
    bool offerWasd_ = true;
    uint64_t readRevision_ = 0, captureRevision_ = 0, autoGeneration_ = 0, errorRevision_ = 0;
    std::string lastError_;
    size_t slot_ = 0, input_ = 0;
    wxChoice *slots_{}, *style_{}, *transport_{}, *inputs_{}, *keyboard_{};
    wxTextCtrl *name_{};
    std::array<wxCheckBox *, 3> devices_{};
    std::array<wxSpinCtrl *, 20> numbers_{};
    std::array<wxChoice *, 20> enums_{};
    std::array<wxCheckBox *, 3> pressure_{};
    std::array<wxColourPickerCtrl *, 8> leds_{};
    wxCheckListBox *gamepad_{}, *modifiers_{}, *mouse_{};
    wxNotebook *editor_{};
    wxPanel *editable_{};
    wxStaticText *status_{}, *detail_{}, *bindingTitle_{}, *calStatus_{};
    wxButton *upload_{}, *read_{}, *cancel_{}, *capture_{};
    wxGauge *progress_{};
    ControllerArt *art_{};
    std::array<wxSpinCtrl *, 18> calibration_{};
    std::vector<wxButton *> captureButtons_;
    std::vector<std::pair<uint32_t, std::string>> keys_ = keyboardTargets(),
                                                  gamepadTargets_ = gamepadTargets();
    void refresh();
    void refreshJoystick();
    void refreshBinding();
    void changed(size_t relative, uint32_t value);
    void bindingChanged();
    void upload();
    void importFile(bool profile);
    void exportFile(bool profile, bool saved = false);
    void captureKey();
    void highlight(size_t word);
    void restoreDefaults(bool all);
};
} // namespace ew
