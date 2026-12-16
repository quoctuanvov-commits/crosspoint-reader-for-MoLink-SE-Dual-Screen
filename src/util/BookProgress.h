#pragma once

#include <string>

// Saved reading percentage (0..100), or -1 when unavailable. Never builds reading caches.
int loadBookProgress(const std::string& path);

// Saved reading progress in basis points (0..10000), or -1 when unavailable.
int loadBookProgressBp(const std::string& path);
