#pragma once
#include "domain/FileAnalysis.h"
#include "domain/TrackAnalysis.h"

namespace dj::io
{
void validateFileTags(library::FileAnalysis &, const library::Analysis &);
void applyFileTags(library::Analysis &, const library::FileAnalysis &, bool preferFile);
} // namespace dj::io
