#pragma once

#include "config.h"

void settingsLoad();
void settingsSave();
void settingsReset();
void settingsValidate(DashcamSettings& s);
DashcamSettings& getSettings();
