// SexLab Alpha Touching: the plugin's entry. The poser (src\poser, Fabulous Poser 1.3.0's code, GPL-3.0) loads
// first - its hooks carry the touch session too (Bridge.h) - then the touch session (Touch.cpp).
#include "PCH.h"

#include "Bridge.h"
#include "Touch.h"

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse);
    const bool poser = Bridge::PoserLoad(a_skse);   // (sets up the log file: SLADTouch.log)
    SKSE::log::info("SexLab Alpha Touching 0.2.3 (poser {})", poser ? "loaded" : "NOT loaded");
    Touch::Load();
    return true;
}
