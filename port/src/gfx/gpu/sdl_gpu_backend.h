/*
 * The renderer's backend on SDL_GPU: the Backend* functions of
 * gfx_backend.h, and what the presenter needs to show a target.
 */

#ifndef PORT_GFX_SDL_GPU_BACKEND_H
#define PORT_GFX_SDL_GPU_BACKEND_H

#include <SDL3/SDL_gpu.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "frame.h"

// Creates a device that runs the backend's and the presenter's shaders,
// with SDL's checks of its use when isDebug. Gives NULL, with SDL_GetError
// saying why, where there's none.
SDL_GPUDevice *CreateGpuDevice(bool isDebug);

// Readies the backend to draw with the device, into targets scale times the
// N64's resolution each way, with up to sampleCount samples a pixel: the
// most that the device has for both the color and the depth format. The
// device must outlive the backend.
void InitGpuBackend(SDL_GPUDevice *device, uint32_t scale, SDL_GPUSampleCount sampleCount);

// Waits for the GPU and releases everything that the backend created
void ShutdownGpuBackend(void);

// Creates a shader from code in both of the forms that the build makes,
// SPIR-V and, on Apple's platforms, MSL, giving the form that the device
// takes. Stops the program
// when it can't, as the shaders are the program's own.
SDL_GPUShader *CreateGpuShader(
    SDL_GPUDevice *device,
    SDL_GPUShaderStage stage,
    const unsigned char *spirv,
    size_t spirvSize,
    const unsigned char *msl,
    size_t mslSize,
    uint32_t samplerCount,
    uint32_t storageBufferCount,
    uint32_t uniformBufferCount
);

// Starts a command buffer on the backend's device, once no other thread is
// recording one: each thread waits for the last one started to be
// submitted. SDL_GPU lets threads record at once, but on the Pixel 7 Pro's
// Mali-G710 the presenter's and the renderer's, recorded together, lost
// the device. Gives NULL, with SDL_GetError saying why, where SDL can't
// start one, and then no thread is held up.
SDL_GPUCommandBuffer *BeginGpuCommands(void);

// Acquires a window's swapchain texture, as SDL_AcquireGPUSwapchainTexture
typedef bool(SDLCALL *SwapchainAcquirer)(
    SDL_GPUCommandBuffer *commands,
    SDL_Window *window,
    SDL_GPUTexture **swapchain,
    Uint32 *width,
    Uint32 *height
);

// Readies what a swapchain's commands will draw, given its context
typedef void (*SwapchainPreparer)(void *context);

// As BeginGpuCommands, then acquires the window's swapchain texture into
// the command buffer with acquire, giving NULL for the texture where there
// is none this time. Where doesAcquireRecord is false, the acquire runs
// before the recording lock, so that its wait for the display, as Metal's
// for a drawable, doesn't hold up the other threads' recording. prepare
// runs once, as late as it can before the recording lock: after that
// acquire, so that what it readies is as new as the drawable. Where this
// gives NULL, prepare may not have run.
SDL_GPUCommandBuffer *BeginSwapchainCommands(
    SDL_Window *window,
    SwapchainAcquirer acquire,
    bool doesAcquireRecord,
    SwapchainPreparer prepare,
    void *context,
    SDL_GPUTexture **swapchain,
    Uint32 *width,
    Uint32 *height
);

// Submits a command buffer from BeginGpuCommands, giving whether SDL took
// it, and lets the next thread start one
bool SubmitGpuCommands(SDL_GPUCommandBuffer *commands);

// As SubmitGpuCommands, giving a fence for the commands' end, or NULL
// where SDL didn't take them
SDL_GPUFence *SubmitGpuCommandsWithFence(SDL_GPUCommandBuffer *commands);

uint32_t GpuBackendScale(void);

// The samples a pixel that the backend chose to draw with
SDL_GPUSampleCount GpuBackendSampleCount(void);

// The texture that holds a color target, scaled
SDL_GPUTexture *GpuTargetTexture(const GfxTarget *target);

#endif
