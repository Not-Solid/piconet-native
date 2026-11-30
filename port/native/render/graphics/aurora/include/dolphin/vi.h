#ifndef DOLPHIN_VI_H
#define DOLPHIN_VI_H

#include <dolphin/gx/GXStruct.h>

#ifdef __cplusplus
extern "C" {
#endif

// (render1-vk49: only the VI calls this renderer defines (lib/dolphin/vi/vi.cpp); the SDK's others, never defined here and
// called by nobody, are gone: VIWaitForRetrace, the retrace count / callbacks, the frame buffer getters and setters, VISetBlack,
// VIGetDTVStatus, VIGetNextField (the exe's own is app_hw.c's))
void VIInit(void);
void VIConfigure(const GXRenderModeObj *rm);
void VIConfigurePan(u16 xOrg, u16 yOrg, u16 width, u16 height);
void VIFlush(void);

u32 VIGetTvFormat(void);

#ifdef TARGET_PC
/**
 * Sets the internal framebuffer resolution to a specific scale factor of the configured EFB size.
 * A value of 0.0f means "Auto", which will use the underlying swapchain size (usually the window size).
 */
void VISetFrameBufferScale(float scale);
#endif

#ifdef __cplusplus
}
#endif

#endif
