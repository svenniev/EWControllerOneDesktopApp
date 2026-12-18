#pragma once
#include "profiles/Transfer.h"
#include <wx/wx.h>
#include <wx/scrolwin.h>
#include <wx/spinctrl.h>

namespace ew {
class BurstPreview;
class BoardEditor {
  public:
    explicit BoardEditor(SettingsDraft &draft) : draft_(draft) {}
    void build(wxScrolledWindow *ir, wxScrolledWindow *modules);
    void refresh(bool keepInvalid = false);
    void smokeEdit();
    void update(const SessionView &v, const SettingsView &s);
    void focus(size_t word);
    std::optional<SettingsError> error() const;
    bool smokeCheck();

  private:
    struct Hotkey {
        wxChoice *protocol{};
        wxTextCtrl *code{}, *raw{};
        wxSpinCtrl *repeat{}, *gap{}, *carrier{};
        wxStaticText *summary{};
        BurstPreview *preview{};
        std::optional<SettingsError> error;
    };
    SettingsDraft &draft_;
    bool changing_ = false;
    std::array<Hotkey, 2> keys_{};
    wxScrolledWindow *ir_{}, *modules_{};
    wxChoice *model_{}, *geometry_{}, *address_{};
    std::array<wxSpinCtrl *, 4> power_{};
    wxStaticText *irStatus_{}, *displayStatus_{}, *powerStatus_{}, *powerHint_{};
    void readKey(size_t slot);
    void showKey(size_t slot);
    void readModule();
    void showModule();
};
} // namespace ew
