# Goal

- Updating the application with custom profile setups and UI updates

# Preface

- A working application has already been created, focusing on testability of the hardware and calibrations

# Objective

- Hardware firmware has been updated to support setting up profiles in this app and save them to flash.
- Documentation of protocol changes: 'B:\2026\EW Controller One\TestApp\docs\profiles.md' and 'B:\2026\EW Controller One\TestApp\docs\DesktopAppUpdatedProtocol.md'

# Tasks

## 1. Update UI

- The current app has 3 tabs: Upload firmware, calibrations and Test
- Add a new tab and reorder:
    1. Upload Firmware - keep as is
    2. Calibrations - keep as is
    3. Profiles - new, to be designed
    4. Test - keep as is
- Design the Profiles tab:
    - There shall be 5 mode options to be chosen from a dropdown tab: no key, A button, B button, X button, Y button - what is selected is being edited (top row toolbar)
    - On the left, under the toolbar, there shall be a view of the controller. I created 3 PNG files with 3 different colored controllers:
        - All the SVG files in 'B:\2026\EW Controller One\TestApp\res'
        - There is one view of each color from front and one from top
        - Display front view on top and Top view below that
        - Create regions on this control, with selectable controls. E.g. mouse hovering over the analog joystick shall somehow highlight it. Then clicking it shall create a persistent highlight and edit its mode
    - The right side shall be used for setting up the selected control
        - On the top of the right side, add 3 checkboxes: Gamepad Mode, Keyboard Mode, Mouse Mode. Whatever is checked is active for the selected configuration mode.
    - Review the input documents. Create all control setup controls
- There shall be an 'Upload Configuration' button. Clicking it shall verify and if all OK, then upload new configurations

## 2. Images

- There are image resources to be shipped with the product.
- Use wxwidgets resource packaging tool. Build all used resources into the app. Ideally, I want to ship just an exe..

## 3. app icon

- Use this as app icon: "B:\2026\EW Controller One\TestApp\res\Open-sided trackball gamepad icon.png"

