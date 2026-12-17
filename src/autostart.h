#pragma once

namespace fk::autostart {

bool IsEnabled();
bool Enable();   // sets HKCU\...\Run "Teletouche" = "<exe> --tray"
bool Disable();  // removes the Run value

}  // namespace fk::autostart
