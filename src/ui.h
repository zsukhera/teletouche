#pragma once
#include "app.h"

// Called each ImGui frame to draw the entire Teletouche UI.
// App pointer must remain valid for the lifetime of the UI.
namespace fk::ui {

// Loads fonts and applies the Teletouche look.  Call once after ImGui::CreateContext().
void Setup(float scale);

void Draw(App& app, bool& keepOpen);

}
