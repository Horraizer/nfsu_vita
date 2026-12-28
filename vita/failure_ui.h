#pragma once
#include <switch.h>
#include <string>
#include <vector>

namespace nfsu {
template<class Screen>
int vita_failure(Screen& screen,PadState& pad,std::vector<std::string>& lines){
    // Reserve the last visible row for the way out, even for long errors.
    if(lines.size()>37)lines.resize(37);
    lines.push_back("Photograph this error. START exits.");
    screen.end_loading();
    screen.show(lines);
#ifndef DRIVE_CAPTURE
    while(appletMainLoop()){
        padUpdate(&pad);
        if(padGetButtonsDown(&pad)&HidNpadButton_Plus)break;
        svcSleepThread(16000000);
    }
#else
    // Captures advance on presents. A static screen cannot reach the limit.
    (void)pad;
#endif
    return 1;
}
} // namespace nfsu
