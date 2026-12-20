#pragma once

#import <UIKit/UIKit.h>

#include <string>
#include <vector>

void ApplySavedFrameRate();  // the Frame Rate setting, at launch
void AppendGraphicsPreferences(std::vector<std::string>& arguments);
UIView* CreateGameSettingsPanel(BOOL showHUD, void (^setHUDVisible)(BOOL), void (^close)(void));
