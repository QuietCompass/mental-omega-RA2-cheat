#pragma once
#include "base/windows_shit.h"
#define EAT_SHIT_FIRST

namespace yrtr {
namespace backend {
namespace hook {

void ReclaimResourceOnce();

void HookUpdate();
void HookExitGame();

}
}
}
