#pragma once

// The picture the game starts with: the splash (packaging/splash.png), embedded in the program
// itself so that it is there on every platform (the console's card holds the game alone).
//
// It is on the screen before the disc is read, and it fades out when the game is ready.

#include <SDL3/SDL.h>

namespace gt4r {

// How long the picture stays before it starts to fade, and how long the fade takes (ns).
inline constexpr Uint64 kSplashHoldNs = 1'200'000'000ULL;
inline constexpr Uint64 kSplashFadeNs = 600'000'000ULL;

class BootSplash {
public:
    BootSplash() = default;
    ~BootSplash();
    BootSplash(const BootSplash&) = delete;
    BootSplash& operator=(const BootSplash&) = delete;

    // The embedded picture as a texture of `renderer`; false when it cannot be read (the game
    // then starts without it).
    bool load(SDL_Renderer* renderer);
    bool ready() const { return texture_ != nullptr; }
    // The picture over the window, its shape kept and its middle in the window's; `alpha` 0..255.
    void draw(SDL_Renderer* renderer, float alpha);
    // The picture let go (the game does not need it any more).
    void release();

private:
    SDL_Texture* texture_ = nullptr;
};

} // namespace gt4r
