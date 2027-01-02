#pragma once

#include <GfxRenderer.h>

#include <string>

// Sets a highlight as a headline over the whole screen: every line stretches across it,
// with the words that carry it in capitals and the little ones between them in italics.
// Returns false, with nothing drawn, when it doesn't fit or the faces lack a letter.
bool drawHighlightPoster(const GfxRenderer& renderer, const std::string& passage, const std::string& title,
                         const std::string& author);
