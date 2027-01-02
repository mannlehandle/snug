#pragma once

#include <GfxRenderer.h>

#include <string>

// Sets a passage as a headline over the whole screen: big capitals, little words in italics.
// Returns false, with nothing drawn, for a passage that is too long or has letters the faces lack.
bool drawHighlightPoster(const GfxRenderer& renderer, const std::string& words, const std::string& title,
                         const std::string& author);
