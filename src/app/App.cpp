#include "ui/MainFrame.h"
#include <wx/image.h>
namespace ew {
int appExitCode = 0;
class App final : public wxApp {
  public:
    bool OnInit() override {
        SetAppName("EWControllerOne");
        SetVendorName("EikonalWorks");
        wxInitAllImageHandlers();
        bool simulate = false, smoke = false;
        int scale = 100;
        for (int i = 1; i < argc; ++i) {
            wxString a = argv[i];
            if (a == "--simulate")
                simulate = true;
            else if (a == "--ui-smoke") {
                simulate = true;
                smoke = true;
            } else if (a.StartsWith("--layout-scale=")) {
                long n = 100;
                a.Mid(15).ToLong(&n);
                scale = static_cast<int>(n);
            } else {
                wxMessageBox(
                    "Usage: EWControllerOne.exe [--simulate] [--ui-smoke --layout-scale=100|150|200]",
                    "EW Controller One");
                return false;
            }
        }
        auto *frame = new MainFrame(simulate, smoke, scale);
        frame->Show();
        SetTopWindow(frame);
        return true;
    }
    int OnExit() override {
        return appExitCode;
    }
    int OnRun() override {
        wxApp::OnRun();
        return appExitCode;
    }
};
} // namespace ew
wxIMPLEMENT_APP(ew::App);
