// Append actions after the synth parameters to keep the existing host indexes.
SNOW_CONTROL(panic, "PANIC", 0, 1, 0, false, "PLAY")
SNOW_CONTROL(randomPatch, "RANDOM", 0, 1, 0, false, "PRESETS")
SNOW_CONTROL(addFavorite, "+FAV", 0, 1, 0, false, "PRESETS")
SNOW_CONTROL(removeFavorite, "-FAV", 0, 1, 0, false, "PRESETS")
SNOW_CONTROL(favoriteIndex, "Favorites", 1, presetKeys, 1, false, "PRESETS")
SNOW_CONTROL(loadFavorite, "Load Fav", 0, 1, 0, false, "PRESETS")
SNOW_CONTROL(padFavBank, "Pad Favourites", 0, 4, 0, false, "PRESETS")
