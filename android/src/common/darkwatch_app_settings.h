// Declarations for the app:: settings glue (darkwatch_app_settings.cpp).
#pragma once

namespace darkwatch {
// The isolated shader-preparation run sets this before calling darkwatch::PrepareShaders();
// the integration side (launcher/intent) owns when that run happens. False in a normal game run.
void SetPreparingShaders(bool preparing);
}  // namespace darkwatch
