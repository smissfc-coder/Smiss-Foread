#pragma once
#include "MfVideoSource.h"

// Opens a window and shows frames from the queue until it is closed. Returns 0 on success.
int runViewer(FrameQueue& queue);
