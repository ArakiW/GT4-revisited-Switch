#include "gt4r/app/boot_splash.h"

#include "base/log.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace gt4r {

namespace splash_data { // (generated from packaging/splash.png: CMakeLists.txt)
extern const unsigned char kSplashPng[];
extern const std::size_t kSplashPng_size;
} // namespace splash_data

BootSplash::~BootSplash() { release(); }

void BootSplash::release() {
    if (texture_) SDL_DestroyTexture(texture_);
    texture_ = nullptr;
}

bool BootSplash::load(SDL_Renderer* renderer) {
    release();
    if (!renderer) return false;
    SDL_IOStream* io = SDL_IOFromConstMem(splash_data::kSplashPng, splash_data::kSplashPng_size);
    if (!io) return false;
    SDL_Surface* surface = SDL_LoadPNG_IO(io, true); // (the stream goes with it)
    if (!surface) {
        LOG_WARN("The boot splash could not be read: %s", SDL_GetError());
        return false;
    }
    texture_ = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_DestroySurface(surface);
    if (!texture_) {
        LOG_WARN("The boot splash could not be made a picture: %s", SDL_GetError());
        return false;
    }
    SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_LINEAR);
    SDL_SetTextureBlendMode(texture_, SDL_BLENDMODE_BLEND);
    float tw = 0.0f, th = 0.0f;
    SDL_GetTextureSize(texture_, &tw, &th);
    LOG_INFO("Boot splash: %d x %d pixels", int(tw), int(th));
    return true;
}

void BootSplash::draw(SDL_Renderer* renderer, float alpha) {
    if (!texture_ || alpha <= 0.0f) return;
    int pw = 0, ph = 0;
    SDL_GetRenderOutputSize(renderer, &pw, &ph);
    if (pw <= 0 || ph <= 0) return;
    float tw = 0.0f, th = 0.0f;
    SDL_GetTextureSize(texture_, &tw, &th);
    if (tw <= 0.0f || th <= 0.0f) return;
    // The picture in the window's own pixels, its shape kept (the console's screen is 16:9, so
    // the picture fills it exactly) and its middle in the window's.
    const float scale = std::min(float(pw) / tw, float(ph) / th);
    const SDL_FRect dst{(float(pw) - tw * scale) / 2.0f, (float(ph) - th * scale) / 2.0f, tw * scale, th * scale};
    // The window's logical presentation (the game's 640 x 360 units) would scale the picture
    // down: off for these pixels, and back as it was afterwards.
    int lw = 0, lh = 0;
    SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
    SDL_GetRenderLogicalPresentation(renderer, &lw, &lh, &mode);
    const bool logical = mode != SDL_LOGICAL_PRESENTATION_DISABLED;
    if (logical) SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_SetTextureAlphaMod(texture_, Uint8(std::lround(std::clamp(alpha, 0.0f, 255.0f))));
    SDL_RenderTexture(renderer, texture_, nullptr, &dst);
    if (logical) SDL_SetRenderLogicalPresentation(renderer, lw, lh, mode);
}

} // namespace gt4r
