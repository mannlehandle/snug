#pragma once

#include <GfxRenderer.h>

#include <string>

// Sets a highlight as a headline over the whole screen, white on black: the words
// that carry it stretch across in capitals, and the little ones between them are
// small and italic. A longer highlight is set in lines of one size.
// Returns false, with nothing drawn, when it doesn't fit or the faces lack a letter.
bool drawHighlightPoster(const GfxRenderer& renderer, const std::string& passage, const std::string& title,
                         const std::string& author);
